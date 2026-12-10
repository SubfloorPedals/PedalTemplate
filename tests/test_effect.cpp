/*
 *  test_effect.cpp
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
#include <pedal/effect.h>
#include <pedal/effect_registration.h>
#include <pedal/effect_settings.h>

#include <doctest/doctest.h>

#include <pedal/canvas.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Glaze reflects only types with linkage: not in the unnamed namespace.
namespace effect_test {

constexpr float kDefaultGain = 1.0F;
constexpr float kHalf = 0.5F;
constexpr unsigned kSchema = 2;

struct TestSettings {
    static constexpr unsigned schema = kSchema;

    float gain = kDefaultGain;
    int mode = 0;
    std::array<float, 2> pan{kHalf, kHalf};

    friend bool operator==(const TestSettings&, const TestSettings&) = default;
};

}  // namespace effect_test

namespace {

using pedal::AudioBlock;
using pedal::ControlValues;
using pedal::EffectContext;
using pedal::Gpio;
using pedal::SettingsCodec;
using pedal::SettingsCodecError;

using effect_test::kDefaultGain;
using effect_test::kHalf;
using effect_test::kSchema;
using effect_test::TestSettings;

constexpr float kQuarter = 0.25F;
constexpr float kOther = 0.75F;
constexpr int kOtherMode = 9;
constexpr std::uint32_t kPresetId = 7;
constexpr std::uint64_t kTestDeviceId = 0x0000123400000002;

constexpr pedal::ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 1.0F};
constexpr float kDepthDefault = 40.0F;
constexpr float kDepthTurned = 70.0F;

class TestEffect : public pedal::Effect<TestSettings> {
public:
    static constexpr pedal::Hardware kHardware{
        .relay = Gpio{.number = 17},
        .footswitch = Gpio{.number = 5},
        .statusLed = {},
        .controls = {pedal::EncoderControl("depth", "Depth", Gpio{.number = 6}, Gpio{.number = 12},
                                           kPercent, kDepthDefault)},
        .adc = {},
        .display = {},
    };
    static constexpr pedal::DeviceId kDeviceId{.vendor = 0x00001234, .deviceType = 0x00000002};
    static constexpr std::size_t kDepth = pedal::ControlIndex(kHardware, "depth");

    bool Init(const TestSettings& settings, const EffectContext& context) override {
        ++initCalls;
        initSettings = settings;
        initFrames = context.blockFrames;
        return initResult;
    }

    void OnSettings(const TestSettings& settings) noexcept override {
        ++onSettingsCalls;
        onSettingsGain = settings.gain;
    }

    void Process(AudioBlock& block, const ControlValues& controls) noexcept override {
        ++processCalls;
        processGain = LiveSettings().gain;
        depth = controls.Value(kDepth);
        frames = block.frames;
    }

    int initCalls = 0;
    TestSettings initSettings;
    std::size_t initFrames = 0;
    bool initResult = true;
    int onSettingsCalls = 0;
    float onSettingsGain = 0.0F;
    int processCalls = 0;
    float processGain = 0.0F;
    float depth = 0.0F;
    std::size_t frames = 0;
};

// Schema 1 called the gain "volume".
class MigratingEffect final : public TestEffect {
public:
    bool Migrate(unsigned fromSchema, std::string& effectJson) override {
        if (fromSchema != 1) {
            return fromSchema == kSchema;
        }
        const std::string_view oldKey = "\"volume\"";
        if (const std::size_t at = effectJson.find(oldKey); at != std::string::npos) {
            effectJson.replace(at, oldKey.size(), "\"gain\"");
        }
        return true;
    }
};

// Declares a display and draws the depth control's value.
class DisplayEffect final : public TestEffect {
public:
    static constexpr pedal::Hardware kHardware{
        .relay = TestEffect::kHardware.relay,
        .footswitch = TestEffect::kHardware.footswitch,
        .statusLed = {},
        .controls = TestEffect::kHardware.controls,
        .adc = {},
        .display = pedal::DisplayConfig{},
    };

    void Render(pedal::Canvas& canvas, const ControlValues& controls) override {
        ++renderCalls;
        renderedDepth = controls.Value(kDepth);
        canvas.Clear(pedal::kWhite);
    }

    int renderCalls = 0;
    float renderedDepth = 0.0F;
};

struct Audio {
    std::array<float, pedal::kBlockFrames> left{};
    std::array<float, pedal::kBlockFrames> right{};
    std::array<float, pedal::kBlockFrames> outLeft{};
    std::array<float, pedal::kBlockFrames> outRight{};
    AudioBlock block{.in = {std::span<const float>{left}, std::span<const float>{right}},
                     .out = {std::span<float>{outLeft}, std::span<float>{outRight}},
                     .frames = pedal::kBlockFrames};
};

}  // namespace

TEST_CASE("settings round-trip through the codec, with the schema") {
    const TestSettings original{.gain = kQuarter, .mode = 3, .pan = {0.0F, 1.0F}};
    const auto json = SettingsCodec<TestSettings>::Write(original);
    REQUIRE(json.has_value());
    CHECK(json->find("\"schema\":2") != std::string::npos);

    TestSettings read;
    REQUIRE(SettingsCodec<TestSettings>::Read(*json, read).has_value());
    CHECK(read == original);
}

TEST_CASE("reading is tolerant: missing keys keep defaults, unknown keys are ignored") {
    TestSettings read{.gain = kOther, .mode = kOtherMode, .pan = {0.0F, 0.0F}};
    REQUIRE(SettingsCodec<TestSettings>::Read(R"({"mode":4,"future":[1,2]})", read).has_value());
    CHECK(read == TestSettings{.gain = kDefaultGain, .mode = 4, .pan = {kHalf, kHalf}});

    CHECK(SettingsCodec<TestSettings>::Read("[1]", read).error() == SettingsCodecError::Malformed);
    CHECK(SettingsCodec<TestSettings>::Read(R"({"gain":"loud"})", read).error() ==
          SettingsCodecError::Malformed);
    CHECK(std::string_view{pedal::SettingsCodecErrorName(SettingsCodecError::Malformed)} ==
          "malformed");
    CHECK(std::string_view{pedal::SettingsCodecErrorName(SettingsCodecError::Serialization)} ==
          "not serializable");
}

TEST_CASE("settings handed over before Init reach Init, not OnSettings") {
    TestEffect effect;
    ControlValues controls;
    controls.Reset(TestEffect::kHardware.controls);
    REQUIRE(effect.ApplySettings(R"({"gain":0.5})").has_value());
    REQUIRE(effect.Start(EffectContext{.controls = &controls}));
    CHECK(effect.initCalls == 1);
    CHECK(effect.initSettings.gain == kHalf);
    CHECK(effect.initFrames == pedal::kBlockFrames);

    Audio audio;
    effect.ProcessAudio(audio.block);
    CHECK(effect.processCalls == 1);
    CHECK(effect.onSettingsCalls == 0);
    CHECK(effect.processGain == kHalf);
    CHECK(effect.depth == kDepthDefault);
    CHECK(effect.frames == pedal::kBlockFrames);
}

TEST_CASE("live settings arrive at the next block boundary") {
    TestEffect effect;
    ControlValues controls;
    REQUIRE(effect.Start(EffectContext{.controls = &controls}));
    CHECK(effect.initSettings == TestSettings{});  // nothing applied: defaults

    Audio audio;
    effect.ProcessAudio(audio.block);
    CHECK(effect.processGain == kDefaultGain);

    REQUIRE(effect.ApplySettings(R"({"gain":0.25})").has_value());
    controls.Set(TestEffect::kDepth, kDepthTurned);
    effect.ProcessAudio(audio.block);
    CHECK(effect.onSettingsCalls == 1);
    CHECK(effect.onSettingsGain == kQuarter);
    CHECK(effect.processGain == kQuarter);
    CHECK(effect.depth == kDepthTurned);

    effect.ProcessAudio(audio.block);
    CHECK(effect.onSettingsCalls == 1);  // no new settings: no call

    // A section that does not read changes nothing.
    CHECK(effect.ApplySettings("not json").error() == SettingsCodecError::Malformed);
    effect.ProcessAudio(audio.block);
    CHECK(effect.onSettingsCalls == 1);
    CHECK(effect.processGain == kQuarter);
    const auto serialized = effect.SerializeSettings();
    REQUIRE(serialized.has_value());
    CHECK(*serialized == R"({"gain":0.25,"mode":0,"pan":[0.5,0.5],"schema":2})");
}

TEST_CASE("an effect that is not started does not process") {
    TestEffect effect;
    Audio audio;
    effect.ProcessAudio(audio.block);
    CHECK(effect.processCalls == 0);

    CHECK_FALSE(effect.Start(EffectContext{}));  // no control values
    effect.initResult = false;
    ControlValues controls;
    CHECK_FALSE(effect.Start(EffectContext{.controls = &controls}));
    CHECK(effect.SettingsSchema() == kSchema);
}

TEST_CASE("the default Migrate accepts only the current schema") {
    TestEffect effect;
    std::string json = R"({"schema":1})";
    CHECK_FALSE(effect.Migrate(1, json));
    CHECK(effect.Migrate(kSchema, json));
}

TEST_CASE("stored settings: older sections are migrated before the hand-over") {
    MigratingEffect effect;
    pedal::SettingsPayload payload;
    payload.effect.str = R"({"schema":1,"volume":0.25})";
    payload.presets.push_back(pedal::Preset{.id = kPresetId,
                                            .name = "Old",
                                            .controls = {},
                                            .effect = glz::raw_json{R"({"schema":1})"}});

    const pedal::EffectSettingsReport report = pedal::HandOverEffectSettings(effect, payload);
    CHECK(report.migrations.size() == 2);
    CHECK(report.PayloadChanged());
    CHECK(report.OlderSchemaLoaded());
    CHECK_FALSE(report.liveError.has_value());
    CHECK(report.storedSchema == kSchema);
    CHECK(payload.effect.str == R"({"gain":0.25,"schema":2})");

    ControlValues controls;
    REQUIRE(effect.Start(EffectContext{.controls = &controls}));
    CHECK(effect.initSettings.gain == kQuarter);
}

TEST_CASE("stored settings: newer or unreadable sections") {
    SUBCASE("a newer schema is reported and read as far as it fits") {
        TestEffect effect;
        pedal::SettingsPayload payload;
        payload.effect.str = R"({"schema":5,"gain":0.75,"future":true})";
        const auto report = pedal::HandOverEffectSettings(effect, payload);
        CHECK(report.migrations.empty());
        CHECK_FALSE(report.PayloadChanged());
        CHECK_FALSE(report.OlderSchemaLoaded());
        CHECK(report.NewerSchema(kSchema));
        ControlValues controls;
        REQUIRE(effect.Start(EffectContext{.controls = &controls}));
        CHECK(effect.initSettings.gain == kOther);
    }
    SUBCASE("an older section the effect cannot migrate loads what fits") {
        TestEffect effect;
        pedal::SettingsPayload payload;
        payload.effect.str = R"({"schema":1,"mode":2,"volume":0.25})";
        const auto report = pedal::HandOverEffectSettings(effect, payload);
        REQUIRE(report.migrations.size() == 1);
        CHECK_FALSE(report.migrations.front().migrated);
        CHECK_FALSE(report.PayloadChanged());
        CHECK(report.OlderSchemaLoaded());  // the older section is still on the card
        ControlValues controls;
        REQUIRE(effect.Start(EffectContext{.controls = &controls}));
        CHECK(effect.initSettings ==
              TestSettings{.gain = kDefaultGain, .mode = 2, .pan = {kHalf, kHalf}});
    }
    SUBCASE("a section that does not read gives the defaults") {
        TestEffect effect;
        static_cast<void>(effect.ApplySettings(R"({"gain":0.75})"));
        pedal::SettingsPayload payload;
        payload.effect.str = R"({"gain":"loud"})";
        const auto report = pedal::HandOverEffectSettings(effect, payload);
        CHECK(report.liveError == SettingsCodecError::Malformed);
        CHECK_FALSE(report.NewerSchema(kSchema));
        CHECK(payload.effect.str == R"({"gain":"loud"})");  // the stored text stays
        ControlValues controls;
        REQUIRE(effect.Start(EffectContext{.controls = &controls}));
        CHECK(effect.initSettings == TestSettings{});
    }
}

TEST_CASE("the registration carries the declarations and constructs the effect once") {
    constexpr pedal::EffectRegistration kRegistration =
        pedal::MakeEffectRegistration<MigratingEffect>();
    static_assert(kRegistration.hardware == &MigratingEffect::kHardware);
    static_assert(kRegistration.deviceId.Value() == kTestDeviceId);
    static_assert(kRegistration.name == pedal::kUnnamedEffect);
    static_assert(kRegistration.version == pedal::kUnversionedEffect);
    static_assert(kRegistration.createDisplay == nullptr);  // no display declared
    REQUIRE(kRegistration.create != nullptr);
    pedal::EffectBase& first = kRegistration.create();
    pedal::EffectBase& second = kRegistration.create();
    CHECK(&first == &second);
    CHECK(first.SettingsSchema() == kSchema);
}

TEST_CASE("control values start at the declared defaults") {
    ControlValues controls;
    controls.Set(3, kOther);
    controls.Reset(TestEffect::kHardware.controls);
    CHECK(controls.Value(TestEffect::kDepth) == kDepthDefault);
    CHECK(controls.Value(3) == 0.0F);
    controls.Set(pedal::kMaxControls, kOther);  // ignored
    CHECK(controls.Value(pedal::kMaxControls) == 0.0F);
}

// Stands in for the framework's display library (framework/display/), which
// the host tests do not build.
class IDisplayService {};

IDisplayService& pedal::CreateDisplayService() {
    static IDisplayService service;
    return service;
}

TEST_CASE("a declared display links the display service and renders after the start") {
    constexpr pedal::EffectRegistration kRegistration =
        pedal::MakeEffectRegistration<DisplayEffect>();
    static_assert(kRegistration.createDisplay == &pedal::CreateDisplayService);

    constexpr pedal::Size kSize{.width = 8, .height = 2};
    std::array<std::uint8_t, pedal::MonoCanvas::BufferSize(kSize)> pixels{};
    pedal::MonoCanvas canvas(pixels, kSize);

    DisplayEffect effect;
    effect.RenderFrame(canvas);  // not started: Render is not called
    CHECK(effect.renderCalls == 0);
    CHECK(canvas.Pixel({.x = 0, .y = 0}) == pedal::kBlack);

    ControlValues controls;
    controls.Set(DisplayEffect::kDepth, kDepthTurned);
    REQUIRE(effect.Start(EffectContext{.controls = &controls}));
    effect.RenderFrame(canvas);
    CHECK(effect.renderCalls == 1);
    CHECK(effect.renderedDepth == kDepthTurned);
    CHECK(canvas.Pixel({.x = 7, .y = 1}) == pedal::kWhite);

    // The default Render leaves the canvas alone.
    TestEffect plain;
    REQUIRE(plain.Start(EffectContext{.controls = &controls}));
    canvas.Clear(pedal::kBlack);
    plain.RenderFrame(canvas);
    CHECK(canvas.Pixel({.x = 0, .y = 0}) == pedal::kBlack);
}
