/*
 *  audio_block.h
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

// The audio interface between the framework's audio loop and the effect
// (framework-startup spec, "Audio loop ownership"; design D8): stereo blocks
// of 32-bit float samples in -1.0 to 1.0, one call per block on core 1.
// Freestanding: no allocation, no Circle.

#pragma once

#include <pedal/audio_config.h>

#include <array>
#include <cstddef>
#include <span>

namespace pedal {

// One block: input and output per channel (0 = left, 1 = right), each
// `frames` samples long. The output starts as silence; the processor writes
// every frame of it.
struct AudioBlock {
    std::array<std::span<const float>, kAudioChannels> in;
    std::array<std::span<float>, kAudioChannels> out;
    std::size_t frames = 0;
};

// What the audio loop calls once per block, on core 1. Real time: no heap,
// no locks held by other code, no logging.
class IAudioProcessor {
public:
    IAudioProcessor() = default;
    IAudioProcessor(const IAudioProcessor&) = delete;
    IAudioProcessor& operator=(const IAudioProcessor&) = delete;
    IAudioProcessor(IAudioProcessor&&) = delete;
    IAudioProcessor& operator=(IAudioProcessor&&) = delete;

    virtual void ProcessAudio(AudioBlock& block) noexcept = 0;

protected:
    ~IAudioProcessor() = default;
};

}  // namespace pedal
