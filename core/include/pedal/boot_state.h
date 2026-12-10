/*
 *  boot_state.h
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

// Boot-state record (design D3): codec, selection of the newest valid copy,
// planning of the next power-loss-safe write, the bootloader's boot decision
// (D4) and the record builders used by the update and trial confirmation (D5).
//
// Used by the bootloader, so freestanding: fixed-width integers and
// freestanding headers only, no allocation, no exceptions. Sector I/O stays
// with the caller; everything here is pure and host-tested.

#pragma once

#include <pedal/limits.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace pedal {

enum class Slot : std::uint8_t { A = 0, B = 1 };

[[nodiscard]] constexpr Slot OtherSlot(Slot slot) {
    return slot == Slot::A ? Slot::B : Slot::A;
}

// What the boot state knows about the app.bin of one slot.
struct SlotImage {
    std::uint32_t size = 0;
    std::uint32_t crc32 = 0;
    std::uint32_t version = 0;  // packed semantic version, informational only

    friend constexpr bool operator==(const SlotImage&, const SlotImage&) = default;
};

// How the last trial ended, kept in the record so the firmware that runs
// afterwards can report it (a confirmed and a rolled-back record look alike
// otherwise: both are confirmed, with active and previous set).
enum class TrialResult : std::uint8_t {
    None = 0,        // no trial ended since the card was built (or a trial is pending)
    Confirmed = 1,   // the new firmware confirmed itself
    RolledBack = 2,  // attempts ran out; the bootloader made the previous slot active
};

struct BootState {
    std::uint32_t sequence = 0;  // set by PlanBootStateWrite
    Slot active = Slot::A;
    Slot previous = Slot::B;  // rollback target
    bool trial = false;       // new firmware not yet confirmed
    std::uint8_t attemptsLeft = 0;
    std::array<SlotImage, 2> slots{};  // indexed by Slot
    TrialResult lastTrial = TrialResult::None;

    [[nodiscard]] constexpr const SlotImage& Image(Slot slot) const {
        return slot == Slot::A ? std::get<0>(slots) : std::get<1>(slots);
    }
    constexpr SlotImage& Image(Slot slot) {
        return slot == Slot::A ? std::get<0>(slots) : std::get<1>(slots);
    }

    friend constexpr bool operator==(const BootState&, const BootState&) = default;
};

// Trial boots the bootloader grants new firmware before rolling back.
inline constexpr std::uint8_t kTrialAttempts = 3;

// Watchdog timeout the bootloader arms before chainloading a trial slot (D4);
// the BCM2835 watchdog allows at most about 15 s.
inline constexpr unsigned kTrialWatchdogSeconds = 15;

// --- record codec -----------------------------------------------------------

// The on-card record: 64 bytes, little endian, at the start of its sector.
inline constexpr std::size_t kBootStateRecordSize = 64;
using BootStateRecord = std::array<std::uint8_t, kBootStateRecordSize>;

enum class DecodeError : std::uint8_t {
    BadMagic,     // not a boot-state record (also an erased or zeroed sector)
    BadFormat,    // record of an unknown format version
    BadChecksum,  // torn or corrupted record
    BadField,     // CRC matches, but a field is out of range
};

using DecodeResult = std::expected<BootState, DecodeError>;

[[nodiscard]] BootStateRecord EncodeBootState(const BootState& state) noexcept;
[[nodiscard]] DecodeResult DecodeBootState(
    std::span<const std::uint8_t, kBootStateRecordSize> record) noexcept;

// --- redundant copies -------------------------------------------------------

// Copy 0 lives at kBootStateSectorA, copy 1 at kBootStateSectorB (limits.h).
enum class BootStateCopy : std::uint8_t { First = 0, Second = 1 };

struct SelectedBootState {
    BootState state;
    BootStateCopy copy = BootStateCopy::First;
};

// The valid copy with the newer sequence number (serial-number arithmetic, so
// 0 follows 0xFFFFFFFF), or nothing if neither copy is valid.
[[nodiscard]] std::optional<SelectedBootState> SelectBootState(const DecodeResult& first,
                                                               const DecodeResult& second) noexcept;

struct BootStateWrite {
    BootStateCopy target = BootStateCopy::First;  // never the newest valid copy
    BootState state;                              // with the next sequence number
};

// Where and what to write so that a power loss during the write leaves the
// current newest valid copy intact.
[[nodiscard]] BootStateWrite PlanBootStateWrite(const std::optional<SelectedBootState>& current,
                                                BootState next) noexcept;

// --- bootloader decision ----------------------------------------------------

enum class BootReason : std::uint8_t {
    Confirmed,    // normal boot of the active slot
    Trial,        // new firmware on trial, one attempt used
    RolledBack,   // trial attempts exhausted, previous slot made active
    NoBootState,  // neither copy valid: try A, then B
};

struct BootDecision {
    BootReason reason = BootReason::NoBootState;
    std::array<Slot, 2> order{Slot::A, Slot::B};  // try order[0], then order[1]
    // Check each image's size and CRC32 against its SlotImage. Without a boot
    // state only the size limit can be checked.
    bool verifyAgainstRecord = false;
    bool startWatchdog = false;
    std::optional<BootState> recordToWrite;  // write via PlanBootStateWrite before booting
};

[[nodiscard]] BootDecision DecideBoot(const std::optional<SelectedBootState>& current) noexcept;

// The decision to follow when its recordToWrite could not be written. A trial
// boot that cannot count down its attempt would loop forever if the new
// firmware hangs, so the confirmed previous slot boots first this time,
// without the watchdog. A failed rollback write boots the previous slot anyway
// and is retried at the next boot.
[[nodiscard]] BootDecision WithoutRecordWrite(BootDecision decision) noexcept;

// --- image verification -------------------------------------------------------

enum class ImageCheck : std::uint8_t {
    Ok,
    Empty,         // no bytes: a missing or truncated app.bin
    TooLarge,      // above kKernelMaxSize: never loaded
    SizeMismatch,  // differs from the size in the boot state
    CrcMismatch,   // differs from the CRC32 in the boot state
};

// Before loading: size against the limit and, with a record (the decision's
// verifyAgainstRecord), against the recorded size.
[[nodiscard]] ImageCheck CheckImageSize(std::uint64_t size,
                                        const std::optional<SlotImage>& recorded) noexcept;

// After loading: the image's CRC32 against the record, if there is one.
[[nodiscard]] ImageCheck CheckImageCrc(std::uint32_t crc,
                                       const std::optional<SlotImage>& recorded) noexcept;

// --- record builders --------------------------------------------------------

// Record of a freshly built card image (image tool): slot A active and
// confirmed, both slots holding the same image, so either one boots. Both
// copies get this record; sequence 1.
[[nodiscard]] BootState BuildInitialBootState(const SlotImage& image) noexcept;

// The slot an update writes: the inactive one. Without a boot state, slot A
// (the bootloader then tries A first).
[[nodiscard]] constexpr Slot UpdateTargetSlot(const std::optional<BootState>& current) noexcept {
    return current ? OtherSlot(current->active) : Slot::A;
}

// After a verified update into the inactive slot: the new image becomes active
// on trial, the old one becomes the rollback target, lastTrial is None until
// the trial ends. Without a boot state the update goes to slot A and slot B's
// image is unknown.
[[nodiscard]] BootState BuildUpdateSwitch(const std::optional<BootState>& current,
                                          const SlotImage& newImage) noexcept;

// After the new firmware started successfully (lastTrial Confirmed); nothing
// if no trial is pending.
[[nodiscard]] std::optional<BootState> BuildTrialConfirmed(const BootState& current) noexcept;

}  // namespace pedal
