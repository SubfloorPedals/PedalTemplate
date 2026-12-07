/*
 *  control_settings.h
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

// Control values in the settings document (task 16.8, settings-storage spec,
// design D14): restored at startup, recorded when a control moves. The
// settings writer saves them later, coalesced.
//
// Core 0 only: these functions allocate.

#pragma once

#include <pedal/control_inputs.h>
#include <pedal/control_values.h>
#include <pedal/hardware.h>
#include <pedal/settings.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pedal {

struct StoredControls {
    StoredControlValues values{};         // per control index, for ControlInputs::Start
    std::vector<ClampedControl> clamped;  // out of range in the document, for the log
    std::size_t added = 0;                // declared but missing: the default was added

    // The document's map was changed and should be saved.
    [[nodiscard]] bool Changed() const noexcept { return !clamped.empty() || added != 0; }
};

// Clamps the stored values to the declared ranges (ClampControlValues),
// adds missing ones with their defaults, and returns them by control index.
[[nodiscard]] StoredControls PrepareStoredControls(const ControlList& controls,
                                                   ControlValueMap& stored);

// Writes the controls whose bit is set in changed into the live settings and,
// with a preset selected, marks the live state modified (D14).
void RecordControlChanges(SettingsPayload& payload, const ControlList& controls,
                          const ControlValues& values, std::uint32_t changed);

}  // namespace pedal
