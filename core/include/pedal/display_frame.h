/*
 *  display_frame.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-10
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

// Frame timing and partial pushes of the render loop on core 2 (design D13,
// task 21.5).
//
// FramePacer spaces frames by the effect's rate, at most kMaxDisplayFps.
// After a frame that ran late, the next one follows one interval later
// rather than at once, so a slow push never turns into a burst.
//
// ChangedBands compares two 1-bit frames in bands of 8 rows (an SSD1306
// page). The display service pushes only the bands that changed, one at a
// time, so it holds the I2C bus it shares with the codec for one band at most.
//
// Freestanding, no allocation.

#pragma once

#include <pedal/canvas.h>
#include <pedal/hardware.h>

#include <chrono>
#include <cstdint>
#include <span>

namespace pedal {

class FramePacer {
public:
    // `fps` is clamped to 1 to kMaxDisplayFps.
    explicit FramePacer(unsigned fps) noexcept;

    [[nodiscard]] std::chrono::microseconds Interval() const noexcept { return m_Interval; }

    // True when a frame is due at `now`; the next one is then due an
    // interval after the later of `now` and the time this one was due.
    // The first call is always due.
    [[nodiscard]] bool Due(std::chrono::microseconds now) noexcept;

private:
    std::chrono::microseconds m_Interval;
    std::chrono::microseconds m_Next{0};
    bool m_Started = false;
};

// Rows per band (an SSD1306 page).
inline constexpr int kBandRows = 8;
// Bands ChangedBands can report: 32 bands of 8 rows, 256 rows.
inline constexpr int kMaxBands = 32;

// Bit b is set when band b (rows 8b to 8b+7) differs between `shown` and
// `next`, two buffers in MonoCanvas layout for `size`. All bands count as
// changed when either buffer is too small for `size`.
[[nodiscard]] std::uint32_t ChangedBands(std::span<const std::uint8_t> shown,
                                         std::span<const std::uint8_t> next, Size size) noexcept;

}  // namespace pedal
