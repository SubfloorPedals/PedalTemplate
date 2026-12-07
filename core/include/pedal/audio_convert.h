/*
 *  audio_convert.h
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

// Conversion between the codec's samples and the effect's float blocks
// (design D6, task 14.5). The I2S stream carries interleaved stereo frames
// of signed 24-bit samples in 32-bit words (Circle's SoundFormatSigned24_32);
// the effect sees one float span per channel.
//
// Both directions scale by 2^23, so every 24-bit sample survives the round
// trip exactly: a passthrough effect is bit-transparent. Floats are clamped
// to -1.0 .. 1.0 first (+1.0 maps to the largest sample), and NaN becomes
// silence, so a misbehaving effect cannot wrap around to full scale.
//
// Real time (core 1): no allocation, no locks, no logging.

#pragma once

#include <pedal/audio_block.h>
#include <pedal/audio_config.h>

#include <array>
#include <cstdint>

namespace pedal {

inline constexpr std::int32_t kSampleMax = (1 << 23) - 1;
inline constexpr std::int32_t kSampleMin = -(1 << 23);
inline constexpr float kSampleScale = 8'388'608.0F;  // 2^23

[[nodiscard]] float SampleToFloat(std::int32_t sample) noexcept;
[[nodiscard]] std::int32_t FloatToSample(float value) noexcept;

// One block of interleaved codec samples: left, right, left, right, ...
using CodecBlock = std::array<std::int32_t, kBlockSamples>;

// The float buffers of one block, reserved once (in BSS for the framework).
class AudioBlockBuffers {
public:
    // De-interleaves and converts `in`, hands the block to the processor with
    // a silent output, and converts and interleaves the output into `out`.
    void Process(const CodecBlock& in, CodecBlock& out, IAudioProcessor& processor) noexcept;

private:
    using Channel = std::array<float, kBlockFrames>;
    std::array<Channel, kAudioChannels> m_In{};
    std::array<Channel, kAudioChannels> m_Out{};
};

}  // namespace pedal
