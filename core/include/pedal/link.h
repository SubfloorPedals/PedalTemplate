/*
 *  link.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-07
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

// USB link protocol (design D11, usb-config-link spec, task group 18): message
// types, the request dispatcher and the JSON of each request. Frames are
// pedal/frame.h's; the framework moves the bytes (framework/usb/).
//
// A request is a frame from the host with a request id other than 0 and no
// flags. Every request gets exactly one response with the same type and
// request id and the Response flag; an error response also has the Error
// flag and carries {"error": code, "message": text[, "location": {...}]}.
// A frame that cannot be read (bad CRC, bad COBS, too large) gets an error
// response of type None, with its request id when the header arrived.
//
// Unsolicited messages from the pedal use request id 0 (hello).
//
// Core 0 (main loop): allocates.

#pragma once

#include <pedal/control_inputs.h>
#include <pedal/control_values.h>
#include <pedal/device_id.h>
#include <pedal/effect.h>
#include <pedal/frame.h>
#include <pedal/hardware.h>
#include <pedal/json_error.h>
#include <pedal/presets.h>
#include <pedal/settings.h>
#include <pedal/update_session.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace pedal {

inline constexpr unsigned kLinkProtocolVersion = 1;
inline constexpr std::string_view kFrameworkVersion = "0.1.0";

enum class MessageType : std::uint8_t {
    None = 0x00,   // error response to a frame whose type could not be read
    Hello = 0x01,  // pedal to host, unsolicited, when the host opens the port
    Info = 0x10,
    SettingsGet = 0x20,
    SettingsPut = 0x21,
    ControlsDescribe = 0x30,
    PresetsList = 0x40,
    PresetsGet = 0x41,
    PresetsSave = 0x42,
    PresetsSelect = 0x43,
    PresetsDelete = 0x44,
    UpdateBegin = 0x50,
    UpdateChunk = 0x51,  // binary payload: offset u32 LE, then the image bytes
    UpdateCommit = 0x52,
    UpdateAbort = 0x53,
    UpdateStatus = 0x54,
    LogGet = 0x60,
    Reboot = 0x70,
};

inline constexpr std::uint8_t kFlagResponse = 0x01;
inline constexpr std::uint8_t kFlagError = 0x02;
inline constexpr std::uint16_t kUnsolicitedRequestId = 0;

enum class LinkErrorCode : std::uint8_t {
    Unsupported,  // unknown or not yet implemented request type
    Malformed,    // unreadable frame, or a request that is not valid JSON of its shape
    Invalid,      // well-formed request with values the pedal rejects (with a location)
    TooLarge,     // frame or response beyond kMaxPayloadSize
    Failed,       // the pedal could not carry it out (storage, ...)
    NotFound,     // the request names something that does not exist (a preset id)
    Conflict,     // the request does not fit the pedal's state (update session)
};

[[nodiscard]] std::string_view LinkErrorName(LinkErrorCode code) noexcept;

struct LinkError {
    LinkErrorCode code = LinkErrorCode::Failed;
    std::string message;
    std::optional<JsonError> location;
    // update.* errors: written as "reason" and, while the session continues,
    // "next_offset".
    std::optional<UpdateFailure> update;
};

// not_found, invalid (name, count), too_large (document) or failed.
[[nodiscard]] LinkError PresetLinkError(PresetError error);

// invalid (size, offset, incomplete image), conflict (session state) or
// failed (card, verification).
[[nodiscard]] LinkError UpdateLinkError(const UpdateFailure& failure);

// --- Request data --------------------------------------------------------------

enum class BootSlotName : std::uint8_t { Unknown, A, B };

struct DeviceInfo {
    DeviceId deviceId;
    std::string_view effectName;
    std::string_view effectVersion;
    BootSlotName activeSlot = BootSlotName::Unknown;
    unsigned settingsSchema = 0;
};

// A validated settings.put: what the framework applies live.
struct SettingsPut {
    BypassPowerOn powerOn = BypassPowerOn::Last;
    ControlValueMap controls;      // clamped to the declarations, defaults added
    StoredControlValues values{};  // the same, per control index
    std::string effect;            // normalized effect section, with "schema"
};

enum class LogFile : std::uint8_t { Current, Previous };

// Raw log bytes per log.get response; escaped as JSON they stay below
// kMaxPayloadSize even when every byte needs \u00XX.
inline constexpr std::size_t kLogChunkSize = 1024;

struct LogRead {
    std::uint64_t fileSize = 0;  // whole file
    std::size_t length = 0;      // bytes placed in the buffer
};

// update.chunk: the offset in front of the data, and the most data per frame.
inline constexpr std::size_t kUpdateChunkHeaderSize = 4;
inline constexpr std::size_t kMaxUpdateChunkData = kMaxPayloadSize - kUpdateChunkHeaderSize;

// What update.status reports (firmware-update spec "Update status reporting").
struct UpdateStatusReport {
    std::optional<BootState> bootState;               // nothing: no card or no valid record
    UpdateOutcome lastSession = UpdateOutcome::None;  // since startup
    std::optional<UpdateProgress> session;            // while a session runs
};

// The result of the last update: this run's last session if there was one,
// otherwise what the boot state says (trial pending, confirmed, rolled back).
enum class UpdateResult : std::uint8_t {
    None,
    Trial,          // new firmware runs on trial, not yet confirmed
    Confirmed,      // the new firmware confirmed itself
    RolledBack,     // the trial failed; the previous slot is active again
    Switched,       // verified and switched; reboot pending
    Aborted,        // update.abort
    LinkLost,       // the host closed the port or a new connection began
    TimedOut,       // 30 s without a request of the session
    VerifyFailed,   // the read-back SHA-256 did not match
    StorageFailed,  // the card failed
};

[[nodiscard]] UpdateResult LastUpdateResult(const UpdateStatusReport& report) noexcept;
[[nodiscard]] std::string_view UpdateResultName(UpdateResult result) noexcept;

// What the framework provides to the requests.
class ILinkHost {
public:
    ILinkHost() = default;
    ILinkHost(const ILinkHost&) = delete;
    ILinkHost& operator=(const ILinkHost&) = delete;
    ILinkHost(ILinkHost&&) = delete;
    ILinkHost& operator=(ILinkHost&&) = delete;

    [[nodiscard]] virtual DeviceInfo GetDeviceInfo() = 0;
    [[nodiscard]] virtual const SettingsPayload& LiveSettings() = 0;
    // The constructed effect, or nothing before the effect setup.
    [[nodiscard]] virtual const EffectBase* Effect() = 0;
    [[nodiscard]] virtual const ControlList& Controls() = 0;
    [[nodiscard]] virtual const ControlValues& Values() = 0;
    // Applies a validated settings.put live and schedules the save.
    [[nodiscard]] virtual std::expected<void, LinkError> ApplySettings(SettingsPut put) = 0;
    // Reads up to buffer.size() bytes from offset.
    [[nodiscard]] virtual std::expected<LogRead, LinkError> ReadLog(LogFile file,
                                                                    std::uint64_t offset,
                                                                    std::span<char> buffer) = 0;
    // After the response went out: save the settings, reboot.
    virtual void RequestReboot() = 0;
    // presets.save with a validated preset: adds or replaces it, schedules the save.
    [[nodiscard]] virtual std::expected<void, LinkError> SavePreset(Preset preset) = 0;
    // presets.select: the preset goes live (effect from the next block, controls
    // with the pickup rule), schedules the save.
    [[nodiscard]] virtual std::expected<void, LinkError> SelectPreset(std::uint32_t id) = 0;
    [[nodiscard]] virtual std::expected<void, LinkError> DeletePreset(std::uint32_t id) = 0;
    // update.*: the framework's UpdateSession, with bypass and reboot around it.
    [[nodiscard]] virtual std::expected<Slot, UpdateFailure> UpdateBegin(
        const UpdateRequest& request) = 0;
    [[nodiscard]] virtual std::expected<std::uint32_t, UpdateFailure> UpdateChunk(
        std::uint32_t offset, std::span<const std::uint8_t> data) = 0;
    // On success the framework reboots once the response went out.
    [[nodiscard]] virtual std::expected<UpdateSwitched, UpdateFailure> UpdateCommit() = 0;
    [[nodiscard]] virtual std::expected<void, UpdateFailure> UpdateAbort() = 0;
    [[nodiscard]] virtual UpdateStatusReport UpdateStatus() = 0;

protected:
    ~ILinkHost() = default;
};

struct LinkReply {
    FrameHeader header;
    std::string payload;
};

// --- JSON ----------------------------------------------------------------------

// {"device_id": "0x...", "protocol": 1}
[[nodiscard]] std::string HelloJson(DeviceId id);
[[nodiscard]] LinkReply HelloMessage(DeviceId id);

[[nodiscard]] std::string ErrorJson(const LinkError& error);

// Validates a settings.put body: {"framework": {"bypass": {"powerOn": ...},
// "controls": {...}}, "effect": {...}}. Other keys (presets, activePreset,
// modified) are ignored: presets.* manages them.
[[nodiscard]] std::expected<SettingsPut, LinkError> ParseSettingsPut(std::string_view json,
                                                                     const EffectBase& effect,
                                                                     const ControlList& controls);

// Validates a presets.save body: {"id": n, "name": "...", "settings":
// {"framework": {"controls": {...}}, "effect": {...}}}. Without "settings"
// the preset takes the live state. Locations of the settings point into the
// "settings" object; framework keys other than controls are ignored.
[[nodiscard]] std::expected<Preset, LinkError> ParsePresetSave(std::string_view json,
                                                               ILinkHost& host);

// Validates an update.begin body: {"size": n, "sha256": "<64 hex digits>",
// "version": "major.minor.patch"}.
[[nodiscard]] std::expected<UpdateRequest, LinkError> ParseUpdateBegin(std::string_view json);

// update.status: {"active_slot", "previous_slot", "trial_pending",
// "attempts_left", "last_result", "slots": {"A": {"size", "crc32",
// "version"}, "B": ...}, "session": {"slot", "received", "size"}}; the boot
// state's keys are omitted without one, "session" without a running session.
[[nodiscard]] std::expected<std::string, LinkError> UpdateStatusJson(
    const UpdateStatusReport& report);

// --- Dispatcher ----------------------------------------------------------------

// One reply per received frame, or rejected frame.
[[nodiscard]] LinkReply DispatchFrame(const FrameResult& frame, ILinkHost& host);

// --- Transmit queue ------------------------------------------------------------

// Encoded frames waiting for the USB IN endpoint. Room for two frames of the
// largest size, so a reply never waits for a hello. Static storage.
class LinkTxQueue {
public:
    static constexpr std::size_t kCapacity = 2 * kMaxEncodedFrameSize;

    // Encodes and appends one frame. False when it does not fit or is too
    // large; the queue is unchanged then.
    [[nodiscard]] bool Push(const FrameHeader& header, std::span<const std::uint8_t> payload);
    [[nodiscard]] bool Push(const LinkReply& reply);

    // Room for one more frame of any size.
    [[nodiscard]] bool HasRoomForFrame() const noexcept {
        return kCapacity - m_length >= kMaxEncodedFrameSize;
    }
    [[nodiscard]] bool Empty() const noexcept { return m_length == 0; }

    [[nodiscard]] std::span<const std::uint8_t> Pending() const noexcept {
        return std::span{m_buffer}.first(m_length);
    }
    // Drops the first `count` pending bytes (sent).
    void Consume(std::size_t count) noexcept;
    void Clear() noexcept { m_length = 0; }

private:
    std::array<std::uint8_t, kCapacity> m_buffer{};
    std::size_t m_length = 0;
};

}  // namespace pedal
