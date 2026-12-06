/*
 *  quadrature.h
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

// Rotary encoder quadrature decoding (design D8). The decoder follows the
// Gray-code sequence of the A and B contacts and counts one detent per full
// cycle of valid transitions:
//
//   A leads B:  AB 00 -> 10 -> 11 -> 01 -> 00   +1 (swap the pins to invert)
//   B leads A:  AB 00 -> 01 -> 11 -> 10 -> 00   -1
//
// A transition that changes both contacts at once skipped a state, so its
// direction is unknown: it is ignored. Contact bounce goes back and forth
// between two neighboring states and cancels out.
//
// Sample the contacts after every edge (GPIO interrupt) or fast enough not to
// miss a state. No allocation; core 0.

#pragma once

#include <pedal/value_range.h>

#include <cstdint>

namespace pedal {

// Transitions per detent of the common mechanical encoders (EC11 and similar).
inline constexpr int kTransitionsPerDetent = 4;

class QuadratureDecoder {
public:
    // a, b: the contact levels at start. transitionsPerDetent: 4 for full-step
    // encoders, 2 for half-step ones, 1 to count every transition.
    QuadratureDecoder(bool a, bool b, int transitionsPerDetent = kTransitionsPerDetent) noexcept
        : m_state(Encode(a, b)),
          m_transitionsPerDetent(transitionsPerDetent > 0 ? transitionsPerDetent : 1) {}

    // Returns +1 or -1 when a detent has been completed, 0 otherwise.
    [[nodiscard]] int Update(bool a, bool b) noexcept;

private:
    [[nodiscard]] static constexpr std::uint8_t Encode(bool a, bool b) noexcept {
        return static_cast<std::uint8_t>((a ? 2U : 0U) | (b ? 1U : 0U));
    }

    std::uint8_t m_state;  // AB as two bits
    int m_transitionsPerDetent;
    int m_count = 0;  // transitions towards the next detent, signed
};

// The encoder control value after detents (positive: up): moved by
// detents * step, kept on the step grid and inside the range. With step 0 the
// value does not move.
[[nodiscard]] float StepValue(float value, int detents, const ValueRange& range) noexcept;

}  // namespace pedal
