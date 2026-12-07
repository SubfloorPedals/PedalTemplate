/*
 *  status_led.h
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

// The optional status LED of the effect's kHardware (task 17.7): an output,
// high = lit. The patterns are pedal::StatusLedOn's
// (pedal/status_indication.h); without a declared LED every call does
// nothing.
//
// Core 0 (main loop).

#pragma once

#include <circle/gpiopin.h>
#include <pedal/hardware.h>

#include <optional>

class CStatusLed {
public:
    CStatusLed() = default;
    ~CStatusLed() = default;
    CStatusLed(const CStatusLed&) = delete;
    CStatusLed& operator=(const CStatusLed&) = delete;
    CStatusLed(CStatusLed&&) = delete;
    CStatusLed& operator=(CStatusLed&&) = delete;

    // Makes the pin an output, LED off.
    void Configure(std::optional<pedal::Gpio> gpio);

    // Writes the pin only when the level changes.
    void Set(bool on);

private:
    CGPIOPin m_Pin;
    bool m_Configured = false;
    bool m_On = false;
};
