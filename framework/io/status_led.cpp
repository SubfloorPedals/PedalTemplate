/*
 *  status_led.cpp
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

#include "io/status_led.h"

void CStatusLed::Configure(std::optional<pedal::Gpio> gpio) {
    if (!gpio) {
        return;
    }
    m_Pin.AssignPin(gpio->number);
    m_Pin.SetMode(GPIOModeOutput, TRUE);  // initialized low: off
    m_Configured = true;
    m_On = false;
}

void CStatusLed::Set(bool on) {
    if (!m_Configured || on == m_On) {
        return;
    }
    m_Pin.Write(on ? HIGH : LOW);
    m_On = on;
}
