/*
 *  status_indication.h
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

// Status LED patterns (true-bypass spec, "Status indication"; task 17.7).
//
//   Bypassed     off
//   Engaged      on
//   AudioFault   two short flashes per second (codec, I2S stream or effect
//                failed, or core 1 stalled): the pedal stays in bypass
//   Update       even blinking at 4 Hz while a firmware update runs
//
// A fault outranks the bypass state, an update outranks a fault.
//
// Core 0. No allocation.

#pragma once

#include <chrono>
#include <cstdint>

namespace pedal {

enum class StatusIndication : std::uint8_t { Bypassed, Engaged, AudioFault, Update };

[[nodiscard]] constexpr StatusIndication SelectIndication(bool updating, bool audioFault,
                                                          bool engaged) noexcept {
    if (updating) {
        return StatusIndication::Update;
    }
    if (audioFault) {
        return StatusIndication::AudioFault;
    }
    return engaged ? StatusIndication::Engaged : StatusIndication::Bypassed;
}

// The LED level at monotonic time `now`.
[[nodiscard]] bool StatusLedOn(StatusIndication indication, std::chrono::milliseconds now) noexcept;

}  // namespace pedal
