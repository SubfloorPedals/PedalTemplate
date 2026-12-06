/*
 *  passthrough_effect.h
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

// The template's default effect. So far only its pin assignment, which the
// startup skeleton needs; the effect API (task group 15) adds the processing,
// the settings and the device id.

#pragma once

#include <pedal/hardware.h>

class PassthroughEffect {
public:
    // Default pins (docs/dev/codec-zero.md, task 2.7): all free on the Codec
    // Zero, UART (14/15) and SPI0 (7..11) left alone. Copy and adapt.
    static constexpr pedal::Hardware kHardware{
        .relay = pedal::Gpio{.number = 17},      // pull-down at reset: bypass while booting
        .footswitch = pedal::Gpio{.number = 5},  // to ground, pull-up at reset
        .statusLed = pedal::Gpio{.number = 22},  // pull-down at reset: off while booting
    };
};
