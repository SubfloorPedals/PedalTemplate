/*
 *  test_passthrough.cpp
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

// The template's passthrough effect (effects/passthrough), through the same
// path the audio loop uses: codec samples in, AudioBlockBuffers, the effect,
// codec samples out.
#include <passthrough/passthrough_effect.h>

#include <pedal/audio_convert.h>
#include <pedal/effect_registration.h>
#include <pedal/hardware_check.h>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>

namespace {

using pedal::CodecBlock;
using pedal::ControlValues;
using pedal::EffectContext;

constexpr std::int32_t kSampleStep = 65'537;  // walks the 24-bit range
constexpr std::int32_t kEighthScale = 1 << 20;
constexpr std::int32_t kSixteenthScale = 1 << 19;
constexpr std::uint8_t kDefaultRelayGpio = 17;  // docs/dev/codec-zero.md, task 2.7

CodecBlock Ramp() {
    CodecBlock samples{};
    std::int32_t value = pedal::kSampleMin;
    for (std::int32_t& sample : samples) {
        sample = value;
        value += kSampleStep;
    }
    samples.back() = pedal::kSampleMax;
    return samples;
}

}  // namespace

TEST_CASE("passthrough at the default level: output equals input") {
    PassthroughEffect effect;
    ControlValues controls;
    REQUIRE(effect.ApplySettings(pedal::kEmptyEffectSection).has_value());
    REQUIRE(effect.Start(EffectContext{.controls = &controls}));

    pedal::AudioBlockBuffers buffers;
    const CodecBlock in = Ramp();
    CodecBlock out{};
    buffers.Process(in, out, effect);
    CHECK(out == in);
}

TEST_CASE("passthrough level scales the output") {
    PassthroughEffect effect;
    ControlValues controls;
    REQUIRE(effect.Start(EffectContext{.controls = &controls}));
    REQUIRE(effect.ApplySettings(R"({"level":0.5})").has_value());

    pedal::AudioBlockBuffers buffers;
    CodecBlock in{};
    in.fill(kEighthScale);
    CodecBlock out{};
    buffers.Process(in, out, effect);  // the new level applies from this block on
    for (const std::int32_t sample : out) {
        CHECK(sample == kSixteenthScale);
    }

    const auto json = effect.SerializeSettings();
    REQUIRE(json.has_value());
    CHECK(*json == R"({"level":0.5,"schema":1})");
}

TEST_CASE("passthrough declarations") {
    static_assert(pedal::ValidateHardware(PassthroughEffect::kHardware).Ok());
    static_assert(PassthroughEffect::kDeviceId.Value() == 0x0000000000000001);
    static_assert(PassthroughEffect::kHardware.relay.number == kDefaultRelayGpio);
    constexpr pedal::EffectRegistration kRegistration =
        pedal::MakeEffectRegistration<PassthroughEffect>();
    static_assert(kRegistration.hardware == &PassthroughEffect::kHardware);
    static_assert(kRegistration.name == "passthrough");
    static_assert(kRegistration.version == "1.0.0");
    CHECK(kRegistration.create().SettingsSchema() == PassthroughSettings::schema);
}
