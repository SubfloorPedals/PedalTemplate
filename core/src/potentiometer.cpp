/*
 *  potentiometer.cpp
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

#include <pedal/potentiometer.h>

#include <algorithm>

namespace pedal {

namespace {

// Keeps a usable span between the two follower limits.
constexpr std::uint16_t kMaxHysteresis = (kPotMaxRaw + 1) / 4;

}  // namespace

PotFilter::PotFilter(std::uint16_t hysteresis) noexcept
    : m_hysteresis(std::min(hysteresis, kMaxHysteresis)) {}

std::uint16_t PotFilter::Update(std::uint16_t raw) noexcept {
    raw = std::min(raw, kPotMaxRaw);
    if (!m_primed) {
        m_samples.fill(raw);
        m_sum = std::uint32_t{raw} * kPotAverageSamples;
    }
    // m_next < size:
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
    std::uint16_t& oldest = m_samples[m_next];
    m_sum = m_sum - oldest + raw;
    oldest = raw;
    m_next = (m_next + 1) % kPotAverageSamples;

    // Rounded mean; at most kPotMaxRaw, so it fits.
    const auto average =
        static_cast<std::uint16_t>((m_sum + (kPotAverageSamples / 2)) / kPotAverageSamples);
    const std::uint16_t low = m_hysteresis;
    const auto high = static_cast<std::uint16_t>(kPotMaxRaw - m_hysteresis);
    if (!m_primed) {
        m_position = std::clamp(average, low, high);
        m_primed = true;
    } else if (average > m_position + m_hysteresis) {
        m_position = static_cast<std::uint16_t>(average - m_hysteresis);
    } else if (average + m_hysteresis < m_position) {
        m_position = static_cast<std::uint16_t>(average + m_hysteresis);
    }
    return m_position;
}

std::optional<std::uint16_t> PotFilter::Position() const noexcept {
    return m_primed ? std::optional{m_position} : std::nullopt;
}

float MapPotPosition(std::uint16_t position, std::uint16_t hysteresis,
                     const ValueRange& range) noexcept {
    hysteresis = std::min(hysteresis, kMaxHysteresis);
    const float low = hysteresis;
    const auto span = static_cast<float>(kPotMaxRaw - (2 * hysteresis));
    const float fraction = std::clamp((static_cast<float>(position) - low) / span, 0.0F, 1.0F);
    return SnapToRange(range.minimum + (fraction * (range.maximum - range.minimum)), range);
}

void PotControl::Hold(float value) noexcept {
    m_value = SnapToRange(value, m_range);
    m_holding = true;
    m_reference = m_filter.Position();
}

float PotControl::Update(std::uint16_t raw) noexcept {
    const std::uint16_t position = m_filter.Update(raw);
    if (m_holding) {
        if (!m_reference) {
            m_reference = position;
        } else if (position != *m_reference) {
            m_holding = false;  // the knob left the hysteresis band
        }
    }
    if (!m_holding) {
        m_value = MapPotPosition(position, m_filter.Hysteresis(), m_range);
    }
    return m_value;
}

}  // namespace pedal
