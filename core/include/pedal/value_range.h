/*
 *  value_range.h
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

// Range and step of a continuous control (encoder or potentiometer, design D8).
// No allocation; used on core 0 by the input decoding.

#pragma once

namespace pedal {

struct ValueRange {
    float minimum = 0.0F;
    float maximum = 1.0F;
    float step = 0.0F;  // > 0: values lie on minimum + k * step; 0: continuous
};

// Clamps value to [minimum, maximum] and moves it to the nearest valid value:
// minimum + k * step, or maximum, which is valid even when it is off the step
// grid. With minimum > maximum (rejected by the hardware validator) the result
// is minimum.
[[nodiscard]] float SnapToRange(float value, const ValueRange& range) noexcept;

}  // namespace pedal
