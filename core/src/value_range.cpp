/*
 *  value_range.cpp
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

#include <pedal/value_range.h>

#include <cmath>

namespace pedal {

namespace {

// Not std::clamp: that is undefined for minimum > maximum.
float Clamp(float value, const ValueRange& range) noexcept {
    if (value > range.maximum) {
        value = range.maximum;
    }
    if (!(value >= range.minimum)) {  // also catches NaN
        value = range.minimum;
    }
    return value;
}

}  // namespace

float SnapToRange(float value, const ValueRange& range) noexcept {
    value = Clamp(value, range);
    if (range.step <= 0.0F) {
        return value;
    }
    // Counted from minimum, so repeated steps do not accumulate rounding errors.
    const float snapped = Clamp(
        range.minimum + (std::round((value - range.minimum) / range.step) * range.step), range);
    // The maximum is a valid value even when it is off the grid.
    return range.maximum - value < std::abs(value - snapped) ? range.maximum : snapped;
}

}  // namespace pedal
