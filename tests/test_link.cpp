/*
 *  test_link.cpp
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

// Included first to check that the headers are self-contained.
#include <pedal/json_error.h>
#include <pedal/link.h>

#include <doctest/doctest.h>
#include <glaze/json/read.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Glaze reflects only types with linkage: not in the unnamed namespace.
namespace link_test {

constexpr unsigned kSchema = 3;

struct LinkSettings {
    static constexpr unsigned schema = kSchema;

    float gain = 1.0F;
    int mode = 0;
};

// The replies as the host reads them.
struct ErrorReply {
    std::string error;
    std::string message;
    std::optional<pedal::JsonError> location;
    std::optional<std::string> reason;
    std::optional<std::uint32_t> next_offset;
};

struct UpdateBegunReply {
    std::string slot;
    std::size_t max_chunk = 0;
};

struct UpdateChunkedReply {
    std::uint32_t next_offset = 0;
};

struct UpdateCommittedReply {
    std::string slot;
    std::uint32_t size = 0;
    std::string crc32;
    std::string version;
    bool reboot = false;
};

struct SlotStatusReply {
    std::uint32_t size = 0;
    std::string crc32;
    std::string version;
};

struct SlotsStatusReply {
    SlotStatusReply A;  // NOLINT(readability-identifier-naming)
    SlotStatusReply B;  // NOLINT(readability-identifier-naming)
};

struct SessionStatusReply {
    std::string slot;
    std::uint32_t received = 0;
    std::uint32_t size = 0;
};

struct UpdateStatusReply {
    std::optional<std::string> active_slot;
    std::optional<std::string> previous_slot;
    bool trial_pending = false;
    std::optional<unsigned> attempts_left;
    std::string last_result;
    std::optional<SlotsStatusReply> slots;
    std::optional<SessionStatusReply> session;
};

struct EffectReply {
    std::string name;
    std::string version;
};

struct InfoReply {
    std::string device_id;
    std::string framework_version;
    unsigned protocol = 0;
    EffectReply effect;
    std::optional<std::string> active_slot;
    unsigned settings_schema = 0;
};

struct ControlReply {
    std::string id;
    std::string name;
    std::string type;
    std::optional<std::string> mode;
    float min = 0.0F;
    float max = 0.0F;
    float step = 0.0F;
    float default_value = 0.0F;
    float value = 0.0F;
};

struct ControlsReply {
    std::vector<ControlReply> controls;
};

struct LogReply {
    std::string file;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::string data;
};

struct PresetEntryReply {
    std::uint32_t id = 0;
    std::string name;
    bool active = false;
    bool modified = false;
};

struct PresetsListReply {
    std::vector<PresetEntryReply> presets;
};

struct PresetReply {
    std::uint32_t id = 0;
    std::string name;
    pedal::ControlValueMap controls;
    glz::raw_json effect;
};

}  // namespace link_test

namespace {

using link_test::kSchema;
using link_test::LinkSettings;
using pedal::FrameHeader;
using pedal::Gpio;
using pedal::LinkError;
using pedal::LinkErrorCode;
using pedal::LinkReply;
using pedal::MessageType;

constexpr std::uint16_t kRequestId = 42;
constexpr std::uint16_t kRejectedId = 5;
constexpr std::size_t kBoostIndex = 0;
constexpr std::size_t kDepthIndex = 1;
constexpr pedal::ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 1.0F};
constexpr float kDepthDefault = 40.0F;
constexpr float kDepthNow = 55.0F;
constexpr float kDepthMax = 100.0F;
constexpr std::size_t kExtra = 10;
constexpr std::uint8_t kUnknownType = 0x99;
constexpr std::size_t kOversized = pedal::kMaxPayloadSize + 100;
constexpr std::uint8_t kFiller = 0x55;  // no zero bytes: the worst case for COBS

class LinkEffect final : public pedal::Effect<LinkSettings> {
public:
    static constexpr pedal::Hardware kHardware{
        .relay = Gpio{.number = 17},
        .footswitch = Gpio{.number = 5},
        .statusLed = {},
        .controls = {pedal::SwitchControl("boost", "Boost", Gpio{.number = 4}),
                     pedal::EncoderControl("depth", "Depth", Gpio{.number = 6}, Gpio{.number = 12},
                                           kPercent, kDepthDefault)},
        .adc = {},
        .display = {},
    };

    void Process(pedal::AudioBlock& /*block*/,
                 const pedal::ControlValues& /*controls*/) noexcept override {}
};

// app.bin in memory, for the update requests.
class MemorySlot final : public pedal::ISlotWriter {
public:
    pedal::StorageResult Open(pedal::Slot slot) override {
        opened = slot;
        file.clear();
        return {};
    }
    pedal::StorageResult Write(std::span<const std::uint8_t> data) override {
        file.insert(file.end(), data.begin(), data.end());
        return {};
    }
    pedal::StorageResult Close() override { return {}; }
    std::expected<std::size_t, pedal::StorageError> ReadBack(
        std::uint32_t offset, std::span<std::uint8_t> buffer) override {
        const std::size_t count = std::min(buffer.size(), file.size() - offset);
        std::copy_n(file.begin() + offset, count, buffer.begin());
        return count;
    }
    void Discard() override {}

    std::optional<pedal::Slot> opened;
    std::vector<std::uint8_t> file;
};

// Both boot-state copies in memory.
class MemoryBootState final : public pedal::IBootStateStore {
public:
    std::optional<pedal::SelectedBootState> Load() override { return current; }
    pedal::StorageResult Write(const pedal::BootStateWrite& write) override {
        current = pedal::SelectedBootState{.state = write.state, .copy = write.target};
        return {};
    }

    std::optional<pedal::SelectedBootState> current;
};

class FakeHost final : public pedal::ILinkHost {
public:
    pedal::DeviceInfo GetDeviceInfo() override { return info; }
    const pedal::SettingsPayload& LiveSettings() override { return payload; }
    const pedal::EffectBase* Effect() override { return effect; }
    const pedal::ControlList& Controls() override { return LinkEffect::kHardware.controls; }
    const pedal::ControlValues& Values() override { return values; }

    std::expected<void, LinkError> ApplySettings(pedal::SettingsPut put) override {
        if (applyError.has_value()) {
            return std::unexpected{*applyError};
        }
        applied = std::move(put);
        return {};
    }

    std::expected<pedal::LogRead, LinkError> ReadLog(pedal::LogFile file, std::uint64_t offset,
                                                     std::span<char> buffer) override {
        if (logError.has_value()) {
            return std::unexpected{*logError};
        }
        lastLogFile = file;
        const std::string& text = file == pedal::LogFile::Current ? currentLog : previousLog;
        const std::size_t start = std::min<std::size_t>(offset, text.size());
        const std::size_t length = std::min(buffer.size(), text.size() - start);
        std::copy_n(text.begin() + static_cast<std::ptrdiff_t>(start), length, buffer.begin());
        return pedal::LogRead{.fileSize = text.size(), .length = length};
    }

    void RequestReboot() override { ++reboots; }

    // As the kernel does it, without the effect and the controls.
    std::expected<void, LinkError> SavePreset(pedal::Preset preset) override {
        if (auto stored = pedal::StorePreset(payload, std::move(preset), limits); !stored) {
            return std::unexpected{pedal::PresetLinkError(stored.error())};
        }
        return {};
    }

    std::expected<void, LinkError> SelectPreset(std::uint32_t id) override {
        auto selection = pedal::PreparePresetSelection(payload, id, LinkEffect::kHardware.controls);
        if (!selection) {
            return std::unexpected{pedal::PresetLinkError(selection.error())};
        }
        pedal::CommitPresetSelection(payload, *selection);
        selected = std::move(*selection);
        return {};
    }

    std::expected<void, LinkError> DeletePreset(std::uint32_t id) override {
        if (auto deleted = pedal::DeletePreset(payload, id); !deleted) {
            return std::unexpected{pedal::PresetLinkError(deleted.error())};
        }
        return {};
    }

    // As the kernel does it, without bypass, card checks and log.
    std::expected<pedal::Slot, pedal::UpdateFailure> UpdateBegin(
        const pedal::UpdateRequest& request) override {
        return session.Begin(request, now);
    }
    std::expected<std::uint32_t, pedal::UpdateFailure> UpdateChunk(
        std::uint32_t offset, std::span<const std::uint8_t> data) override {
        return session.Chunk(offset, data, now);
    }
    std::expected<pedal::UpdateSwitched, pedal::UpdateFailure> UpdateCommit() override {
        auto switched = session.Commit(now);
        if (switched) {
            RequestReboot();
        }
        return switched;
    }
    std::expected<void, pedal::UpdateFailure> UpdateAbort() override { return session.Abort(); }
    pedal::UpdateStatusReport UpdateStatus() override {
        return pedal::UpdateStatusReport{
            .bootState = bootState.current ? std::optional{bootState.current->state} : std::nullopt,
            .lastSession = session.LastOutcome(),
            .session = session.Progress()};
    }

    pedal::DeviceInfo info{.deviceId = pedal::DeviceId{.vendor = 0x1234, .deviceType = 2},
                           .effectName = "test",
                           .effectVersion = "2.1.0",
                           .activeSlot = pedal::BootSlotName::B,
                           .settingsSchema = kSchema};
    pedal::SettingsPayload payload;
    const pedal::EffectBase* effect = nullptr;
    pedal::ControlValues values;
    std::optional<pedal::SettingsPut> applied;
    std::optional<LinkError> applyError;
    std::optional<LinkError> logError;
    std::string currentLog;
    std::string previousLog;
    std::optional<pedal::LogFile> lastLogFile;
    int reboots = 0;
    pedal::SettingsLimits limits;
    std::optional<pedal::PresetSelection> selected;
    MemorySlot slot;
    MemoryBootState bootState;
    pedal::WritePolicy policy;
    pedal::UpdateSession session{slot, bootState, policy};
    std::chrono::milliseconds now{0};
};

LinkReply Send(FakeHost& host, std::uint8_t type, std::string_view body,
               std::uint16_t requestId = kRequestId, std::uint8_t flags = 0) {
    const std::vector<std::uint8_t> bytes(body.begin(), body.end());
    const pedal::FrameResult frame{pedal::FrameView{
        .header = {.type = type, .flags = flags, .requestId = requestId}, .payload = bytes}};
    return pedal::DispatchFrame(frame, host);
}

LinkReply Send(FakeHost& host, MessageType type, std::string_view body = "{}") {
    return Send(host, static_cast<std::uint8_t>(type), body);
}

template <typename T>
T Parse(const std::string& json) {
    T value{};
    const glz::error_ctx error = glz::read_json(value, json);
    INFO(json);
    REQUIRE_FALSE(error);
    return value;
}

bool IsError(const LinkReply& reply) {
    return reply.header.flags == (pedal::kFlagResponse | pedal::kFlagError);
}

bool IsSuccess(const LinkReply& reply, MessageType type) {
    return reply.header.flags == pedal::kFlagResponse &&
           reply.header.type == static_cast<std::uint8_t>(type) &&
           reply.header.requestId == kRequestId;
}

}  // namespace

TEST_CASE("hello names the device and the protocol") {
    const pedal::DeviceId id{.vendor = 0x1234, .deviceType = 2};
    CHECK(pedal::HelloJson(id) == R"({"device_id":"0x0000123400000002","protocol":1})");
    const LinkReply hello = pedal::HelloMessage(id);
    CHECK(hello.header == FrameHeader{.type = 0x01, .flags = 0, .requestId = 0});
    CHECK(hello.payload == pedal::HelloJson(id));
}

TEST_CASE("info reports device, framework, effect and slot") {
    FakeHost host;
    LinkReply reply = Send(host, MessageType::Info);
    REQUIRE(IsSuccess(reply, MessageType::Info));
    auto info = Parse<link_test::InfoReply>(reply.payload);
    CHECK(info.device_id == "0x0000123400000002");
    CHECK(info.framework_version == pedal::kFrameworkVersion);
    CHECK(info.protocol == pedal::kLinkProtocolVersion);
    CHECK(info.effect.name == "test");
    CHECK(info.effect.version == "2.1.0");
    CHECK(info.active_slot == std::optional<std::string>{"B"});
    CHECK(info.settings_schema == kSchema);

    host.info.activeSlot = pedal::BootSlotName::Unknown;
    reply = Send(host, MessageType::Info);
    CHECK(reply.payload.find("active_slot") == std::string::npos);
    host.info.activeSlot = pedal::BootSlotName::A;
    info = Parse<link_test::InfoReply>(Send(host, MessageType::Info).payload);
    CHECK(info.active_slot == std::optional<std::string>{"A"});
}

TEST_CASE("unknown request types and pedal-only messages are unsupported") {
    FakeHost host;
    for (const std::uint8_t type : {kUnknownType, static_cast<std::uint8_t>(MessageType::None),
                                    static_cast<std::uint8_t>(MessageType::Hello)}) {
        const LinkReply reply = Send(host, type, "{}");
        CHECK(IsError(reply));
        CHECK(reply.header.type == type);
        CHECK(reply.header.requestId == kRequestId);
        const auto error = Parse<link_test::ErrorReply>(reply.payload);
        CHECK(error.error == "unsupported");
        CHECK_FALSE(error.location.has_value());
    }
}

TEST_CASE("a request needs a request id and no flags") {
    FakeHost host;
    const auto info = static_cast<std::uint8_t>(MessageType::Info);
    for (const LinkReply& reply :
         {Send(host, info, "{}", 0), Send(host, info, "{}", kRequestId, pedal::kFlagResponse)}) {
        CHECK(IsError(reply));
        CHECK(Parse<link_test::ErrorReply>(reply.payload).error == "malformed");
    }
}

TEST_CASE("unreadable frames get an error of type none") {
    FakeHost host;
    const pedal::FrameResult badCrc{std::unexpected{
        pedal::FrameFailure{.error = pedal::FrameError::BadCrc, .requestId = kRejectedId}}};
    LinkReply reply = pedal::DispatchFrame(badCrc, host);
    CHECK(reply.header == FrameHeader{.type = 0,
                                      .flags = pedal::kFlagResponse | pedal::kFlagError,
                                      .requestId = kRejectedId});
    auto error = Parse<link_test::ErrorReply>(reply.payload);
    CHECK(error.error == "malformed");
    CHECK(error.message == "CRC32 mismatch");

    const pedal::FrameResult tooLarge{std::unexpected{
        pedal::FrameFailure{.error = pedal::FrameError::TooLarge, .requestId = {}}}};
    reply = pedal::DispatchFrame(tooLarge, host);
    CHECK(reply.header.requestId == 0);
    CHECK(Parse<link_test::ErrorReply>(reply.payload).error == "too_large");

    for (const pedal::FrameError frameError :
         {pedal::FrameError::BadEncoding, pedal::FrameError::TooShort,
          pedal::FrameError::OutputTooSmall}) {
        const pedal::FrameResult rejected{
            std::unexpected{pedal::FrameFailure{.error = frameError, .requestId = {}}}};
        error = Parse<link_test::ErrorReply>(pedal::DispatchFrame(rejected, host).payload);
        CHECK(error.error == "malformed");
        CHECK_FALSE(error.message.empty());
    }
}

TEST_CASE("error names") {
    CHECK(pedal::LinkErrorName(LinkErrorCode::Unsupported) == "unsupported");
    CHECK(pedal::LinkErrorName(LinkErrorCode::Malformed) == "malformed");
    CHECK(pedal::LinkErrorName(LinkErrorCode::Invalid) == "invalid");
    CHECK(pedal::LinkErrorName(LinkErrorCode::TooLarge) == "too_large");
    CHECK(pedal::LinkErrorName(LinkErrorCode::Failed) == "failed");
    CHECK(pedal::LinkErrorName(LinkErrorCode::NotFound) == "not_found");
    CHECK(pedal::LinkErrorName(LinkErrorCode::Conflict) == "conflict");
    CHECK(pedal::ErrorJson(LinkError{
              .code = LinkErrorCode::Failed, .message = "x", .location = {}, .update = {}}) ==
          R"({"error":"failed","message":"x"})");
}

TEST_CASE("settings.get returns the framework and effect sections only") {
    FakeHost host;
    host.payload.framework.controls = {{"depth", kDepthNow}};
    host.payload.effect = glz::raw_json{std::string{R"({"schema":3,"gain":0.5})"}};
    pedal::Preset lead;
    lead.id = 1;
    lead.name = "Lead";
    host.payload.presets.push_back(lead);
    const LinkReply reply = Send(host, MessageType::SettingsGet);
    REQUIRE(IsSuccess(reply, MessageType::SettingsGet));
    CHECK(reply.payload.find(R"("effect":{"schema":3,"gain":0.5})") != std::string::npos);
    CHECK(reply.payload.find(R"("controls":{"depth":55})") != std::string::npos);
    CHECK(reply.payload.find(R"("powerOn":"last")") != std::string::npos);
    CHECK(reply.payload.find("presets") == std::string::npos);
    CHECK(reply.payload.find("Lead") == std::string::npos);
}

TEST_CASE("a response beyond one frame is too large") {
    FakeHost host;
    host.payload.effect = glz::raw_json{R"({"pad":")" + std::string(kOversized, 'x') + R"("})"};
    const LinkReply reply = Send(host, MessageType::SettingsGet);
    CHECK(IsError(reply));
    CHECK(Parse<link_test::ErrorReply>(reply.payload).error == "too_large");
}

TEST_CASE("settings.put validates, normalizes and hands the settings over") {
    LinkEffect effect;
    FakeHost host;
    host.effect = &effect;

    SUBCASE("valid") {
        const LinkReply reply = Send(
            host, MessageType::SettingsPut,
            R"({"framework":{"bypass":{"powerOn":"engaged"},"controls":{"depth":150,"boost":1}},)"
            R"("effect":{"gain":0.5},"presets":[]})");
        REQUIRE(IsSuccess(reply, MessageType::SettingsPut));
        CHECK(reply.payload == "{}");
        REQUIRE(host.applied.has_value());
        const pedal::SettingsPut& put = *host.applied;
        CHECK(put.powerOn == pedal::BypassPowerOn::Engaged);
        CHECK(put.controls.at("depth") == kDepthMax);  // clamped
        CHECK(put.controls.at("boost") == 1.0F);
        CHECK(put.values.at(kDepthIndex) == kDepthMax);
        CHECK(put.values.at(kBoostIndex) == 1.0F);
        CHECK(put.effect.find(R"("schema":3)") != std::string::npos);
        CHECK(put.effect.find(R"("gain":0.5)") != std::string::npos);
        CHECK(put.effect.find(R"("mode":0)") != std::string::npos);  // default filled in
    }

    SUBCASE("missing sections take the defaults") {
        REQUIRE(IsSuccess(Send(host, MessageType::SettingsPut, "{}"), MessageType::SettingsPut));
        REQUIRE(host.applied.has_value());
        CHECK(host.applied->powerOn == pedal::BypassPowerOn::Last);
        CHECK(host.applied->controls.at("depth") == kDepthDefault);
        CHECK(host.applied->values.at(kDepthIndex) == kDepthDefault);
    }

    SUBCASE("a wrong effect value names its place in the effect section") {
        const LinkReply reply =
            Send(host, MessageType::SettingsPut, "{\"effect\": {\n  \"gain\": \"loud\"\n}}");
        CHECK(IsError(reply));
        const auto error = Parse<link_test::ErrorReply>(reply.payload);
        CHECK(error.error == "invalid");
        REQUIRE(error.location.has_value());
        CHECK(error.location->section == "effect");
        CHECK(error.location->line == 2);
        CHECK(error.location->column > 1);
        CHECK_FALSE(error.location->reason.empty());
        CHECK_FALSE(host.applied.has_value());
    }

    SUBCASE("unreadable JSON names its place in the request") {
        const LinkReply reply = Send(host, MessageType::SettingsPut, "{\n\"framework\": [}");
        const auto error = Parse<link_test::ErrorReply>(reply.payload);
        CHECK(error.error == "invalid");
        REQUIRE(error.location.has_value());
        CHECK(error.location->section == "settings");
        CHECK(error.location->line == 2);
        CHECK_FALSE(host.applied.has_value());
    }

    SUBCASE("the host's refusal is passed on") {
        host.applyError = LinkError{
            .code = LinkErrorCode::Failed, .message = "no storage", .location = {}, .update = {}};
        const auto error =
            Parse<link_test::ErrorReply>(Send(host, MessageType::SettingsPut, "{}").payload);
        CHECK(error.error == "failed");
        CHECK(error.message == "no storage");
    }

    SUBCASE("without an effect nothing can be validated") {
        host.effect = nullptr;
        const auto error =
            Parse<link_test::ErrorReply>(Send(host, MessageType::SettingsPut, "{}").payload);
        CHECK(error.error == "failed");
    }
}

TEST_CASE("controls.describe lists the declarations with their values") {
    FakeHost host;
    host.values.Reset(LinkEffect::kHardware.controls);
    host.values.Set(kDepthIndex, kDepthNow);
    const LinkReply reply = Send(host, MessageType::ControlsDescribe);
    REQUIRE(IsSuccess(reply, MessageType::ControlsDescribe));
    const auto described = Parse<link_test::ControlsReply>(reply.payload);
    REQUIRE(described.controls.size() == 2);
    const link_test::ControlReply& boost = described.controls.at(kBoostIndex);
    CHECK(boost.id == "boost");
    CHECK(boost.type == "switch");
    CHECK(boost.mode == std::optional<std::string>{"toggle"});
    const link_test::ControlReply& depth = described.controls.at(kDepthIndex);
    CHECK(depth.id == "depth");
    CHECK(depth.name == "Depth");
    CHECK(depth.type == "encoder");
    CHECK_FALSE(depth.mode.has_value());
    CHECK(depth.min == 0.0F);
    CHECK(depth.max == kDepthMax);
    CHECK(depth.step == 1.0F);
    CHECK(depth.default_value == kDepthDefault);
    CHECK(depth.value == kDepthNow);
}

TEST_CASE("log.get returns a chunk of the log file") {
    FakeHost host;
    host.currentLog = "line one\nline two\n";
    host.previousLog = "old";

    SUBCASE("from an offset") {
        const LinkReply reply = Send(host, MessageType::LogGet, R"({"offset":5})");
        REQUIRE(IsSuccess(reply, MessageType::LogGet));
        const auto chunk = Parse<link_test::LogReply>(reply.payload);
        CHECK(chunk.file == "current");
        CHECK(chunk.offset == 5);
        CHECK(chunk.size == host.currentLog.size());
        CHECK(chunk.data == "one\nline two\n");
    }

    SUBCASE("the previous file") {
        const auto chunk = Parse<link_test::LogReply>(
            Send(host, MessageType::LogGet, R"({"file":"previous"})").payload);
        CHECK(host.lastLogFile == pedal::LogFile::Previous);
        CHECK(chunk.file == "previous");
        CHECK(chunk.data == "old");
    }

    SUBCASE("at most one chunk, control characters escaped") {
        host.currentLog = std::string(pedal::kLogChunkSize + kExtra, '\x01');
        const LinkReply reply = Send(host, MessageType::LogGet);
        REQUIRE(IsSuccess(reply, MessageType::LogGet));
        CHECK(reply.payload.size() <= pedal::kMaxPayloadSize);
        const auto chunk = Parse<link_test::LogReply>(reply.payload);
        CHECK(chunk.data.size() == pedal::kLogChunkSize);
        CHECK(chunk.size == pedal::kLogChunkSize + kExtra);
    }

    SUBCASE("an unknown file is invalid") {
        const auto error = Parse<link_test::ErrorReply>(
            Send(host, MessageType::LogGet, R"({"file":"other"})").payload);
        CHECK(error.error == "invalid");
    }

    SUBCASE("an unreadable request is malformed") {
        const auto error =
            Parse<link_test::ErrorReply>(Send(host, MessageType::LogGet, "offset=3").payload);
        CHECK(error.error == "malformed");
        REQUIRE(error.location.has_value());
        CHECK(error.location->section == "request");
    }

    SUBCASE("a read failure is passed on") {
        host.logError = LinkError{
            .code = LinkErrorCode::Failed, .message = "no card", .location = {}, .update = {}};
        const auto error = Parse<link_test::ErrorReply>(Send(host, MessageType::LogGet).payload);
        CHECK(error.error == "failed");
        CHECK(error.message == "no card");
    }
}

TEST_CASE("reboot is acknowledged before it happens") {
    FakeHost host;
    const LinkReply reply = Send(host, MessageType::Reboot);
    REQUIRE(IsSuccess(reply, MessageType::Reboot));
    CHECK(reply.payload == "{}");
    CHECK(host.reboots == 1);
}

TEST_CASE("the transmit queue holds two frames of the largest size") {
    static pedal::LinkTxQueue queue;  // static storage, as in the framework
    static pedal::FrameDecoder decoder;
    queue.Clear();
    decoder.Reset();
    const FrameHeader header{.type = 0x20, .flags = pedal::kFlagResponse, .requestId = 9};
    const std::vector<std::uint8_t> largest(pedal::kMaxPayloadSize, kFiller);

    CHECK(queue.Empty());
    CHECK(queue.HasRoomForFrame());
    REQUIRE(queue.Push(header, largest));
    CHECK(queue.HasRoomForFrame());
    REQUIRE(queue.Push(pedal::HelloMessage(pedal::DeviceId{.vendor = 1, .deviceType = 1})));
    CHECK_FALSE(queue.HasRoomForFrame());
    const std::vector<std::uint8_t> tooLarge(pedal::kMaxPayloadSize + 1, kFiller);
    CHECK_FALSE(queue.Push(header, tooLarge));

    // Sent in two parts, the bytes decode to the same frames.
    std::vector<FrameHeader> received;
    std::size_t largestPayload = 0;
    const auto feed = [&](std::span<const std::uint8_t> bytes) {
        for (const std::uint8_t byte : bytes) {
            if (const std::optional<pedal::FrameResult> frame = decoder.Push(byte)) {
                REQUIRE(frame->has_value());
                received.push_back((*frame)->header);
                largestPayload = std::max(largestPayload, (*frame)->payload.size());
            }
        }
    };
    const std::size_t part = queue.Pending().size() / 3;
    feed(queue.Pending().first(part));
    queue.Consume(part);
    feed(queue.Pending());
    queue.Consume(queue.Pending().size() + 1);  // more than pending: empties it
    CHECK(queue.Empty());
    REQUIRE(received.size() == 2);
    CHECK(received.at(0) == header);
    CHECK(received.at(1).type == static_cast<std::uint8_t>(MessageType::Hello));
    CHECK(largestPayload == pedal::kMaxPayloadSize);

    REQUIRE(queue.Push(header, largest));
    REQUIRE(queue.Push(header, largest));
    CHECK_FALSE(queue.Push(header, std::span<const std::uint8_t>{}));  // full
    queue.Clear();
    CHECK(queue.Empty());
}

TEST_CASE("effect settings are normalized without being applied") {
    LinkEffect effect;
    const std::expected<std::string, pedal::JsonError> normalized =
        effect.NormalizeSettings(R"({"gain":0.5,"unknown":1})");
    REQUIRE(normalized.has_value());
    CHECK(normalized->find(R"("schema":3)") != std::string::npos);
    CHECK(normalized->find(R"("gain":0.5)") != std::string::npos);
    CHECK(normalized->find("unknown") == std::string::npos);
    CHECK(effect.SerializeSettings().value().find(R"("gain":1)") != std::string::npos);

    const auto failed = pedal::SettingsCodec<LinkSettings>::Normalize(R"({"mode":"x"})");
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().section == pedal::kEffectSection);
    CHECK(failed.error().line == 1);
    CHECK(failed.error().offset > 0);
}

TEST_CASE("JSON error locations count lines and columns") {
    LinkSettings settings;
    const std::string_view text = "{\n  \"gain\": true\n}";
    const glz::error_ctx error = glz::read_json(settings, text);
    REQUIRE(error);
    const pedal::JsonError location = pedal::MakeJsonError(error, text, "here");
    CHECK(location.section == "here");
    CHECK(location.line == 2);
    CHECK(location.column == location.offset - 1);  // the line starts after "{\n"
    CHECK_FALSE(location.reason.empty());

    // An offset beyond the text is clamped to its end.
    glz::error_ctx beyond = error;
    beyond.count = text.size() + kExtra;
    CHECK(pedal::MakeJsonError(beyond, text).offset == text.size());
}

namespace {

constexpr std::uint32_t kSongA = 7;
constexpr std::uint32_t kSongB = 9;
constexpr std::uint32_t kSongC = 12;
constexpr std::size_t kTinyDocument = 64;
constexpr float kSongADepth = 30.0F;

pedal::Preset MakePreset(std::uint32_t id, std::string name, float depth, std::string effect) {
    pedal::Preset preset;
    preset.id = id;
    preset.name = std::move(name);
    preset.controls = {{"depth", depth}};
    preset.effect = glz::raw_json{std::move(effect)};
    return preset;
}

struct PresetFixture {
    LinkEffect effect;
    FakeHost host;

    PresetFixture() {
        host.effect = &effect;
        host.payload.presets.push_back(
            MakePreset(kSongA, "Song A", kSongADepth, R"({"schema":3,"gain":0.25,"mode":1})"));
        host.payload.presets.push_back(
            MakePreset(kSongB, "Song B", kDepthNow, R"({"schema":3,"gain":2,"mode":0})"));
    }

    link_test::ErrorReply Error(MessageType type, std::string_view body) {
        const LinkReply reply = Send(host, type, body);
        REQUIRE(IsError(reply));
        return Parse<link_test::ErrorReply>(reply.payload);
    }
};

}  // namespace

TEST_CASE("presets.list reports id, name, active and modified") {
    PresetFixture f;
    auto list = Parse<link_test::PresetsListReply>(Send(f.host, MessageType::PresetsList).payload);
    REQUIRE(list.presets.size() == 2);
    CHECK(list.presets.at(0).id == kSongA);
    CHECK(list.presets.at(0).name == "Song A");
    CHECK_FALSE(list.presets.at(0).active);

    f.host.payload.framework.activePreset = kSongB;
    f.host.payload.framework.modified = true;
    list = Parse<link_test::PresetsListReply>(Send(f.host, MessageType::PresetsList).payload);
    CHECK_FALSE(list.presets.at(0).modified);  // only the active preset is modified
    CHECK(list.presets.at(1).active);
    CHECK(list.presets.at(1).modified);

    f.host.payload.presets.clear();
    CHECK(Send(f.host, MessageType::PresetsList).payload == R"({"presets":[]})");
}

TEST_CASE("presets.get returns one preset") {
    PresetFixture f;
    const LinkReply reply = Send(f.host, MessageType::PresetsGet, R"({"id":7})");
    REQUIRE(IsSuccess(reply, MessageType::PresetsGet));
    const auto preset = Parse<link_test::PresetReply>(reply.payload);
    CHECK(preset.id == kSongA);
    CHECK(preset.name == "Song A");
    CHECK(preset.controls.at("depth") == kSongADepth);
    CHECK(preset.effect.str == R"({"schema":3,"gain":0.25,"mode":1})");

    CHECK(f.Error(MessageType::PresetsGet, R"({"id":99})").error == "not_found");
    CHECK(f.Error(MessageType::PresetsGet, "{}").error == "invalid");
    const auto unreadable = f.Error(MessageType::PresetsGet, "[");
    CHECK(unreadable.error == "malformed");
    REQUIRE(unreadable.location.has_value());
    CHECK(unreadable.location->section == "request");
}

TEST_CASE("presets.save stores a validated payload or the live state") {
    PresetFixture f;

    SUBCASE("from a payload: normalized, clamped, added") {
        const LinkReply reply =
            Send(f.host, MessageType::PresetsSave,
                 R"({"id":12,"name":"Song C","settings":{"framework":{"controls":{"depth":300},)"
                 R"("bypass":{"powerOn":"engaged"}},"effect":{"gain":0.5}}})");
        REQUIRE(IsSuccess(reply, MessageType::PresetsSave));
        CHECK(reply.payload == "{}");
        const pedal::Preset* stored = pedal::FindPreset(f.host.payload, kSongC);
        REQUIRE(stored != nullptr);
        CHECK(stored->name == "Song C");
        CHECK(stored->controls.at("depth") == kDepthMax);
        CHECK(stored->controls.at("boost") == 0.0F);  // default added
        CHECK(stored->effect.str.find(R"("schema":3)") != std::string::npos);
        CHECK(stored->effect.str.find(R"("gain":0.5)") != std::string::npos);
        // Not part of a preset: the live bypass mode stays.
        CHECK(f.host.payload.framework.bypass.powerOn == pedal::BypassPowerOn::Last);
    }

    SUBCASE("from the live state, replacing a preset") {
        f.host.payload.framework.controls = {{"depth", kDepthDefault}};
        f.host.payload.effect = glz::raw_json{std::string{R"({"schema":3,"gain":4,"mode":2})"}};
        REQUIRE(IsSuccess(Send(f.host, MessageType::PresetsSave, R"({"id":7,"name":"Song A2"})"),
                          MessageType::PresetsSave));
        REQUIRE(f.host.payload.presets.size() == 2);
        const pedal::Preset* stored = pedal::FindPreset(f.host.payload, kSongA);
        REQUIRE(stored != nullptr);
        CHECK(stored->name == "Song A2");
        CHECK(stored->controls.at("depth") == kDepthDefault);
        CHECK(stored->effect.str == R"({"schema":3,"gain":4,"mode":2})");
    }

    SUBCASE("a wrong effect value is rejected with its location") {
        const auto error =
            f.Error(MessageType::PresetsSave,
                    R"({"id":12,"name":"Song C","settings":{"effect":{"gain":"loud"}}})");
        CHECK(error.error == "invalid");
        REQUIRE(error.location.has_value());
        CHECK(error.location->section == "effect");
        CHECK(f.host.payload.presets.size() == 2);
    }

    SUBCASE("limits and names") {
        CHECK(f.Error(MessageType::PresetsSave, R"({"name":"x"})").error == "invalid");
        CHECK(f.Error(MessageType::PresetsSave, R"({"id":12,"name":""})").error == "invalid");
        f.host.limits.maxPresets = 2;
        const auto tooMany = f.Error(MessageType::PresetsSave, R"({"id":12,"name":"Song C"})");
        CHECK(tooMany.error == "invalid");
        CHECK(tooMany.message == "too many presets");
        // Replacing an existing preset does not add one.
        CHECK(IsSuccess(Send(f.host, MessageType::PresetsSave, R"({"id":9,"name":"B"})"),
                        MessageType::PresetsSave));
        f.host.limits.maxDocumentSize = kTinyDocument;
        CHECK(f.Error(MessageType::PresetsSave, R"({"id":9,"name":"B"})").error == "too_large");
        CHECK(f.Error(MessageType::PresetsSave, "nope").error == "malformed");
        CHECK(f.host.payload.presets.size() == 2);
    }

    SUBCASE("without an effect a payload cannot be validated") {
        f.host.effect = nullptr;
        CHECK(f.Error(MessageType::PresetsSave, R"({"id":12,"name":"C","settings":{}})").error ==
              "failed");
    }
}

TEST_CASE("presets.select and presets.delete") {
    PresetFixture f;
    f.host.payload.framework.modified = true;
    REQUIRE(IsSuccess(Send(f.host, MessageType::PresetsSelect, R"({"id":7})"),
                      MessageType::PresetsSelect));
    CHECK(f.host.payload.framework.activePreset == kSongA);
    CHECK_FALSE(f.host.payload.framework.modified);
    CHECK(f.host.payload.framework.controls.at("depth") == kSongADepth);
    CHECK(f.host.payload.effect.str == R"({"schema":3,"gain":0.25,"mode":1})");
    REQUIRE(f.host.selected.has_value());
    CHECK(f.host.selected->values.at(kDepthIndex) == kSongADepth);

    CHECK(f.Error(MessageType::PresetsSelect, R"({"id":99})").error == "not_found");
    CHECK(f.Error(MessageType::PresetsSelect, "{}").error == "invalid");

    REQUIRE(IsSuccess(Send(f.host, MessageType::PresetsDelete, R"({"id":7})"),
                      MessageType::PresetsDelete));
    CHECK(f.host.payload.presets.size() == 1);
    CHECK_FALSE(f.host.payload.framework.activePreset.has_value());
    CHECK(f.host.payload.framework.controls.at("depth") == kSongADepth);  // live state kept
    CHECK(f.Error(MessageType::PresetsDelete, R"({"id":7})").error == "not_found");
    CHECK(f.Error(MessageType::PresetsDelete, "[").error == "malformed");
}

// --- update.* (task group 20) --------------------------------------------------

namespace {

constexpr std::size_t kImageSize = 10000;
constexpr std::uint8_t kImageSeed = 7;
constexpr unsigned kImageStep = 31;  // a byte pattern without long runs
constexpr unsigned kByteMask = 0xFF;
constexpr std::uint32_t kBadOffset = 3;
constexpr std::uint32_t kOldSize = 0x2000;
constexpr std::uint32_t kOldCrc = 0xCAFE'F00D;
constexpr std::uint32_t kOldVersion = 0x0100'0002;  // 1.0.2
constexpr std::uint32_t kBootSequence = 4;
constexpr std::size_t kHalf = kImageSize / 2;
constexpr std::uint8_t kAttemptsLeft = 2;

std::vector<std::uint8_t> MakeImage() {
    std::vector<std::uint8_t> image(kImageSize);
    std::uint8_t value = kImageSeed;
    for (std::uint8_t& byte : image) {
        byte = value;
        value = static_cast<std::uint8_t>((value * kImageStep) + 1U);
    }
    return image;
}

std::string HexDigest(const pedal::Sha256::Digest& digest) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr unsigned kNibble = 4;
    constexpr unsigned kLowMask = 0xF;
    std::string hex;
    for (const std::uint8_t byte : digest) {
        hex += kDigits.at(byte >> kNibble);
        hex += kDigits.at(byte & kLowMask);
    }
    return hex;
}

std::string BeginBody(const std::vector<std::uint8_t>& image, std::string_view version = "1.2.3") {
    return R"({"size":)" + std::to_string(image.size()) + R"(,"sha256":")" +
           HexDigest(pedal::ComputeSha256(image)) + R"(","version":")" + std::string{version} +
           R"("})";
}

// offset u32 LE, then the data.
std::string ChunkBody(std::uint32_t offset, std::span<const std::uint8_t> data) {
    constexpr unsigned kBitsPerByte = 8;
    std::string body;
    for (std::size_t index = 0; index < pedal::kUpdateChunkHeaderSize; ++index) {
        body += static_cast<char>((offset >> (kBitsPerByte * index)) & kByteMask);
    }
    body.append(data.begin(), data.end());
    return body;
}

pedal::BootState ConfirmedOnA() {
    pedal::BootState state{};
    state.sequence = kBootSequence;
    state.active = pedal::Slot::A;
    state.previous = pedal::Slot::B;
    state.Image(pedal::Slot::A) = {.size = kOldSize, .crc32 = kOldCrc, .version = kOldVersion};
    state.Image(pedal::Slot::B) = state.Image(pedal::Slot::A);
    return state;
}

struct UpdateFixture {
    UpdateFixture() {
        host.bootState.current =
            pedal::SelectedBootState{.state = ConfirmedOnA(), .copy = pedal::BootStateCopy::First};
    }

    link_test::ErrorReply Error(MessageType type, std::string_view body = "{}") {
        const LinkReply reply = Send(host, type, body);
        REQUIRE(IsError(reply));
        return Parse<link_test::ErrorReply>(reply.payload);
    }

    std::vector<std::uint8_t> image = MakeImage();
    FakeHost host;
};

}  // namespace

TEST_CASE("update: begin, chunks and commit switch the boot state to the new slot") {
    UpdateFixture f;
    const LinkReply begun = Send(f.host, MessageType::UpdateBegin, BeginBody(f.image));
    REQUIRE(IsSuccess(begun, MessageType::UpdateBegin));
    const auto begin = Parse<link_test::UpdateBegunReply>(begun.payload);
    CHECK(begin.slot == "B");
    CHECK(begin.max_chunk == pedal::kMaxPayloadSize - pedal::kUpdateChunkHeaderSize);

    const std::span<const std::uint8_t> bytes{f.image};
    for (const auto& [offset, part] :
         {std::pair{std::size_t{0}, bytes.first(kHalf)}, std::pair{kHalf, bytes.subspan(kHalf)}}) {
        const LinkReply reply = Send(f.host, MessageType::UpdateChunk,
                                     ChunkBody(static_cast<std::uint32_t>(offset), part));
        REQUIRE(IsSuccess(reply, MessageType::UpdateChunk));
        CHECK(Parse<link_test::UpdateChunkedReply>(reply.payload).next_offset ==
              offset + part.size());
    }

    auto status =
        Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload);
    REQUIRE(status.session.has_value());
    CHECK(status.session->slot == "B");
    CHECK(status.session->received == kImageSize);
    CHECK(status.session->size == kImageSize);

    const LinkReply committed = Send(f.host, MessageType::UpdateCommit);
    REQUIRE(IsSuccess(committed, MessageType::UpdateCommit));
    const auto commit = Parse<link_test::UpdateCommittedReply>(committed.payload);
    CHECK(commit.slot == "B");
    CHECK(commit.size == kImageSize);
    CHECK(commit.crc32.size() == std::string_view{"0x12345678"}.size());
    CHECK(commit.crc32.starts_with("0x"));
    CHECK(commit.version == "1.2.3");
    CHECK(commit.reboot);
    CHECK(f.host.reboots == 1);
    CHECK(f.host.slot.file == f.image);
    CHECK(f.host.slot.opened == pedal::Slot::B);

    status = Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload);
    CHECK(status.active_slot == std::optional<std::string>{"B"});
    CHECK(status.previous_slot == std::optional<std::string>{"A"});
    CHECK(status.trial_pending);
    CHECK(status.attempts_left == std::optional<unsigned>{pedal::kTrialAttempts});
    CHECK(status.last_result == "switched");
    REQUIRE(status.slots.has_value());
    CHECK(status.slots->B.size == kImageSize);
    CHECK(status.slots->B.crc32 == commit.crc32);
    CHECK(status.slots->B.version == "1.2.3");
    CHECK(status.slots->A.version == "1.0.2");
    CHECK(status.slots->A.crc32 == "0xcafef00d");
    CHECK_FALSE(status.session.has_value());

    // After the switch only a reboot is left.
    const auto again = f.Error(MessageType::UpdateBegin, BeginBody(f.image));
    CHECK(again.error == "conflict");
    CHECK(again.reason == std::optional<std::string>{"reboot_pending"});
    CHECK_FALSE(again.next_offset.has_value());
}

TEST_CASE("update.begin validates its request") {
    UpdateFixture f;
    SUBCASE("not JSON") {
        CHECK(f.Error(MessageType::UpdateBegin, "size=3").error == "malformed");
    }
    SUBCASE("sha256 not 64 hex digits") {
        std::string body = BeginBody(f.image);
        body.replace(body.find("sha256\":\"") + std::string_view{"sha256\":\""}.size(), 1, "g");
        CHECK(f.Error(MessageType::UpdateBegin, body).error == "invalid");
        CHECK(f.Error(MessageType::UpdateBegin, R"({"size":4,"sha256":"00","version":"1.0.0"})")
                  .error == "invalid");
    }
    SUBCASE("upper-case hex is accepted") {
        std::string digest = HexDigest(pedal::ComputeSha256(f.image));
        std::ranges::transform(digest, digest.begin(), [](char c) {
            return c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c;
        });
        const std::string body = R"({"size":)" + std::to_string(f.image.size()) + R"(,"sha256":")" +
                                 digest + R"(","version":"1.2.3"})";
        CHECK(IsSuccess(Send(f.host, MessageType::UpdateBegin, body), MessageType::UpdateBegin));
    }
    SUBCASE("version") {
        for (const std::string_view version :
             {"", "1.2", "1.2.3.4", "256.0.0", "1.-2.3", "x.y.z"}) {
            CAPTURE(version);
            const auto error = f.Error(MessageType::UpdateBegin, BeginBody(f.image, version));
            CHECK(error.error == "invalid");
            CHECK_FALSE(error.reason.has_value());
        }
    }
    SUBCASE("size") {
        const auto error =
            f.Error(MessageType::UpdateBegin,
                    R"({"size":0,"sha256":")" + std::string(64, '0') + R"(","version":"1.0.0"})");
        CHECK(error.error == "invalid");
        CHECK(error.reason == std::optional<std::string>{"invalid_size"});
    }
    SUBCASE("a second begin while a session runs names the offset to resume at") {
        REQUIRE(IsSuccess(Send(f.host, MessageType::UpdateBegin, BeginBody(f.image)),
                          MessageType::UpdateBegin));
        REQUIRE(IsSuccess(
            Send(f.host, MessageType::UpdateChunk, ChunkBody(0, std::span{f.image}.first(kHalf))),
            MessageType::UpdateChunk));
        const auto error = f.Error(MessageType::UpdateBegin, BeginBody(f.image));
        CHECK(error.error == "conflict");
        CHECK(error.reason == std::optional<std::string>{"already_active"});
        CHECK(error.next_offset == std::optional<std::uint32_t>{kHalf});
    }
    SUBCASE("not while this firmware is on trial") {
        f.host.bootState.current->state.trial = true;
        const auto error = f.Error(MessageType::UpdateBegin, BeginBody(f.image));
        CHECK(error.error == "conflict");
        CHECK(error.reason == std::optional<std::string>{"trial_pending"});
    }
}

TEST_CASE("update chunks, commit and abort report errors the host can act on") {
    UpdateFixture f;
    SUBCASE("without a session") {
        for (const MessageType type : {MessageType::UpdateCommit, MessageType::UpdateAbort}) {
            const auto error = f.Error(type);
            CHECK(error.error == "conflict");
            CHECK(error.reason == std::optional<std::string>{"no_session"});
            CHECK_FALSE(error.next_offset.has_value());
        }
        CHECK(f.Error(MessageType::UpdateChunk, ChunkBody(0, f.image)).error == "conflict");
    }
    REQUIRE(IsSuccess(Send(f.host, MessageType::UpdateBegin, BeginBody(f.image)),
                      MessageType::UpdateBegin));
    SUBCASE("a chunk without its offset") {
        CHECK(f.Error(MessageType::UpdateChunk, "abc").error == "malformed");
    }
    SUBCASE("a chunk at the wrong offset") {
        const auto error = f.Error(MessageType::UpdateChunk, ChunkBody(kBadOffset, f.image));
        CHECK(error.error == "invalid");
        CHECK(error.reason == std::optional<std::string>{"unexpected_offset"});
        CHECK(error.next_offset == std::optional<std::uint32_t>{0});
    }
    SUBCASE("a commit before every byte arrived") {
        const auto error = f.Error(MessageType::UpdateCommit);
        CHECK(error.error == "invalid");
        CHECK(error.reason == std::optional<std::string>{"incomplete"});
        CHECK(error.next_offset == std::optional<std::uint32_t>{0});
    }
    SUBCASE("a read-back that does not match ends the session") {
        f.image.front() ^= 1U;  // differs from the SHA-256 sent with begin
        REQUIRE(IsSuccess(Send(f.host, MessageType::UpdateChunk, ChunkBody(0, f.image)),
                          MessageType::UpdateChunk));
        const auto error = f.Error(MessageType::UpdateCommit);
        CHECK(error.error == "failed");
        CHECK(error.reason == std::optional<std::string>{"verify_failed"});
        CHECK_FALSE(error.next_offset.has_value());
        const auto status =
            Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload);
        CHECK(status.last_result == "verify_failed");
        CHECK(status.active_slot == std::optional<std::string>{"A"});
        CHECK_FALSE(status.trial_pending);
    }
    SUBCASE("abort") {
        REQUIRE(IsSuccess(Send(f.host, MessageType::UpdateAbort), MessageType::UpdateAbort));
        CHECK(Send(f.host, MessageType::UpdateAbort).header.flags ==
              (pedal::kFlagResponse | pedal::kFlagError));
        const auto status =
            Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload);
        CHECK(status.last_result == "aborted");
        CHECK(f.host.policy.Mode() == pedal::WriteMode::Normal);
    }
}

TEST_CASE("update.status reports the boot state and the last result") {
    UpdateFixture f;
    SUBCASE("without a boot state") {
        f.host.bootState.current.reset();
        const LinkReply reply = Send(f.host, MessageType::UpdateStatus);
        REQUIRE(IsSuccess(reply, MessageType::UpdateStatus));
        CHECK(reply.payload == R"({"trial_pending":false,"last_result":"none"})");
    }
    SUBCASE("a trial pending") {
        pedal::BootState& state = f.host.bootState.current->state;
        state.trial = true;
        state.attemptsLeft = kAttemptsLeft;
        const auto status =
            Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload);
        CHECK(status.trial_pending);
        CHECK(status.attempts_left == std::optional<unsigned>{kAttemptsLeft});
        CHECK(status.last_result == "trial");
    }
    SUBCASE("after a rollback") {
        f.host.bootState.current->state.lastTrial = pedal::TrialResult::RolledBack;
        const auto status =
            Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload);
        CHECK(status.last_result == "rolled_back");
        CHECK(status.active_slot == std::optional<std::string>{"A"});
        CHECK_FALSE(status.attempts_left.has_value());
    }
    SUBCASE("after a confirmed trial") {
        f.host.bootState.current->state.lastTrial = pedal::TrialResult::Confirmed;
        CHECK(Parse<link_test::UpdateStatusReply>(Send(f.host, MessageType::UpdateStatus).payload)
                  .last_result == "confirmed");
    }
}

TEST_CASE("update results and errors are named for the host") {
    using pedal::UpdateOutcome;
    using pedal::UpdateResult;
    const std::array sessions{
        std::pair{UpdateOutcome::Switched, std::string_view{"switched"}},
        std::pair{UpdateOutcome::AbortedByHost, std::string_view{"aborted"}},
        std::pair{UpdateOutcome::LinkLost, std::string_view{"link_lost"}},
        std::pair{UpdateOutcome::TimedOut, std::string_view{"timed_out"}},
        std::pair{UpdateOutcome::VerifyFailed, std::string_view{"verify_failed"}},
        std::pair{UpdateOutcome::StorageFailed, std::string_view{"storage_failed"}}};
    for (const auto& [outcome, name] : sessions) {
        CAPTURE(name);
        // This run's session wins over the boot state.
        const pedal::UpdateStatusReport report{
            .bootState = ConfirmedOnA(), .lastSession = outcome, .session = std::nullopt};
        CHECK(pedal::UpdateResultName(pedal::LastUpdateResult(report)) == name);
    }
    CHECK(pedal::UpdateResultName(UpdateResult::None) == "none");

    const std::array errors{
        std::pair{pedal::UpdateError::Storage, std::string_view{"failed"}},
        std::pair{pedal::UpdateError::Unavailable, std::string_view{"failed"}},
        std::pair{pedal::UpdateError::PastEnd, std::string_view{"invalid"}},
        std::pair{pedal::UpdateError::RebootPending, std::string_view{"conflict"}}};
    for (const auto& [error, code] : errors) {
        CAPTURE(pedal::UpdateErrorName(error));
        const LinkError link = pedal::UpdateLinkError({.error = error, .nextOffset = kBadOffset});
        CHECK(pedal::LinkErrorName(link.code) == code);
        const auto json = Parse<link_test::ErrorReply>(pedal::ErrorJson(link));
        CHECK(json.reason == std::optional<std::string>{pedal::UpdateErrorName(error)});
        CHECK(json.next_offset.has_value() == pedal::SessionContinues(error));
    }
}
