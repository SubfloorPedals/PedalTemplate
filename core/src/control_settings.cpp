/*
 *  control_settings.cpp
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

#include <pedal/control_settings.h>

#include <string>

namespace pedal {

StoredControls PrepareStoredControls(const ControlList& controls, ControlValueMap& stored) {
    std::vector<ControlRange> ranges;
    ranges.reserve(controls.Size());
    for (const Control& control : controls.Items()) {
        ranges.push_back(ControlRange{.id = control.id,
                                      .minimum = control.range.minimum,
                                      .maximum = control.range.maximum,
                                      .defaultValue = control.defaultValue});
    }

    StoredControls result;
    const std::size_t before = stored.size();
    result.clamped = ClampControlValues(stored, ranges);
    result.added = stored.size() - before;

    std::size_t index = 0;
    for (const Control& control : controls.Items()) {
        const auto found = stored.find(control.id);
        result.values.at(index) = found != stored.end() ? found->second : control.defaultValue;
        ++index;
    }
    return result;
}

void RecordControlChanges(SettingsPayload& payload, const ControlList& controls,
                          const ControlValues& values, std::uint32_t changed) {
    if (changed == 0) {
        return;
    }
    std::size_t index = 0;
    for (const Control& control : controls.Items()) {
        if ((changed & (1U << index)) != 0) {
            payload.framework.controls.insert_or_assign(std::string{control.id},
                                                        values.Value(index));
        }
        ++index;
    }
    if (payload.framework.activePreset) {
        payload.framework.modified = true;
    }
}

}  // namespace pedal
