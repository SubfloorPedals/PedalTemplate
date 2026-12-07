/*
 *  output_ramp.h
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

// Output fade for click suppression (design D12, tasks 17.3 and 17.4). The
// audio loop runs the effect through RampedOutput, which scales the effect's
// output by a gain that moves linearly between silence and unity over
// kOutputRampTime. Core 0 sets the direction; core 1 ramps sample by sample.
//
// The ramp is digital and exact, so the bypass sequence can rely on its
// length; the DA7212's own ramped mute is switched only while the output is
// already silent.
//
// Real time (core 1): no allocation, no locks, no logging.

#pragma once

#include <pedal/audio_block.h>
#include <pedal/audio_config.h>

#include <atomic>
#include <chrono>
#include <cstddef>

namespace pedal {

// Length of the fade in and out (D12).
inline constexpr std::chrono::milliseconds kOutputRampTime{5};

inline constexpr std::size_t kMillisecondsPerSecond = 1000;

// The fade in frames: 240 at 48 kHz.
inline constexpr std::size_t kOutputRampFrames =
    kSampleRateHz * static_cast<std::size_t>(kOutputRampTime.count()) / kMillisecondsPerSecond;

static_assert(kOutputRampFrames > 0, "the output ramp needs at least one frame");

class RampedOutput final : public IAudioProcessor {
public:
    // Starts silent, ramping down.
    explicit RampedOutput(IAudioProcessor& effect) noexcept : m_effect(&effect) {}
    ~RampedOutput() = default;
    RampedOutput(const RampedOutput&) = delete;
    RampedOutput& operator=(const RampedOutput&) = delete;
    RampedOutput(RampedOutput&&) = delete;
    RampedOutput& operator=(RampedOutput&&) = delete;

    // Any core: fade in (true) or out (false), from wherever the gain is now.
    void SetUp(bool up) noexcept { m_up.store(up, std::memory_order_relaxed); }

    // Core 1: the effect, then the gain.
    void ProcessAudio(AudioBlock& block) noexcept override;

    // Core 1 and tests: the gain of the last sample, 0.0 to 1.0.
    [[nodiscard]] float Gain() const noexcept;

private:
    IAudioProcessor* m_effect;
    std::atomic<bool> m_up{false};
    std::size_t m_step = 0;  // 0 (silent) to kOutputRampFrames (unity), core 1 only

    static_assert(std::atomic<bool>::is_always_lock_free, "core 0 writes, core 1 reads");
};

}  // namespace pedal
