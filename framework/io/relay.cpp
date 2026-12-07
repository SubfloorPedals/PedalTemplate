/*
 *  relay.cpp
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

#include "io/relay.h"

bool CRelay::Configure(pedal::Gpio gpio) {
    if (!pedal::IsRelayGpio(gpio)) {
        return false;
    }
    // SetMode with initialization switches the pull off, makes the pin an
    // output and then writes low. Until then the reset pull-down and the
    // external pull-down hold the transistor off; the output latch is low
    // after reset, as neither the GPU firmware nor the bootloader drive the pin.
    m_Pin.AssignPin(gpio.number);
    m_Pin.SetMode(GPIOModeOutput, TRUE);
    m_Pin.Write(LOW);
    m_Configured = true;
    m_Energized = false;
    return true;
}

void CRelay::SetEnergized(bool energized) {
    if (!m_Configured) {
        return;  // never driven: the pull-downs keep the relay in bypass
    }
    m_Pin.Write(energized ? HIGH : LOW);
    m_Energized = energized;
}
