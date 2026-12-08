/*
 *  test_control_inputs.cpp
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
#include <pedal/control_inputs.h>
#include <pedal/control_settings.h>
#include <pedal/mcp3008.h>

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace {

using namespace std::chrono_literals;
using pedal::ControlInputs;
using pedal::ControlValues;
using pedal::Gpio;
using pedal::StoredControlValues;

constexpr Gpio kToggle{.number = 4};
constexpr Gpio kLevel{.number = 6};
constexpr Gpio kEncoderA{.number = 12};
constexpr Gpio kEncoderB{.number = 13};
constexpr std::uint8_t kPotChannel = 3;

constexpr pedal::ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 1.0F};
constexpr float kEncoderDefault = 50.0F;
constexpr float kPotDefault = 10.0F;
constexpr float kStoredDepth = 99.0F;
constexpr float kStoredTone = 30.0F;

constexpr int kBounceSamples = 5;
constexpr auto kSettle = pedal::kSwitchDebounceTime * 3 / 2;  // longer than the debounce
constexpr auto kHalfDebounce = pedal::kSwitchDebounceTime / 2;
constexpr std::size_t kPotPasses = 20;

constexpr std::size_t kToggleIndex = 0;
constexpr std::size_t kLevelIndex = 1;
constexpr std::size_t kEncoderIndex = 2;
constexpr std::size_t kPotIndex = 3;

constexpr pedal::ControlList kControls{
    pedal::SwitchControl("boost", "Boost", kToggle),
    pedal::SwitchControl("mode", "Mode", kLevel, pedal::SwitchMode::Level),
    pedal::EncoderControl("depth", "Depth", kEncoderA, kEncoderB, kPercent, kEncoderDefault),
    pedal::PotentiometerControl("tone", "Tone", kPotChannel, kPercent, kPotDefault)};

class FakePins final : public pedal::IControlPins {
public:
    bool Closed(Gpio pin) noexcept override { return closed.at(pin.number); }
    std::array<bool, pedal::kLastGpio + 1> closed{};
};

class FakeAdc final : public pedal::IAdc {
public:
    std::optional<std::uint16_t> Read(std::uint8_t channel) noexcept override {
        lastChannel = channel;
        return answer ? std::optional<std::uint16_t>{raw} : std::nullopt;
    }
    std::uint16_t raw = 0;
    bool answer = true;
    std::uint8_t lastChannel = 0;
};

StoredControlValues Stored(float toggle, float level, float encoder, float pot) {
    StoredControlValues stored{};
    stored.at(kToggleIndex) = toggle;
    stored.at(kLevelIndex) = level;
    stored.at(kEncoderIndex) = encoder;
    stored.at(kPotIndex) = pot;
    return stored;
}

struct Fixture {
    ControlValues values;
    ControlInputs inputs{kControls, values};
    FakePins pins;
    FakeAdc adc;
    std::chrono::milliseconds now{0};

    // One pin sample per millisecond for duration.
    void Run(std::chrono::milliseconds duration) {
        for (std::chrono::milliseconds end = now + duration; now < end; now += 1ms) {
            inputs.SamplePins(pins, now);
        }
    }

    // Steps the encoder through one detent in the +1 direction.
    void TurnUp() {
        constexpr std::array<std::array<bool, 2>, 4> kSequence{
            {{true, false}, {true, true}, {false, true}, {false, false}}};
        for (const auto& [a, b] : kSequence) {
            pins.closed.at(kEncoderA.number) = a;
            pins.closed.at(kEncoderB.number) = b;
            Run(1ms);
        }
    }
};

constexpr std::uint32_t Bit(std::size_t index) {
    return 1U << index;
}

}  // namespace

TEST_CASE("start restores stored values; a level switch follows its contact") {
    Fixture f;
    f.pins.closed.at(kLevel.number) = true;
    f.inputs.Start(Stored(1.0F, 0.0F, kStoredDepth, kStoredTone), f.pins, f.now);
    CHECK(f.values.Value(kToggleIndex) == 1.0F);
    CHECK(f.values.Value(kLevelIndex) == 1.0F);  // the contact, not the stored 0
    CHECK(f.values.Value(kEncoderIndex) == kStoredDepth);
    CHECK(f.values.Value(kPotIndex) == kStoredTone);
    CHECK(f.inputs.TakeChanges() == 0);
    CHECK(f.inputs.HasPinControls());
    CHECK(f.inputs.HasPotentiometers());
}

TEST_CASE("a bouncing press flips a toggle switch once") {
    Fixture f;
    f.inputs.Start(Stored(0.0F, 0.0F, kEncoderDefault, kPotDefault), f.pins, f.now);
    // Bounce for 5 ms, then closed.
    for (int i = 0; i < kBounceSamples; ++i) {
        f.pins.closed.at(kToggle.number) = (i % 2) == 0;
        f.Run(1ms);
    }
    f.pins.closed.at(kToggle.number) = true;
    f.Run(kSettle);
    CHECK(f.values.Value(kToggleIndex) == 1.0F);
    CHECK(f.inputs.TakeChanges() == Bit(kToggleIndex));

    f.pins.closed.at(kToggle.number) = false;  // the release changes nothing
    f.Run(kSettle);
    CHECK(f.values.Value(kToggleIndex) == 1.0F);
    CHECK(f.inputs.TakeChanges() == 0);

    f.pins.closed.at(kToggle.number) = true;  // the next press flips back
    f.Run(kSettle);
    CHECK(f.values.Value(kToggleIndex) == 0.0F);
}

TEST_CASE("a level switch is 1 while closed") {
    Fixture f;
    f.inputs.Start(Stored(0.0F, 1.0F, kEncoderDefault, kPotDefault), f.pins, f.now);
    CHECK(f.values.Value(kLevelIndex) == 0.0F);
    f.pins.closed.at(kLevel.number) = true;
    f.Run(kHalfDebounce);
    CHECK(f.values.Value(kLevelIndex) == 0.0F);  // not stable long enough yet
    f.Run(kSettle);
    CHECK(f.values.Value(kLevelIndex) == 1.0F);
    f.pins.closed.at(kLevel.number) = false;
    f.Run(kSettle);
    CHECK(f.values.Value(kLevelIndex) == 0.0F);
    CHECK(f.inputs.TakeChanges() == Bit(kLevelIndex));
}

TEST_CASE("an encoder steps within its range") {
    Fixture f;
    f.inputs.Start(Stored(0.0F, 0.0F, kStoredDepth, kPotDefault), f.pins, f.now);
    f.TurnUp();
    CHECK(f.values.Value(kEncoderIndex) == kStoredDepth + 1.0F);
    CHECK(f.inputs.TakeChanges() == Bit(kEncoderIndex));
    f.TurnUp();  // at the maximum: clamped, no change
    f.TurnUp();
    CHECK(f.values.Value(kEncoderIndex) == kPercent.maximum);
    CHECK(f.inputs.TakeChanges() == 0);
}

TEST_CASE("a potentiometer holds the stored value until the knob moves") {
    Fixture f;
    f.inputs.Start(Stored(0.0F, 0.0F, kEncoderDefault, kStoredTone), f.pins, f.now);
    constexpr std::uint16_t kKnobAt70 = 716;
    constexpr std::array<std::int16_t, 4> kJitter{-2, 2, -1, 1};
    for (std::size_t pass = 0; pass < kPotPasses; ++pass) {
        f.adc.raw = static_cast<std::uint16_t>(kKnobAt70 + kJitter.at(pass % kJitter.size()));
        REQUIRE(f.inputs.SampleAdc(f.adc));
    }
    CHECK(f.adc.lastChannel == kPotChannel);
    CHECK(f.values.Value(kPotIndex) == kStoredTone);  // spec: stays 30 while the knob sits at 70
    CHECK(f.inputs.TakeChanges() == 0);

    constexpr std::uint16_t kKnobTurned = 820;
    for (std::size_t pass = 0; pass < kPotPasses; ++pass) {
        f.adc.raw = kKnobTurned;
        REQUIRE(f.inputs.SampleAdc(f.adc));
    }
    CHECK(f.values.Value(kPotIndex) > kStoredTone);
    CHECK(f.inputs.TakeChanges() == Bit(kPotIndex));

    // A converter that does not answer: the value stays.
    const float before = f.values.Value(kPotIndex);
    f.adc.answer = false;
    CHECK_FALSE(f.inputs.SampleAdc(f.adc));
    CHECK(f.values.Value(kPotIndex) == before);
}

TEST_CASE("restore sets values from the host without change bits") {
    constexpr float kRestoredDepth = 75.4F;
    constexpr float kRestoredTone = 60.0F;
    constexpr float kSnappedDepth = 75.0F;
    Fixture f;
    f.pins.closed.at(kLevel.number) = true;
    f.inputs.Start(Stored(1.0F, 1.0F, kStoredDepth, kStoredTone), f.pins, f.now);
    f.inputs.Restore(Stored(0.0F, 0.0F, kRestoredDepth, kRestoredTone));
    CHECK(f.values.Value(kToggleIndex) == 0.0F);
    CHECK(f.values.Value(kLevelIndex) == 1.0F);             // the contact decides
    CHECK(f.values.Value(kEncoderIndex) == kSnappedDepth);  // snapped to the step
    CHECK(f.values.Value(kPotIndex) == kRestoredTone);      // held until the knob moves
    CHECK(f.inputs.TakeChanges() == 0);
    f.inputs.Restore(Stored(1.0F, 0.0F, kRestoredDepth, kRestoredTone));
    CHECK(f.values.Value(kToggleIndex) == 1.0F);
}

TEST_CASE("MCP3008 transfers") {
    constexpr pedal::Mcp3008Transfer kChannel3{0x01, 0xB0, 0x00};
    constexpr std::uint8_t kChannel7 = 7;
    constexpr std::uint8_t kChannel7Command = 0xF0;
    constexpr pedal::Mcp3008Transfer kNoiseAroundReading{0xFF, 0xFA, 0x34};
    constexpr std::uint16_t kReading = 0x234;
    constexpr pedal::Mcp3008Transfer kFullScale{0x00, 0x03, 0xFF};
    constexpr pedal::Mcp3008Transfer kPulledUp{0xFF, 0xFF, 0xFF};  // no converter on MISO
    static_assert(pedal::Mcp3008Request(3) == kChannel3);
    static_assert(std::get<1>(pedal::Mcp3008Request(kChannel7)) == kChannel7Command);
    static_assert(pedal::Mcp3008Decode(kNoiseAroundReading) == kReading);  // upper bits ignored
    static_assert(pedal::Mcp3008Decode(kFullScale) == pedal::kPotMaxRaw);
    static_assert(!pedal::Mcp3008Decode(kPulledUp).has_value());
    CHECK(pedal::Mcp3008Decode({0x00, 0x00, 0x00}) == 0);
}

TEST_CASE("stored control values are clamped, completed and indexed") {
    constexpr float kAboveRange = 250.0F;
    constexpr float kUndeclared = 3.0F;
    pedal::ControlValueMap stored{{"depth", kAboveRange}, {"other", kUndeclared}};
    const pedal::StoredControls prepared = pedal::PrepareStoredControls(kControls, stored);
    CHECK(prepared.added == 3);  // boost, mode, tone
    REQUIRE(prepared.clamped.size() == 1);
    CHECK(prepared.clamped.front().id == "depth");
    CHECK(prepared.Changed());
    CHECK(prepared.values.at(kEncoderIndex) == kPercent.maximum);
    CHECK(prepared.values.at(kPotIndex) == kPotDefault);
    CHECK(stored.at("tone") == kPotDefault);
    CHECK(stored.at("other") == kUndeclared);  // not declared: left alone

    pedal::ControlValueMap complete = stored;
    CHECK_FALSE(pedal::PrepareStoredControls(kControls, complete).Changed());
}

TEST_CASE("control changes reach the live settings") {
    ControlValues values;
    values.Reset(kControls);
    values.Set(kEncoderIndex, kStoredDepth);
    pedal::SettingsPayload payload;

    pedal::RecordControlChanges(payload, kControls, values, Bit(kEncoderIndex));
    CHECK(payload.framework.controls.size() == 1);
    CHECK(payload.framework.controls.at("depth") == kStoredDepth);
    CHECK_FALSE(payload.framework.modified);  // no preset selected

    payload.framework.activePreset = 2;
    pedal::RecordControlChanges(payload, kControls, values, 0);
    CHECK_FALSE(payload.framework.modified);  // nothing changed
    pedal::RecordControlChanges(payload, kControls, values, Bit(kPotIndex));
    CHECK(payload.framework.controls.at("tone") == kPotDefault);
    CHECK(payload.framework.modified);
}
