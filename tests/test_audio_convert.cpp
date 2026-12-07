/*
 *  test_audio_convert.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/audio_convert.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace {

using pedal::AudioBlock;
using pedal::AudioBlockBuffers;
using pedal::FloatToSample;
using pedal::kAudioChannels;
using pedal::kBlockFrames;
using pedal::kSampleMax;
using pedal::kSampleMin;
using pedal::SampleToFloat;

using CodecSamples = pedal::CodecBlock;

constexpr std::int32_t kSampleStep = 4099;  // prime: walks the 24-bit range unevenly
constexpr float kOverRange = 1.5F;
constexpr float kQuarter = 0.25F;
constexpr std::int32_t kQuarterSample = 1 << 21;
constexpr std::int32_t kLeftMarker = 1000;
constexpr std::int32_t kRightMarker = -2000;

class Passthrough final : public pedal::IAudioProcessor {
public:
    void ProcessAudio(AudioBlock& block) noexcept override {
        ++calls;
        frames = block.frames;
        for (std::size_t channel = 0; channel < kAudioChannels; ++channel) {
            std::ranges::copy(block.in.at(channel), block.out.at(channel).begin());
        }
    }
    int calls = 0;
    std::size_t frames = 0;
};

// Writes nothing: the output must be silence.
class Silent final : public pedal::IAudioProcessor {
public:
    void ProcessAudio(AudioBlock& /*block*/) noexcept override {}
};

// Writes a constant per channel, to check the interleaving order.
class Constant final : public pedal::IAudioProcessor {
public:
    void ProcessAudio(AudioBlock& block) noexcept override {
        std::ranges::fill(block.out.at(0), SampleToFloat(kLeftMarker));
        std::ranges::fill(block.out.at(1), SampleToFloat(kRightMarker));
    }
};

}  // namespace

TEST_CASE("every 24-bit sample survives the float round trip exactly") {
    for (std::int32_t sample = kSampleMin; sample <= kSampleMax - kSampleStep;
         sample += kSampleStep) {
        REQUIRE(FloatToSample(SampleToFloat(sample)) == sample);
    }
    CHECK(FloatToSample(SampleToFloat(kSampleMin)) == kSampleMin);
    CHECK(FloatToSample(SampleToFloat(kSampleMax)) == kSampleMax);
    CHECK(FloatToSample(SampleToFloat(0)) == 0);
}

TEST_CASE("float range maps to the 24-bit range") {
    CHECK(SampleToFloat(kSampleMin) == -1.0F);
    CHECK(SampleToFloat(kSampleMax) < 1.0F);
    CHECK(FloatToSample(kQuarter) == kQuarterSample);
    CHECK(FloatToSample(-kQuarter) == -kQuarterSample);
    CHECK(FloatToSample(1.0F) == kSampleMax);
    CHECK(FloatToSample(-1.0F) == kSampleMin);
}

TEST_CASE("out-of-range and NaN floats cannot wrap around") {
    CHECK(FloatToSample(kOverRange) == kSampleMax);
    CHECK(FloatToSample(-kOverRange) == kSampleMin);
    CHECK(FloatToSample(std::numeric_limits<float>::infinity()) == kSampleMax);
    CHECK(FloatToSample(-std::numeric_limits<float>::infinity()) == kSampleMin);
    CHECK(FloatToSample(std::numeric_limits<float>::quiet_NaN()) == 0);
    // Words outside 24 bits from the stream are clamped as well.
    CHECK(SampleToFloat(std::numeric_limits<std::int32_t>::max()) == SampleToFloat(kSampleMax));
}

TEST_CASE("a passthrough block is bit-transparent") {
    CodecSamples in{};
    std::int32_t value = kSampleMin;
    for (std::int32_t& sample : in) {
        sample = value;
        value = value > kSampleMax - kSampleStep ? kSampleMin : value + kSampleStep;
    }
    CodecSamples out{};
    AudioBlockBuffers buffers;
    Passthrough effect;
    buffers.Process(in, out, effect);
    CHECK(effect.calls == 1);
    CHECK(effect.frames == kBlockFrames);
    CHECK(out == in);
}

TEST_CASE("the processor starts from a silent output") {
    CodecSamples in{};
    in.fill(kSampleMax);
    CodecSamples out{};
    out.fill(kSampleMax);
    AudioBlockBuffers buffers;
    Passthrough first;
    buffers.Process(in, out, first);  // leaves full scale in the buffers
    Silent silent;
    buffers.Process(in, out, silent);
    CHECK(std::ranges::all_of(out, [](std::int32_t sample) { return sample == 0; }));
}

TEST_CASE("channel 0 is the left, even word of each frame") {
    const CodecSamples in{};
    CodecSamples out{};
    AudioBlockBuffers buffers;
    Constant effect;
    buffers.Process(in, out, effect);
    for (std::size_t frame = 0; frame < kBlockFrames; ++frame) {
        CHECK(out.at(frame * kAudioChannels) == kLeftMarker);
        CHECK(out.at((frame * kAudioChannels) + 1) == kRightMarker);
    }
}
