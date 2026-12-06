/*
 *  debounce.h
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

// Time-based debouncer for the footswitch and effect switches (design D8,
// D12). A new level is accepted once the input has kept it for the stable time;
// contact bounce and glitches shorter than that produce no transition.
//
// Feed it with every sample, also when the level did not change, so that time
// can pass: a periodic poll, or GPIO edges plus a periodic call. Levels are
// logical; the caller maps the pull-up (pressed = low).
//
// No allocation; core 0.

#pragma once

#include <chrono>
#include <optional>

namespace pedal {

// Footswitch and switch debounce time (D12).
inline constexpr std::chrono::milliseconds kSwitchDebounceTime{20};

class Debouncer {
public:
    explicit Debouncer(bool level,
                       std::chrono::milliseconds stableTime = kSwitchDebounceTime) noexcept
        : m_level(level), m_candidate(level), m_stableTime(stableTime) {}

    // now: monotonic time of the sample. Returns the new level when it has
    // just been accepted, nothing otherwise.
    [[nodiscard]] std::optional<bool> Update(bool level, std::chrono::milliseconds now) noexcept;

    [[nodiscard]] bool Level() const noexcept { return m_level; }

private:
    bool m_level;                          // accepted level
    bool m_candidate;                      // last sampled level
    std::chrono::milliseconds m_since{0};  // when m_candidate was first seen
    std::chrono::milliseconds m_stableTime;
};

}  // namespace pedal
