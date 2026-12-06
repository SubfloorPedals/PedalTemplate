/*
 *  registration.cpp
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

// Registers the passthrough effect as the effect of this build. Task group 15
// replaces this with PEDAL_REGISTER_EFFECT(PassthroughEffect).

#include <pedal/effect_registration.h>

#include "passthrough_effect.h"

static_assert(pedal::IsRelayGpio(PassthroughEffect::kHardware.relay),
              "the relay must be on BCM GPIO 9..27");

namespace pedal {

constinit const EffectRegistration kRegisteredEffect{.hardware = &PassthroughEffect::kHardware};

}  // namespace pedal
