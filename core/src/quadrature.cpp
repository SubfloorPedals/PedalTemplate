/*
 *  quadrature.cpp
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

#include <pedal/quadrature.h>

#include <array>
#include <cmath>
#include <cstddef>

namespace pedal {

namespace {

constexpr unsigned kStateBits = 2;

// Direction of the transition from state (index >> 2) to state (index & 3):
// +1 when A leads B, -1 when B leads A, 0 for no change or a skipped state.
// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): the Gray-code table
constexpr std::array<std::int8_t, 16> kTransition{
    //  to: 00  01  10  11
    0,  -1, +1, 0,   // from 00
    +1, 0,  0,  -1,  // from 01
    -1, 0,  0,  +1,  // from 10
    0,  +1, -1, 0,   // from 11
};
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

}  // namespace

int QuadratureDecoder::Update(bool a, bool b) noexcept {
    const std::uint8_t next = Encode(a, b);
    const auto index = static_cast<std::size_t>((m_state << kStateBits) | next);
    m_state = next;
    // index < 16:
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
    m_count += kTransition[index];
    if (m_count >= m_transitionsPerDetent) {
        m_count -= m_transitionsPerDetent;
        return 1;
    }
    if (m_count <= -m_transitionsPerDetent) {
        m_count += m_transitionsPerDetent;
        return -1;
    }
    return 0;
}

float StepValue(float value, int detents, const ValueRange& range) noexcept {
    if (range.step <= 0.0F) {
        return SnapToRange(value, range);
    }
    if (detents < 0 && value >= range.maximum) {
        // An off-grid maximum is one step above the highest grid value.
        const float top =
            range.minimum + (std::floor((range.maximum - range.minimum) / range.step) * range.step);
        if (top < range.maximum) {
            value = top;
            ++detents;
        }
    }
    return SnapToRange(value + (static_cast<float>(detents) * range.step), range);
}

}  // namespace pedal
