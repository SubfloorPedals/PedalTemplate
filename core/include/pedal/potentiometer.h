/*
 *  potentiometer.h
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

// Potentiometer reading (design D8): 10-bit MCP3008 samples at 200 Hz go
// through
//
//   PotFilter       moving average over kPotAverageSamples readings, then a
//                   hysteresis follower: the position moves only when the
//                   average leaves the band of +-hysteresis around it, and
//                   then trails the average by the band
//   MapPotPosition  position to the control range; the follower reaches
//                   hysteresis..kPotMaxRaw - hysteresis, so that span maps to
//                   minimum..maximum and both end stops give exact values
//   PotControl      the two plus the pickup rule: after power-on or a preset
//                   selection the stored value holds until the position moves,
//                   i.e. until the knob leaves the hysteresis band
//
// The hysteresis must cover the whole spread of the jitter: readings that
// jitter by +-2 LSB differ by up to 4, so the default band is 4. Right after
// the knob stops, the position trails the average by the band; the first
// jitter peak can move it once more, by at most half the band, and from then
// on it stays.
//
// No allocation; core 0.

#pragma once

#include <pedal/value_range.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace pedal {

inline constexpr std::uint16_t kPotMaxRaw = 1023;     // MCP3008: 10 bit
inline constexpr std::size_t kPotAverageSamples = 8;  // 40 ms at 200 Hz
inline constexpr std::uint16_t kPotHysteresis = 4;

class PotFilter {
public:
    // hysteresis is limited to a quarter of the raw range.
    explicit PotFilter(std::uint16_t hysteresis = kPotHysteresis) noexcept;

    // Takes one raw reading (values above kPotMaxRaw count as kPotMaxRaw) and
    // returns the position. The first reading fills the whole average.
    std::uint16_t Update(std::uint16_t raw) noexcept;

    // Nothing before the first reading.
    [[nodiscard]] std::optional<std::uint16_t> Position() const noexcept;
    [[nodiscard]] std::uint16_t Hysteresis() const noexcept { return m_hysteresis; }

private:
    std::array<std::uint16_t, kPotAverageSamples> m_samples{};
    std::size_t m_next = 0;  // ring buffer index
    std::uint32_t m_sum = 0;
    std::uint16_t m_hysteresis;
    std::uint16_t m_position = 0;
    bool m_primed = false;
};

// Maps a PotFilter position to range, on the step grid.
[[nodiscard]] float MapPotPosition(std::uint16_t position, std::uint16_t hysteresis,
                                   const ValueRange& range) noexcept;

class PotControl {
public:
    // Starts holding value (power-on with the stored value).
    PotControl(const ValueRange& range, float value,
               std::uint16_t hysteresis = kPotHysteresis) noexcept
        : m_filter(hysteresis), m_range(range), m_value(SnapToRange(value, range)) {}

    // Holds value until the knob moves (power-on, preset selected). The
    // position at this moment, or at the next reading if there was none yet,
    // is the reference.
    void Hold(float value) noexcept;

    // Takes one raw reading and returns the control value.
    float Update(std::uint16_t raw) noexcept;

    [[nodiscard]] float Value() const noexcept { return m_value; }
    [[nodiscard]] bool Holding() const noexcept { return m_holding; }

private:
    PotFilter m_filter;
    ValueRange m_range;
    float m_value;
    bool m_holding = true;
    std::optional<std::uint16_t> m_reference;  // position when the hold began
};

}  // namespace pedal
