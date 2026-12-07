/*
 *  audio_convert.cpp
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

#include <pedal/audio_convert.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

namespace pedal {

namespace {

constexpr float kHalf = 0.5F;

}  // namespace

float SampleToFloat(std::int32_t sample) noexcept {
    return static_cast<float>(std::clamp(sample, kSampleMin, kSampleMax)) / kSampleScale;
}

std::int32_t FloatToSample(float value) noexcept {
    if (std::isnan(value)) {
        return 0;
    }
    // |scaled| <= 2^23, where floats are exact to 0.5: rounding half away
    // from zero by adding 0.5 is exact, and integers stay integers.
    const float scaled = std::clamp(value, -1.0F, 1.0F) * kSampleScale;
    const auto rounded =
        static_cast<std::int32_t>(scaled >= 0.0F ? scaled + kHalf : scaled - kHalf);
    return std::min(rounded, kSampleMax);
}

void AudioBlockBuffers::Process(const CodecBlock& in, CodecBlock& out,
                                IAudioProcessor& processor) noexcept {
    for (std::size_t frame = 0; frame < kBlockFrames; ++frame) {
        for (std::size_t channel = 0; channel < kAudioChannels; ++channel) {
            m_In.at(channel).at(frame) = SampleToFloat(in.at((frame * kAudioChannels) + channel));
        }
    }
    for (Channel& channel : m_Out) {
        channel.fill(0.0F);
    }

    AudioBlock block{.in = {std::span<const float>{m_In.at(0)}, std::span<const float>{m_In.at(1)}},
                     .out = {std::span<float>{m_Out.at(0)}, std::span<float>{m_Out.at(1)}},
                     .frames = kBlockFrames};
    processor.ProcessAudio(block);

    for (std::size_t frame = 0; frame < kBlockFrames; ++frame) {
        for (std::size_t channel = 0; channel < kAudioChannels; ++channel) {
            out.at((frame * kAudioChannels) + channel) = FloatToSample(m_Out.at(channel).at(frame));
        }
    }
}

}  // namespace pedal
