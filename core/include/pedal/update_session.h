/*
 *  update_session.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-06
 *  Copyright 2026 Thomas Bonk <thomas@meandmymac.de>
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 */

// Firmware update session (design D5, firmware-update spec):
//
//   Begin(size, sha256, version)  opens app.bin on the inactive slot
//   Chunk(offset, bytes)...       appends in order; a wrong offset is rejected
//                                 with the offset the session expects
//   Commit()                      closes the file, reads it back, checks the
//                                 SHA-256 and only then switches the boot state
//
// A session ends on commit, on Abort(), on OnLinkLost() and when Poll() sees
// no activity for kUpdateInactivityTimeout. Every way out except a successful
// commit leaves the boot state as it was.
//
// The session drives the WritePolicy: Update(inactive slot) from an accepted
// begin until the session ends or the boot state has been switched, Normal
// afterwards. The ISlotWriter and IBootStateStore implementations check every
// write against the same policy.
//
// The framework puts the pedal into bypass when Begin succeeds and restores the
// previous bypass state when a session ends without a switch (Active() turns
// false and RebootPending() stays false). After a switch it reboots.
//
// Core 0 only. No allocation; the object holds a 4 KiB read-back buffer, so
// keep it in static storage.

#pragma once

#include <pedal/boot_state.h>
#include <pedal/limits.h>
#include <pedal/sha256.h>
#include <pedal/write_policy.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace pedal {

// A session without a chunk, commit or begin for this long is aborted.
inline constexpr std::chrono::milliseconds kUpdateInactivityTimeout{std::chrono::seconds{30}};

// Size of the blocks app.bin is read back in at commit.
inline constexpr std::size_t kUpdateReadBackBlockSize = 4 * kKiB;

enum class StorageError : std::uint8_t {
    Io,            // the card or the file system failed
    NotPermitted,  // the write policy rejected the write
};

using StorageResult = std::expected<void, StorageError>;

// app.bin on a slot partition, behind FatFs in the framework.
class ISlotWriter {
public:
    ISlotWriter() = default;
    ISlotWriter(const ISlotWriter&) = delete;
    ISlotWriter(ISlotWriter&&) = delete;
    ISlotWriter& operator=(const ISlotWriter&) = delete;
    ISlotWriter& operator=(ISlotWriter&&) = delete;
    virtual ~ISlotWriter() = default;

    // Creates or truncates app.bin on the slot's partition for writing. The
    // slot's previous image is gone from here on.
    virtual StorageResult Open(Slot slot) = 0;

    // Appends data to the open file.
    virtual StorageResult Write(std::span<const std::uint8_t> data) = 0;

    // Flushes and closes the file (f_sync, f_close).
    virtual StorageResult Close() = 0;

    // After Close: reads app.bin from offset into buffer and returns the
    // number of bytes read, fewer than buffer.size() only at the end of the file.
    virtual std::expected<std::size_t, StorageError> ReadBack(std::uint32_t offset,
                                                              std::span<std::uint8_t> buffer) = 0;

    // Ends a session that did not switch: closes the file if it is open. What
    // was written stays; the boot state never points at it.
    virtual void Discard() = 0;
};

// The two boot-state copies on partition 1, behind the EMMC driver.
class IBootStateStore {
public:
    IBootStateStore() = default;
    IBootStateStore(const IBootStateStore&) = delete;
    IBootStateStore(IBootStateStore&&) = delete;
    IBootStateStore& operator=(const IBootStateStore&) = delete;
    IBootStateStore& operator=(IBootStateStore&&) = delete;
    virtual ~IBootStateStore() = default;

    // Reads and decodes both copies and selects the newest valid one.
    virtual std::optional<SelectedBootState> Load() = 0;

    // Encodes write.state and writes it to the sector of write.target.
    virtual StorageResult Write(const BootStateWrite& write) = 0;
};

// What the host sends with update.begin.
struct UpdateRequest {
    std::uint32_t size = 0;
    Sha256::Digest sha256{};
    std::uint32_t version = 0;  // packed semantic version, stored in the boot state
};

enum class UpdateError : std::uint8_t {
    AlreadyActive,     // begin while a session runs
    RebootPending,     // begin after a switch, before the reboot
    TrialPending,      // begin while this firmware is itself on trial: the
                       // inactive slot holds the rollback target
    InvalidSize,       // size 0 or above kKernelMaxSize
    NoSession,         // chunk, commit or abort without a session
    UnexpectedOffset,  // chunk not at the expected offset: resume at nextOffset
    PastEnd,           // chunk would end beyond the size from begin
    Incomplete,        // commit before all bytes arrived: resume at nextOffset
    Storage,           // reading or writing the card failed; the session ended
    VerifyFailed,      // read-back SHA-256 differs; the session ended
    Unavailable,       // no usable SD card (framework, before a session starts)
};

// snake_case, for the link's error "reason" and the log.
[[nodiscard]] const char* UpdateErrorName(UpdateError error) noexcept;

// The session keeps running after this error: the host may resume at nextOffset.
[[nodiscard]] constexpr bool SessionContinues(UpdateError error) noexcept {
    return error == UpdateError::AlreadyActive || error == UpdateError::UnexpectedOffset ||
           error == UpdateError::PastEnd || error == UpdateError::Incomplete;
}

struct UpdateFailure {
    UpdateError error = UpdateError::NoSession;
    std::uint32_t nextOffset = 0;  // offset the session expects next; 0 without one
};

struct UpdateSwitched {
    Slot slot = Slot::A;  // now active, on trial
    SlotImage image;
};

// How the last session since startup ended, for status reporting. How the
// last trial ended is in the boot state (BootState::lastTrial).
enum class UpdateOutcome : std::uint8_t {
    None,           // no session ended since startup
    Switched,       // boot state switched, reboot pending
    AbortedByHost,  // update.abort
    LinkLost,       // USB link went away
    TimedOut,       // no activity for kUpdateInactivityTimeout
    VerifyFailed,   // read-back SHA-256 mismatch
    StorageFailed,  // the card failed during the session
};

// A running session, for status reporting.
struct UpdateProgress {
    Slot slot = Slot::A;  // being written
    std::uint32_t received = 0;
    std::uint32_t size = 0;
};

class UpdateSession {
public:
    // The three objects must outlive the session.
    UpdateSession(ISlotWriter& writer, IBootStateStore& bootState, WritePolicy& policy) noexcept
        : m_writer(&writer), m_bootState(&bootState), m_policy(&policy) {}

    UpdateSession(const UpdateSession&) = delete;
    UpdateSession(UpdateSession&&) = delete;
    UpdateSession& operator=(const UpdateSession&) = delete;
    UpdateSession& operator=(UpdateSession&&) = delete;
    ~UpdateSession() = default;

    // Starts a session; returns the slot that will be written. Nothing is
    // written when the request is rejected. now: monotonic time since boot.
    [[nodiscard]] std::expected<Slot, UpdateFailure> Begin(const UpdateRequest& request,
                                                           std::chrono::milliseconds now) noexcept;

    // Appends data at offset; returns the next expected offset. A rejected
    // offset keeps the session running.
    [[nodiscard]] std::expected<std::uint32_t, UpdateFailure> Chunk(
        std::uint32_t offset, std::span<const std::uint8_t> data,
        std::chrono::milliseconds now) noexcept;

    // Verifies the written image and switches the boot state to it.
    [[nodiscard]] std::expected<UpdateSwitched, UpdateFailure> Commit(
        std::chrono::milliseconds now) noexcept;

    // update.abort from the host.
    [[nodiscard]] std::expected<void, UpdateFailure> Abort() noexcept;

    // The USB link went away; ends a running session.
    void OnLinkLost() noexcept;

    // Call periodically; ends a session that has been idle for
    // kUpdateInactivityTimeout and then returns true.
    bool Poll(std::chrono::milliseconds now) noexcept;

    [[nodiscard]] bool Active() const noexcept { return m_state == State::Receiving; }
    [[nodiscard]] bool RebootPending() const noexcept { return m_state == State::Switched; }
    [[nodiscard]] UpdateOutcome LastOutcome() const noexcept { return m_lastOutcome; }
    // While a session runs.
    [[nodiscard]] std::optional<UpdateProgress> Progress() const noexcept;

private:
    enum class State : std::uint8_t { Idle, Receiving, Switched };

    [[nodiscard]] std::unexpected<UpdateFailure> Fail(UpdateError error) const noexcept;
    // Ends a running session without a switch.
    void End(UpdateOutcome outcome) noexcept;
    // Reads app.bin back; its CRC32 if the SHA-256 matches the request.
    [[nodiscard]] std::expected<std::uint32_t, UpdateError> VerifyReadBack() noexcept;

    ISlotWriter* m_writer;
    IBootStateStore* m_bootState;
    WritePolicy* m_policy;

    State m_state = State::Idle;
    UpdateOutcome m_lastOutcome = UpdateOutcome::None;
    UpdateRequest m_request;
    std::optional<SelectedBootState> m_current;  // boot state at begin
    Slot m_target = Slot::A;
    std::uint32_t m_received = 0;
    std::chrono::milliseconds m_lastActivity{0};
    std::array<std::uint8_t, kUpdateReadBackBlockSize> m_readBack{};
};

}  // namespace pedal
