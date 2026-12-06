/*
 *  test_potentiometer.cpp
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
#include <pedal/potentiometer.h>

#include <pedal/value_range.h>

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

using pedal::kPotAverageSamples;
using pedal::kPotHysteresis;
using pedal::kPotMaxRaw;
using pedal::MapPotPosition;
using pedal::PotControl;
using pedal::PotFilter;
using pedal::ValueRange;

namespace {

constexpr ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 0.0F};
constexpr ValueRange kDecibels{.minimum = -12.0F, .maximum = 12.0F, .step = 0.5F};
constexpr std::uint16_t kCenter = 512;
constexpr std::uint16_t kJitter = 2;  // +-2 LSB (effect-api spec)
constexpr int kSamples = 1'000;
constexpr float kStored = 30.0F;   // effect-api spec: preset value ...
constexpr float kKnob = 70.0F;     // ... while the knob sits here
constexpr float kPowerOn = 50.0F;  // value stored at power-on
constexpr std::uint16_t kMoveTo = 800;
constexpr double kTolerance = 0.01;  // relative

// Raw reading for a value of kPercent, inverse of MapPotPosition.
std::uint16_t RawFor(float percent) {
    const float span = kPotMaxRaw - (2.0F * kPotHysteresis);
    return static_cast<std::uint16_t>(
        std::lround(kPotHysteresis + (percent / kPercent.maximum * span)));
}

// Readings that jitter by +-kJitter around center, worst case included: runs
// long enough to drag the average from one extreme to the other.
std::uint16_t Jittered(std::uint16_t center, int i) {
    constexpr std::array<int, 5> kOffsets{-kJitter, kJitter, 0, -1, 1};
    const bool longRun = (i / static_cast<int>(kPotAverageSamples)) % 3 != 0;
    const int offset =
        longRun ? ((i / static_cast<int>(kPotAverageSamples)) % 2 == 0 ? -kJitter : kJitter)
                : kOffsets.at(static_cast<std::size_t>(i) % kOffsets.size());
    return static_cast<std::uint16_t>(center + offset);
}

// Feeds jittered readings around center long enough for the position to settle
// after the knob stopped there (see potentiometer.h).
template <typename Sink>
void Rest(Sink& sink, std::uint16_t center) {
    for (int i = 0; i < kSamples; ++i) {
        static_cast<void>(sink.Update(Jittered(center, i)));
    }
}

// Feeds the same reading until the average has settled.
template <typename Sink>
void Settle(Sink& sink, std::uint16_t raw) {
    for (std::size_t i = 0; i < 2 * kPotAverageSamples; ++i) {
        static_cast<void>(sink.Update(raw));
    }
}

}  // namespace

// --- 9.5 filter, hysteresis and mapping ----------------------------------------

TEST_CASE("the filter has no position before the first reading") {
    PotFilter filter;
    CHECK_FALSE(filter.Position().has_value());
    CHECK(filter.Update(kCenter) == kCenter);
    CHECK(filter.Position() == kCenter);
}

TEST_CASE("+-2 LSB jitter gives a stable position and value") {
    for (const std::uint16_t first :
         {std::uint16_t{kCenter - kJitter}, kCenter, std::uint16_t{kCenter + kJitter}}) {
        CAPTURE(first);
        PotFilter filter;
        const std::uint16_t position = filter.Update(first);
        for (int i = 0; i < kSamples; ++i) {
            REQUIRE(filter.Update(Jittered(kCenter, i)) == position);
        }
    }

    PotControl control{kPercent, kPowerOn};
    Settle(control, kCenter);
    Settle(control, kMoveTo);  // picked up: follows the knob
    REQUIRE_FALSE(control.Holding());
    Rest(control, kMoveTo);  // the knob stopped
    const float value = control.Value();
    for (int i = 0; i < kSamples; ++i) {
        REQUIRE(control.Update(Jittered(kMoveTo, i)) == value);
    }
}

TEST_CASE("a full sweep maps to minimum..maximum") {
    for (const ValueRange& range : {kPercent, kDecibels}) {
        PotControl control{range, range.minimum};
        control.Hold(range.minimum);
        float previous = control.Update(0);
        CHECK(previous == range.minimum);
        for (std::uint16_t raw = 1; raw <= kPotMaxRaw; ++raw) {
            const float value = control.Update(raw);
            REQUIRE(value >= previous);  // monotonic
            previous = value;
        }
        Settle(control, kPotMaxRaw);
        CHECK(control.Value() == range.maximum);
        previous = control.Value();

        for (int raw = kPotMaxRaw; raw >= 0; --raw) {
            const float value = control.Update(static_cast<std::uint16_t>(raw));
            REQUIRE(value <= previous);
            previous = value;
        }
        Settle(control, 0);
        CHECK(control.Value() == range.minimum);
    }
}

TEST_CASE("the position follows the average and trails it by the band") {
    PotFilter filter;
    REQUIRE(filter.Update(kCenter) == kCenter);
    Settle(filter, kCenter + kPotHysteresis);  // inside the band
    CHECK(filter.Position() == kCenter);
    Settle(filter, kCenter + kPotHysteresis + 1);  // just outside
    CHECK(filter.Position() == kCenter + 1);
    Settle(filter, kCenter - kPotHysteresis);
    CHECK(filter.Position() == kCenter);
}

TEST_CASE("readings above 10 bit count as full scale") {
    PotFilter filter;
    constexpr std::uint16_t kGarbage = 0xFFFF;
    CHECK(filter.Update(kGarbage) == kPotMaxRaw - kPotHysteresis);
}

TEST_CASE("the hysteresis is limited to a quarter of the raw range") {
    constexpr std::uint16_t kHuge = 1'000;
    constexpr std::uint16_t kQuarter = (kPotMaxRaw + 1) / 4;
    CHECK(PotFilter{kHuge}.Hysteresis() == kQuarter);
    CHECK(MapPotPosition(kQuarter, kHuge, kPercent) == kPercent.minimum);
}

TEST_CASE("positions map linearly and onto the step grid") {
    constexpr float kHalf = 50.0F;
    CHECK(MapPotPosition(RawFor(kHalf), kPotHysteresis, kPercent) ==
          doctest::Approx(kHalf).epsilon(kTolerance));
    CHECK(MapPotPosition(kCenter, kPotHysteresis, kDecibels) == 0.0F);
    CHECK(MapPotPosition(0, kPotHysteresis, kPercent) == kPercent.minimum);
    CHECK(MapPotPosition(kPotMaxRaw, kPotHysteresis, kPercent) == kPercent.maximum);
}

// --- 9.7 pickup rule -----------------------------------------------------------

TEST_CASE("at power-on the stored value holds until the knob moves") {
    PotControl control{kPercent, kPowerOn};
    CHECK(control.Holding());
    CHECK(control.Value() == kPowerOn);
    for (int i = 0; i < kSamples; ++i) {
        REQUIRE(control.Update(Jittered(RawFor(kKnob), i)) == kPowerOn);
    }
    CHECK(control.Holding());
}

TEST_CASE("a preset value holds until the knob leaves the hysteresis band, then follows") {
    PotControl control{kPercent, kPowerOn};
    const std::uint16_t knob = RawFor(kKnob);
    Settle(control, knob);
    Settle(control, kMoveTo);  // following the knob before the preset
    Rest(control, knob);
    REQUIRE(control.Value() == doctest::Approx(kKnob).epsilon(kTolerance));

    control.Hold(kStored);  // preset selected: 30 while the knob sits at 70
    CHECK(control.Value() == kStored);
    for (int i = 0; i < kSamples; ++i) {
        REQUIRE(control.Update(Jittered(knob, i)) == kStored);
    }
    CHECK(control.Holding());

    Settle(control, kMoveTo);  // knob moved
    CHECK_FALSE(control.Holding());
    CHECK(control.Value() ==
          doctest::Approx(MapPotPosition(kMoveTo - kPotHysteresis, kPotHysteresis, kPercent)));
}

TEST_CASE("the knob is picked up as soon as the position moves") {
    PotControl control{kPercent, kPowerOn};
    Settle(control, kCenter);
    Settle(control, kCenter + kPotHysteresis);
    CHECK(control.Holding());
    static_cast<void>(control.Update(kCenter + kPotHysteresis + 1));
    Settle(control, kCenter + kPotHysteresis + 1);
    CHECK_FALSE(control.Holding());
    CHECK(control.Value() ==
          doctest::Approx(MapPotPosition(kCenter + 1, kPotHysteresis, kPercent)));
}

TEST_CASE("a hold without readings takes its reference from the first reading") {
    PotControl control{kPercent, kPowerOn};
    control.Hold(kStored);
    CHECK(control.Update(RawFor(kKnob)) == kStored);
    Settle(control, RawFor(kKnob));
    CHECK(control.Holding());
}

TEST_CASE("held values are kept inside the range") {
    PotControl control{kDecibels, 0.0F};
    constexpr float kTooLoud = 20.0F;
    control.Hold(kTooLoud);
    CHECK(control.Value() == kDecibels.maximum);
}
