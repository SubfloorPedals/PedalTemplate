/*
 *  effect_registration.h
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

// The one effect of a build (design D8). The effect defines
// kRegisteredEffect exactly once: a second definition fails to link, none
// leaves the framework's reference undefined. The object is constant
// initialized, so the framework can read the pin assignment before any
// constructor has run and without constructing the effect.
//
// The effect API (task group 15) defines it through PEDAL_REGISTER_EFFECT and
// adds the effect factory and the settings codec.

#pragma once

#include <pedal/hardware.h>

namespace pedal {

struct EffectRegistration {
    const Hardware* hardware = nullptr;  // the effect's kHardware
};

extern const EffectRegistration kRegisteredEffect;

}  // namespace pedal
