/*
 *  control_values.h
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

// Live control values (design D8, effect-api spec "Control value delivery"):
// core 0 decodes the controls and stores each value here; the effect reads
// them in Process on core 1, without locks. Index i belongs to the i-th
// control of kHardware.controls (pedal::ControlIndex).
//
// Each value is a lock-free atomic float of its own: a reader always sees a
// whole value, the latest or the one before, and values of different
// controls are independent.
//
// Freestanding, no allocation.

#pragma once

#include <pedal/hardware.h>

#include <array>
#include <atomic>
#include <cstddef>

namespace pedal {

static_assert(std::atomic<float>::is_always_lock_free,
              "control values must be lock-free for the audio core");

class ControlValues {
public:
    // Core 0: every declared control at its default, the rest at 0.
    void Reset(const ControlList& controls) noexcept {
        std::size_t index = 0;
        for (const Control& control : controls.Items()) {
            Set(index, control.defaultValue);
            ++index;
        }
        for (; index < kMaxControls; ++index) {
            Set(index, 0.0F);
        }
    }

    // Core 0. An index past kMaxControls is ignored.
    void Set(std::size_t index, float value) noexcept {
        if (index < kMaxControls) {
            m_Values.at(index).store(value, std::memory_order_relaxed);
        }
    }

    // Any core; 0 for an index past kMaxControls.
    [[nodiscard]] float Value(std::size_t index) const noexcept {
        return index < kMaxControls ? m_Values.at(index).load(std::memory_order_relaxed) : 0.0F;
    }

private:
    std::array<std::atomic<float>, kMaxControls> m_Values{};
};

}  // namespace pedal
