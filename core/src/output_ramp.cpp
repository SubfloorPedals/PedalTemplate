/*
 *  output_ramp.cpp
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

#include <pedal/output_ramp.h>

#include <algorithm>
#include <span>

namespace pedal {

namespace {

[[nodiscard]] constexpr std::size_t NextStep(std::size_t step, bool up) noexcept {
    if (up) {
        return std::min(step + 1, kOutputRampFrames);
    }
    return step > 0 ? step - 1 : 0;
}

[[nodiscard]] constexpr float StepGain(std::size_t step) noexcept {
    return static_cast<float>(step) / static_cast<float>(kOutputRampFrames);
}

}  // namespace

void RampedOutput::ProcessAudio(AudioBlock& block) noexcept {
    m_effect->ProcessAudio(block);

    const bool up = m_up.load(std::memory_order_relaxed);
    if (up && m_step == kOutputRampFrames) {
        return;  // engaged: the effect's output as it is
    }
    if (!up && m_step == 0) {
        for (const std::span<float>& channel : block.out) {
            std::ranges::fill(channel.first(block.frames), 0.0F);
        }
        return;
    }
    // Every channel follows the same gain curve from the same start.
    const std::size_t start = m_step;
    for (const std::span<float>& channel : block.out) {
        std::size_t step = start;
        for (float& sample : channel.first(block.frames)) {
            step = NextStep(step, up);
            sample *= StepGain(step);
        }
        m_step = step;
    }
}

float RampedOutput::Gain() const noexcept {
    return StepGain(m_step);
}

}  // namespace pedal
