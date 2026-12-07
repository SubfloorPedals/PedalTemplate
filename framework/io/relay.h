/*
 *  relay.h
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

// Bypass relay GPIO (design D12, true-bypass spec, task 17.1). Low = relay
// unpowered = input wired to output (bypass); high = signal through the Codec
// Zero. The switching sequence with the mute and the fade is
// pedal::BypassController's; this class only drives the pin.

#pragma once

#include <circle/gpiopin.h>
#include <pedal/hardware.h>

class CRelay {
public:
    CRelay() = default;
    ~CRelay() = default;
    CRelay(const CRelay&) = delete;
    CRelay& operator=(const CRelay&) = delete;
    CRelay(CRelay&&) = delete;
    CRelay& operator=(CRelay&&) = delete;

    // Makes the pin an output driven low (bypass). Fails for a pin outside
    // BCM 9..27, which the build-time validator already rejects.
    bool Configure(pedal::Gpio gpio);

    // After Configure: high (energized, through the codec) or low (bypass).
    void SetEnergized(bool energized);

    [[nodiscard]] bool Energized() const { return m_Energized; }

private:
    CGPIOPin m_Pin;
    bool m_Configured = false;
    bool m_Energized = false;
};
