/*
 *  hardware.h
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

// An effect's compile-time pin assignment (design D8): every effect declares
// `static constexpr Hardware kHardware{...}`, and the framework reads it
// without constructing the effect, so the relay pin is driven low as the
// first startup step.
//
// This is the part the startup skeleton needs: relay, footswitch, status LED.
// The effect API (task group 15) adds controls, the MCP3008 bus, the display
// and the build-time validator.
//
// Freestanding, no allocation.

#pragma once

#include <cstdint>
#include <optional>

namespace pedal {

// A BCM GPIO number (0..27 on the 40-pin header).
struct Gpio {
    std::uint8_t number = 0;

    friend constexpr bool operator==(Gpio, Gpio) = default;
};

// The relay pin must reset to pull-down, so the relay stays unpowered until
// the framework drives it (true-bypass spec): BCM GPIO 9 to 27.
inline constexpr std::uint8_t kFirstRelayGpio = 9;
inline constexpr std::uint8_t kLastRelayGpio = 27;

[[nodiscard]] constexpr bool IsRelayGpio(Gpio gpio) noexcept {
    return gpio.number >= kFirstRelayGpio && gpio.number <= kLastRelayGpio;
}

struct Hardware {
    Gpio relay;       // drives the relay transistor; high = engaged (BCM 9..27)
    Gpio footswitch;  // momentary switch to ground
    std::optional<Gpio> statusLed;
};

}  // namespace pedal
