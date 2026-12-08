/*
 *  link.cpp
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

#include <pedal/control_settings.h>
#include <pedal/json_options.h>
#include <pedal/link.h>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include <algorithm>
#include <utility>
#include <vector>

// The JSON shapes of the link messages. Glaze reflects only types with
// linkage, so they live in a named namespace. Keys are snake_case as in
// design D11; the settings sections keep the stored document's keys.
namespace pedal::link_json {

struct Hello {
    std::string device_id;
    unsigned protocol = kLinkProtocolVersion;
};

struct EffectInfo {
    std::string_view name;
    std::string_view version;
};

struct Info {
    std::string device_id;
    std::string_view framework_version;
    unsigned protocol = kLinkProtocolVersion;
    EffectInfo effect;
    std::optional<std::string_view> active_slot;  // omitted when unknown
    unsigned settings_schema = 0;
};

struct Error {
    std::string_view error;
    std::string message;
    std::optional<JsonError> location;
};

struct SettingsSections {
    FrameworkSettings framework;
    glz::raw_json effect{std::string{kEmptyEffectSection}};
};

struct ControlDescription {
    std::string_view id;
    std::string_view name;
    std::string_view type;
    std::optional<std::string_view> mode;  // switches only
    float min = 0.0F;
    float max = 0.0F;
    float step = 0.0F;
    float default_value = 0.0F;
    float value = 0.0F;
};

struct Controls {
    std::vector<ControlDescription> controls;
};

struct LogRequest {
    std::string file{"current"};
    std::uint64_t offset = 0;
};

struct LogChunk {
    std::string_view file;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::string_view data;
};

struct PresetEntry {
    std::uint32_t id = 0;
    std::string_view name;
    bool active = false;
    bool modified = false;
};

struct PresetsList {
    std::vector<PresetEntry> presets;
};

struct PresetRequest {
    std::optional<std::uint32_t> id;
};

struct PresetSave {
    std::optional<std::uint32_t> id;
    std::string name;
    std::optional<glz::raw_json> settings;  // missing: the live state
};

}  // namespace pedal::link_json

namespace pedal {

namespace {

constexpr std::string_view kEmptyObject = "{}";
constexpr std::string_view kCurrentLog = "current";
constexpr std::string_view kPreviousLog = "previous";
constexpr std::string_view kSettingsSection = "settings";
constexpr std::string_view kRequestSection = "request";

[[nodiscard]] std::span<const std::uint8_t> AsBytes(std::string_view text) noexcept {
    // char and std::uint8_t (unsigned char) may alias each other.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

template <typename T>
[[nodiscard]] std::expected<std::string, LinkError> WriteJson(const T& value) {
    std::string json;
    if (glz::write<kEscapingWrite>(value, json)) {
        return std::unexpected{LinkError{.code = LinkErrorCode::Failed,
                                         .message = "the response could not be written",
                                         .location = {}}};
    }
    return json;
}

[[nodiscard]] std::string_view FrameErrorText(FrameError error) noexcept {
    switch (error) {
        case FrameError::TooLarge:
            return "frame too large";
        case FrameError::OutputTooSmall:
            return "frame does not fit";
        case FrameError::BadEncoding:
            return "invalid COBS encoding";
        case FrameError::TooShort:
            return "frame shorter than header and CRC";
        case FrameError::BadCrc:
            return "CRC32 mismatch";
    }
    return "unreadable frame";
}

[[nodiscard]] std::string_view ControlTypeName(ControlType type) noexcept {
    switch (type) {
        case ControlType::Switch:
            return "switch";
        case ControlType::Encoder:
            return "encoder";
        case ControlType::Potentiometer:
            return "potentiometer";
    }
    return "?";
}

[[nodiscard]] std::string_view SwitchModeName(SwitchMode mode) noexcept {
    return mode == SwitchMode::Level ? "level" : "toggle";
}

[[nodiscard]] std::optional<std::string_view> SlotName(BootSlotName slot) noexcept {
    switch (slot) {
        case BootSlotName::A:
            return "A";
        case BootSlotName::B:
            return "B";
        case BootSlotName::Unknown:
            break;
    }
    return std::nullopt;
}

[[nodiscard]] std::expected<std::string, LinkError> InfoJson(const DeviceInfo& info) {
    return WriteJson(
        link_json::Info{.device_id = std::string{FormatDeviceId(info.deviceId).View()},
                        .framework_version = kFrameworkVersion,
                        .protocol = kLinkProtocolVersion,
                        .effect = {.name = info.effectName, .version = info.effectVersion},
                        .active_slot = SlotName(info.activeSlot),
                        .settings_schema = info.settingsSchema});
}

[[nodiscard]] std::expected<std::string, LinkError> SettingsGetJson(
    const SettingsPayload& payload) {
    return WriteJson(
        link_json::SettingsSections{.framework = payload.framework, .effect = payload.effect});
}

[[nodiscard]] std::expected<std::string, LinkError> ControlsJson(const ControlList& controls,
                                                                 const ControlValues& values) {
    link_json::Controls reply;
    reply.controls.reserve(controls.Size());
    std::size_t index = 0;
    for (const Control& control : controls.Items()) {
        reply.controls.push_back(link_json::ControlDescription{
            .id = control.id,
            .name = control.name,
            .type = ControlTypeName(control.type),
            .mode = control.type == ControlType::Switch
                        ? std::optional<std::string_view>{SwitchModeName(control.switchMode)}
                        : std::nullopt,
            .min = control.range.minimum,
            .max = control.range.maximum,
            .step = control.range.step,
            .default_value = control.defaultValue,
            .value = values.Value(index)});
        ++index;
    }
    return WriteJson(reply);
}

template <typename T>
[[nodiscard]] std::expected<T, LinkError> ReadRequest(std::string_view json,
                                                      std::string_view request) {
    T value{};
    if (const glz::error_ctx error = glz::read<kTolerantRead>(value, json)) {
        return std::unexpected{LinkError{.code = LinkErrorCode::Malformed,
                                         .message = std::string{request} + ": not readable",
                                         .location = MakeJsonError(error, json, kRequestSection)}};
    }
    return value;
}

[[nodiscard]] std::expected<std::string, LinkError> LogGet(std::string_view json, ILinkHost& host) {
    auto parsed = ReadRequest<link_json::LogRequest>(json, "log.get");
    if (!parsed) {
        return std::unexpected{std::move(parsed.error())};
    }
    const link_json::LogRequest& request = *parsed;
    LogFile file = LogFile::Current;
    if (request.file == kPreviousLog) {
        file = LogFile::Previous;
    } else if (request.file != kCurrentLog) {
        return std::unexpected{LinkError{.code = LinkErrorCode::Invalid,
                                         .message = R"(log.get: "file" is "current" or "previous")",
                                         .location = {}}};
    }
    std::array<char, kLogChunkSize> buffer{};
    const std::expected<LogRead, LinkError> read = host.ReadLog(file, request.offset, buffer);
    if (!read) {
        return std::unexpected{read.error()};
    }
    return WriteJson(link_json::LogChunk{
        .file = file == LogFile::Current ? kCurrentLog : kPreviousLog,
        .offset = request.offset,
        .size = read->fileSize,
        .data = std::string_view{buffer.data(), std::min(read->length, buffer.size())}});
}

[[nodiscard]] LinkError MissingId(std::string_view request) {
    return LinkError{.code = LinkErrorCode::Invalid,
                     .message = std::string{request} + R"(: "id" is missing)",
                     .location = {}};
}

[[nodiscard]] std::expected<std::uint32_t, LinkError> ReadPresetId(std::string_view json,
                                                                   std::string_view request) {
    auto parsed = ReadRequest<link_json::PresetRequest>(json, request);
    if (!parsed) {
        return std::unexpected{std::move(parsed.error())};
    }
    if (!parsed->id) {
        return std::unexpected{MissingId(request)};
    }
    return *parsed->id;
}

[[nodiscard]] std::expected<std::string, LinkError> PresetsListJson(
    const SettingsPayload& payload) {
    link_json::PresetsList reply;
    for (const PresetSummary& summary : ListPresets(payload)) {
        reply.presets.push_back(link_json::PresetEntry{.id = summary.id,
                                                       .name = summary.name,
                                                       .active = summary.active,
                                                       .modified = summary.modified});
    }
    return WriteJson(reply);
}

[[nodiscard]] std::expected<std::string, LinkError> PresetGet(std::string_view json,
                                                              ILinkHost& host) {
    const std::expected<std::uint32_t, LinkError> id = ReadPresetId(json, "presets.get");
    if (!id) {
        return std::unexpected{id.error()};
    }
    const Preset* preset = FindPreset(host.LiveSettings(), *id);
    if (preset == nullptr) {
        return std::unexpected{PresetLinkError(PresetError::NotFound)};
    }
    return WriteJson(*preset);
}

[[nodiscard]] std::expected<std::string, LinkError> Acknowledge(
    std::expected<void, LinkError> result) {
    if (!result) {
        return std::unexpected{std::move(result.error())};
    }
    return std::string{kEmptyObject};
}

template <typename TAction>
[[nodiscard]] std::expected<std::string, LinkError> PresetAction(std::string_view json,
                                                                 std::string_view request,
                                                                 TAction action) {
    const std::expected<std::uint32_t, LinkError> id = ReadPresetId(json, request);
    if (!id) {
        return std::unexpected{id.error()};
    }
    return Acknowledge(action(*id));
}

[[nodiscard]] std::expected<std::string, LinkError> PresetSaveRequest(std::string_view json,
                                                                      ILinkHost& host) {
    std::expected<Preset, LinkError> preset = ParsePresetSave(json, host);
    if (!preset) {
        return std::unexpected{std::move(preset.error())};
    }
    return Acknowledge(host.SavePreset(std::move(*preset)));
}

[[nodiscard]] std::expected<std::string, LinkError> SettingsPutRequest(std::string_view json,
                                                                       ILinkHost& host) {
    const EffectBase* effect = host.Effect();
    if (effect == nullptr) {
        return std::unexpected{LinkError{
            .code = LinkErrorCode::Failed, .message = "no effect to validate", .location = {}}};
    }
    std::expected<SettingsPut, LinkError> put = ParseSettingsPut(json, *effect, host.Controls());
    if (!put) {
        return std::unexpected{std::move(put.error())};
    }
    if (std::expected<void, LinkError> applied = host.ApplySettings(std::move(*put)); !applied) {
        return std::unexpected{std::move(applied.error())};
    }
    return std::string{kEmptyObject};
}

[[nodiscard]] std::expected<std::string, LinkError> Handle(MessageType type, std::string_view body,
                                                           ILinkHost& host) {
    switch (type) {
        case MessageType::Info:
            return InfoJson(host.GetDeviceInfo());
        case MessageType::SettingsGet:
            return SettingsGetJson(host.LiveSettings());
        case MessageType::SettingsPut:
            return SettingsPutRequest(body, host);
        case MessageType::ControlsDescribe:
            return ControlsJson(host.Controls(), host.Values());
        case MessageType::LogGet:
            return LogGet(body, host);
        case MessageType::Reboot:
            host.RequestReboot();
            return std::string{kEmptyObject};
        case MessageType::PresetsList:
            return PresetsListJson(host.LiveSettings());
        case MessageType::PresetsGet:
            return PresetGet(body, host);
        case MessageType::PresetsSave:
            return PresetSaveRequest(body, host);
        case MessageType::PresetsSelect:
            return PresetAction(body, "presets.select",
                                [&host](std::uint32_t id) { return host.SelectPreset(id); });
        case MessageType::PresetsDelete:
            return PresetAction(body, "presets.delete",
                                [&host](std::uint32_t id) { return host.DeletePreset(id); });
        case MessageType::None:
        case MessageType::Hello:
        case MessageType::UpdateBegin:
        case MessageType::UpdateChunk:
        case MessageType::UpdateFinish:
        case MessageType::UpdateAbort:
        case MessageType::UpdateStatus:
            break;
    }
    return std::unexpected{LinkError{
        .code = LinkErrorCode::Unsupported, .message = "unsupported request type", .location = {}}};
}

[[nodiscard]] LinkReply ErrorReply(std::uint8_t type, std::uint16_t requestId,
                                   const LinkError& error) {
    return LinkReply{.header = {.type = type,
                                .flags = static_cast<std::uint8_t>(kFlagResponse | kFlagError),
                                .requestId = requestId},
                     .payload = ErrorJson(error)};
}

}  // namespace

std::string_view LinkErrorName(LinkErrorCode code) noexcept {
    switch (code) {
        case LinkErrorCode::Unsupported:
            return "unsupported";
        case LinkErrorCode::Malformed:
            return "malformed";
        case LinkErrorCode::Invalid:
            return "invalid";
        case LinkErrorCode::TooLarge:
            return "too_large";
        case LinkErrorCode::Failed:
            return "failed";
        case LinkErrorCode::NotFound:
            return "not_found";
    }
    return "failed";
}

LinkError PresetLinkError(PresetError error) {
    LinkErrorCode code = LinkErrorCode::Failed;
    switch (error) {
        case PresetError::NotFound:
            code = LinkErrorCode::NotFound;
            break;
        case PresetError::BadName:
        case PresetError::TooManyPresets:
            code = LinkErrorCode::Invalid;
            break;
        case PresetError::DocumentTooLarge:
            code = LinkErrorCode::TooLarge;
            break;
        case PresetError::Serialization:
            break;
    }
    return LinkError{.code = code, .message = PresetErrorName(error), .location = {}};
}

std::string HelloJson(DeviceId id) {
    std::string json;
    static_cast<void>(
        glz::write_json(link_json::Hello{.device_id = std::string{FormatDeviceId(id).View()},
                                         .protocol = kLinkProtocolVersion},
                        json));
    return json;
}

LinkReply HelloMessage(DeviceId id) {
    return LinkReply{.header = {.type = static_cast<std::uint8_t>(MessageType::Hello),
                                .flags = 0,
                                .requestId = kUnsolicitedRequestId},
                     .payload = HelloJson(id)};
}

std::string ErrorJson(const LinkError& error) {
    std::string json;
    if (glz::write<kEscapingWrite>(link_json::Error{.error = LinkErrorName(error.code),
                                                    .message = error.message,
                                                    .location = error.location},
                                   json)) {
        return R"({"error":"failed","message":"error response not written"})";
    }
    return json;
}

std::expected<SettingsPut, LinkError> ParseSettingsPut(std::string_view json,
                                                       const EffectBase& effect,
                                                       const ControlList& controls) {
    link_json::SettingsSections request;
    if (const glz::error_ctx error = glz::read<kTolerantRead>(request, json)) {
        return std::unexpected{LinkError{.code = LinkErrorCode::Invalid,
                                         .message = "settings.put: not readable",
                                         .location = MakeJsonError(error, json, kSettingsSection)}};
    }
    std::expected<std::string, JsonError> normalized = effect.NormalizeSettings(request.effect.str);
    if (!normalized) {
        return std::unexpected{LinkError{.code = LinkErrorCode::Invalid,
                                         .message = "settings.put: effect settings not readable",
                                         .location = std::move(normalized.error())}};
    }
    SettingsPut put;
    put.powerOn = request.framework.bypass.powerOn;
    put.controls = std::move(request.framework.controls);
    put.values = PrepareStoredControls(controls, put.controls).values;
    put.effect = std::move(*normalized);
    return put;
}

std::expected<Preset, LinkError> ParsePresetSave(std::string_view json, ILinkHost& host) {
    constexpr std::string_view kRequest = "presets.save";
    auto request = ReadRequest<link_json::PresetSave>(json, kRequest);
    if (!request) {
        return std::unexpected{std::move(request.error())};
    }
    if (!request->id) {
        return std::unexpected{MissingId(kRequest)};
    }
    if (!request->settings) {
        return PresetFromLiveState(host.LiveSettings(), *request->id, std::move(request->name));
    }
    const EffectBase* effect = host.Effect();
    if (effect == nullptr) {
        return std::unexpected{LinkError{
            .code = LinkErrorCode::Failed, .message = "no effect to validate", .location = {}}};
    }
    std::expected<SettingsPut, LinkError> settings =
        ParseSettingsPut(request->settings->str, *effect, host.Controls());
    if (!settings) {
        return std::unexpected{std::move(settings.error())};
    }
    return Preset{.id = *request->id,
                  .name = std::move(request->name),
                  .controls = std::move(settings->controls),
                  .effect = glz::raw_json{std::move(settings->effect)}};
}

LinkReply DispatchFrame(const FrameResult& frame, ILinkHost& host) {
    if (!frame) {
        const FrameFailure& failure = frame.error();
        return ErrorReply(
            static_cast<std::uint8_t>(MessageType::None),
            failure.requestId.value_or(kUnsolicitedRequestId),
            LinkError{.code = failure.error == FrameError::TooLarge ? LinkErrorCode::TooLarge
                                                                    : LinkErrorCode::Malformed,
                      .message = std::string{FrameErrorText(failure.error)},
                      .location = {}});
    }
    const FrameHeader& header = frame->header;
    if (header.flags != 0 || header.requestId == kUnsolicitedRequestId) {
        return ErrorReply(header.type, header.requestId,
                          LinkError{.code = LinkErrorCode::Malformed,
                                    .message = "a request has no flags and a request id above 0",
                                    .location = {}});
    }
    const std::string body(frame->payload.begin(), frame->payload.end());
    std::expected<std::string, LinkError> result =
        Handle(static_cast<MessageType>(header.type), body, host);
    if (result && result->size() > kMaxPayloadSize) {
        result = std::unexpected{LinkError{.code = LinkErrorCode::TooLarge,
                                           .message = "the response exceeds one frame",
                                           .location = {}}};
    }
    if (!result) {
        return ErrorReply(header.type, header.requestId, result.error());
    }
    return LinkReply{
        .header = {.type = header.type, .flags = kFlagResponse, .requestId = header.requestId},
        .payload = std::move(*result)};
}

bool LinkTxQueue::Push(const FrameHeader& header, std::span<const std::uint8_t> payload) {
    const std::expected<std::size_t, FrameError> written =
        EncodeFrame(header, payload, std::span{m_buffer}.subspan(m_length));
    if (!written) {
        return false;
    }
    m_length += *written;
    return true;
}

bool LinkTxQueue::Push(const LinkReply& reply) {
    return Push(reply.header, AsBytes(reply.payload));
}

void LinkTxQueue::Consume(std::size_t count) noexcept {
    count = std::min(count, m_length);
    const std::span<std::uint8_t> buffer{m_buffer};
    std::copy(buffer.begin() + static_cast<std::ptrdiff_t>(count),
              buffer.begin() + static_cast<std::ptrdiff_t>(m_length), buffer.begin());
    m_length -= count;
}

}  // namespace pedal
