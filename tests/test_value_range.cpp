/*
 *  test_value_range.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/value_range.h>

#include <doctest/doctest.h>

#include <limits>

using pedal::SnapToRange;
using pedal::ValueRange;

namespace {

constexpr ValueRange kThirds{.minimum = 0.0F, .maximum = 10.0F, .step = 3.0F};
constexpr ValueRange kDecibels{.minimum = -12.0F, .maximum = 12.0F, .step = 0.5F};
constexpr ValueRange kContinuous{.minimum = 0.0F, .maximum = 1.0F, .step = 0.0F};

}  // namespace

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): expected values read better inline
TEST_CASE("values snap to the nearest step counted from the minimum") {
    CHECK(SnapToRange(4.4F, kThirds) == 3.0F);
    CHECK(SnapToRange(4.6F, kThirds) == 6.0F);
    CHECK(SnapToRange(-0.3F, kDecibels) == -0.5F);
    CHECK(SnapToRange(-11.8F, kDecibels) == -12.0F);
}

TEST_CASE("values are clamped to the range, also off the step grid") {
    CHECK(SnapToRange(11.0F, kThirds) == kThirds.maximum);  // 12 on the grid, clamped to 10
    CHECK(SnapToRange(-5.0F, kThirds) == kThirds.minimum);
    CHECK(SnapToRange(kThirds.maximum, kThirds) == kThirds.maximum);
}

TEST_CASE("continuous ranges only clamp") {
    constexpr float kInside = 0.123F;
    CHECK(SnapToRange(kInside, kContinuous) == kInside);
    CHECK(SnapToRange(2.0F, kContinuous) == kContinuous.maximum);
}

TEST_CASE("NaN and an inverted range give the minimum") {
    CHECK(SnapToRange(std::numeric_limits<float>::quiet_NaN(), kContinuous) == kContinuous.minimum);
    constexpr ValueRange kInverted{.minimum = 1.0F, .maximum = 0.0F, .step = 0.0F};
    CHECK(SnapToRange(0.5F, kInverted) == kInverted.minimum);
}

TEST_CASE("an off-grid maximum is a valid value") {
    CHECK(SnapToRange(10.0F, kThirds) == kThirds.maximum);
    CHECK(SnapToRange(9.6F, kThirds) == kThirds.maximum);  // nearer to 10 than to 9
    CHECK(SnapToRange(9.4F, kThirds) == 9.0F);
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
