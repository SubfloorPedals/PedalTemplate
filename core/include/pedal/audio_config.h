/*
 *  audio_config.h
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

// Build-time audio settings (design D6, task 14.7). Change them here: the
// codec controller, the I2S stream, the audio loop and the host tests all
// derive from these constants, and the checks below reject values the
// framework cannot run. Freestanding: no allocation, no Circle.

#pragma once

#include <cstddef>
#include <cstdint>

namespace pedal {

// Which side drives the I2S bit and frame clocks (docs/dev/codec-zero.md,
// "Clocking"). Provisional until the change `hardware-tests` records the
// working mode: codec master is how Raspberry Pi's Linux driver runs the
// Codec Zero.
enum class CodecClockMode : std::uint8_t {
    CodecMaster,  // DA7212 PLL from MCLK, codec drives BCLK/WCLK, Pi's PCM block is slave
    PiMaster,     // Pi drives BCLK/WCLK, DA7212 PLL follows in sample-rate matching mode
};

inline constexpr std::uint32_t kRate44k1Hz = 44'100;
inline constexpr std::uint32_t kRate48kHz = 48'000;
inline constexpr std::uint32_t kRate96kHz = 96'000;

inline constexpr std::uint32_t kSampleRateHz = kRate48kHz;
inline constexpr std::size_t kBlockFrames = 64;  // about 1.3 ms at 48 kHz
inline constexpr std::size_t kAudioChannels = 2;
inline constexpr std::size_t kQueueBlocks = 2;  // depth of the I2S read and write queues
inline constexpr CodecClockMode kCodecClockMode = CodecClockMode::CodecMaster;

// Interleaved codec samples in one block.
inline constexpr std::size_t kBlockSamples = kBlockFrames * kAudioChannels;

// Rates the DA7212 controller can configure (da7212::SampleRateCode).
[[nodiscard]] constexpr bool IsSupportedSampleRate(std::uint32_t hz) {
    return hz == kRate44k1Hz || hz == kRate48kHz || hz == kRate96kHz;
}

// Circle's I2S device needs DMA chunks of at least 32 words (16 stereo
// frames); above 1024 frames a block exceeds 20 ms at 48 kHz.
inline constexpr std::size_t kMinBlockFrames = 16;
inline constexpr std::size_t kMaxBlockFrames = 1024;

static_assert(IsSupportedSampleRate(kSampleRateHz), "kSampleRateHz: 44100, 48000 or 96000");
static_assert(kBlockFrames >= kMinBlockFrames && kBlockFrames <= kMaxBlockFrames,
              "kBlockFrames: 16 to 1024");
static_assert(kAudioChannels == 2, "the Codec Zero stream and AudioBlock are stereo");
static_assert(kQueueBlocks >= 2, "one block in flight, one being filled");

}  // namespace pedal
