/*
 *  test_quadrature.cpp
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
#include <pedal/quadrature.h>

#include <pedal/value_range.h>

#include <doctest/doctest.h>

#include <array>
#include <vector>

using pedal::QuadratureDecoder;
using pedal::StepValue;
using pedal::ValueRange;

namespace {

struct Ab {
    bool a = false;
    bool b = false;
};

constexpr Ab k00{.a = false, .b = false};
constexpr Ab k01{.a = false, .b = true};
constexpr Ab k10{.a = true, .b = false};
constexpr Ab k11{.a = true, .b = true};

// One detent from 00, A leading (+1) and B leading (-1).
constexpr std::array kForward{k10, k11, k01, k00};
constexpr std::array kBackward{k01, k11, k10, k00};

constexpr int kTurns = 25;
constexpr ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 1.0F};
constexpr float kDefault = 50.0F;
constexpr float kAboveMax = 60;  // detents from the default past the maximum

QuadratureDecoder At00(int transitionsPerDetent = pedal::kTransitionsPerDetent) {
    return QuadratureDecoder{false, false, transitionsPerDetent};
}

template <typename Sequence>
std::vector<int> Feed(QuadratureDecoder& decoder, const Sequence& states) {
    std::vector<int> results;
    for (const Ab& state : states) {
        results.push_back(decoder.Update(state.a, state.b));
    }
    return results;
}

template <typename Sequence>
int Sum(QuadratureDecoder& decoder, const Sequence& states, int repeat = 1) {
    int total = 0;
    for (int i = 0; i < repeat; ++i) {
        for (const int detent : Feed(decoder, states)) {
            total += detent;
        }
    }
    return total;
}

}  // namespace

// --- 9.3 quadrature decoder -------------------------------------------------

TEST_CASE("A leading B counts one detent up per full cycle") {
    QuadratureDecoder decoder = At00();
    CHECK(Feed(decoder, kForward) == std::vector{0, 0, 0, 1});
    CHECK(Sum(decoder, kForward, kTurns) == kTurns);
}

TEST_CASE("B leading A counts one detent down per full cycle") {
    QuadratureDecoder decoder = At00();
    CHECK(Feed(decoder, kBackward) == std::vector{0, 0, 0, -1});
    CHECK(Sum(decoder, kBackward, kTurns) == -kTurns);
}

TEST_CASE("an encoder resting at 11 counts from there") {
    QuadratureDecoder decoder{true, true};
    CHECK(Feed(decoder, std::array{k01, k00, k10, k11}) == std::vector{0, 0, 0, 1});
}

TEST_CASE("transitions that skip a state are ignored") {
    QuadratureDecoder decoder = At00();
    // 00 <-> 11 and 01 <-> 10 change both contacts: direction unknown.
    CHECK(Sum(decoder, std::array{k11, k00}, kTurns) == 0);
    CHECK(Sum(decoder, std::array{k01, k10, k01, k00}, kTurns) == 0);
    // Valid detents still count afterwards.
    CHECK(Sum(decoder, kForward) == 1);
}

TEST_CASE("contact bounce cancels out") {
    QuadratureDecoder decoder = At00();
    CHECK(Sum(decoder, std::array{k10, k00}, kTurns) == 0);  // A bouncing at the first edge
    CHECK(Feed(decoder, kForward) == std::vector{0, 0, 0, 1});
}

TEST_CASE("turning back before the detent counts nothing") {
    QuadratureDecoder decoder = At00();
    CHECK(Sum(decoder, std::array{k10, k11, k10, k00}) == 0);
}

TEST_CASE("half-step encoders count two transitions per detent") {
    QuadratureDecoder decoder = At00(2);
    CHECK(Feed(decoder, kForward) == std::vector{0, 1, 0, 1});
}

TEST_CASE("a non-positive transitions-per-detent counts every transition") {
    QuadratureDecoder decoder = At00(0);
    CHECK(Feed(decoder, kBackward) == std::vector{-1, -1, -1, -1});
}

// --- range and step ------------------------------------------------------------

TEST_CASE("encoder steps move the value by the step") {
    CHECK(StepValue(kDefault, 1, kPercent) == kDefault + 1.0F);
    CHECK(StepValue(kDefault, -1, kPercent) == kDefault - 1.0F);
    CHECK(StepValue(kDefault, 0, kPercent) == kDefault);
}

TEST_CASE("encoder values are clamped to the range") {
    CHECK(StepValue(kDefault, static_cast<int>(kAboveMax), kPercent) == kPercent.maximum);
    CHECK(StepValue(kDefault, -static_cast<int>(kAboveMax), kPercent) == kPercent.minimum);
    CHECK(StepValue(kPercent.maximum, 1, kPercent) == kPercent.maximum);
}

TEST_CASE("fractional steps do not accumulate rounding errors") {
    constexpr ValueRange kTenths{.minimum = 0.0F, .maximum = 1.0F, .step = 0.1F};
    constexpr int kSteps = 10;
    float value = kTenths.minimum;
    for (int i = 0; i < kSteps; ++i) {
        value = StepValue(value, 1, kTenths);
    }
    CHECK(value == kTenths.maximum);
    for (int i = 0; i < kSteps; ++i) {
        value = StepValue(value, -1, kTenths);
    }
    CHECK(value == kTenths.minimum);
}

TEST_CASE("an off-grid maximum is one step above the top grid value") {
    constexpr ValueRange kThirds{.minimum = 0.0F, .maximum = 10.0F, .step = 3.0F};
    constexpr float kTop = 9.0F;
    CHECK(StepValue(kTop, 1, kThirds) == kThirds.maximum);
    CHECK(StepValue(kThirds.maximum, -1, kThirds) == kTop);
    CHECK(StepValue(kThirds.maximum, -2, kThirds) == kTop - kThirds.step);
    CHECK(StepValue(kPercent.maximum, -1, kPercent) == kPercent.maximum - 1.0F);  // on the grid
}

TEST_CASE("an encoder with step 0 does not move") {
    constexpr ValueRange kContinuous{.minimum = 0.0F, .maximum = 1.0F, .step = 0.0F};
    constexpr float kHalf = 0.5F;
    CHECK(StepValue(kHalf, kTurns, kContinuous) == kHalf);
}
