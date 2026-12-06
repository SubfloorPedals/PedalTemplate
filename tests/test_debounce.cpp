/*
 *  test_debounce.cpp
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
#include <pedal/debounce.h>

#include <doctest/doctest.h>

#include <chrono>
#include <optional>
#include <vector>

using pedal::Debouncer;
using pedal::kSwitchDebounceTime;
using std::chrono::milliseconds;

namespace {

constexpr milliseconds kTick{1};  // 1 kHz poll
constexpr milliseconds kRun{100};
constexpr int kSpecDebounceMs = 20;  // design D12
constexpr milliseconds kShortBounce{5};
constexpr milliseconds kLongBounce{9};
constexpr milliseconds kEdge{1'000};

struct Transition {
    bool level = false;
    milliseconds at{0};
};

// Polls the debouncer every kTick from start for kRun with the level that
// input(t) gives, and records the accepted transitions and the last raw edge.
template <typename Input>
std::vector<Transition> Run(Debouncer& debouncer, milliseconds start, Input input,
                            milliseconds& lastEdge) {
    std::vector<Transition> transitions;
    bool previous = debouncer.Level();
    for (milliseconds t = start; t < start + kRun; t += kTick) {
        const bool level = input(t - start);
        if (level != previous) {
            lastEdge = t;
            previous = level;
        }
        if (const std::optional<bool> accepted = debouncer.Update(level, t)) {
            transitions.push_back(Transition{.level = *accepted, .at = t});
        }
    }
    return transitions;
}

// Toggles every millisecond for bounce, then holds level.
auto Bouncing(bool level, milliseconds bounce) {
    return [level, bounce](milliseconds t) {
        if (t < bounce) {
            return (t.count() % 2 == 0) == level;
        }
        return level;
    };
}

}  // namespace

// --- 9.1 debouncer -------------------------------------------------------------

TEST_CASE("the switch debounce time is 20 ms") {
    static_assert(kSwitchDebounceTime == milliseconds{kSpecDebounceMs});
    CHECK(Debouncer{false}.Level() == false);
    CHECK(Debouncer{true}.Level() == true);
}

TEST_CASE("bounce under 10 ms gives exactly one transition") {
    milliseconds bounce{0};
    SUBCASE("5 ms (effect-api spec)") {
        bounce = kShortBounce;
    }
    SUBCASE("9 ms (true-bypass spec: under 10 ms)") {
        bounce = kLongBounce;
    }
    SUBCASE("no bounce") {
        bounce = milliseconds{0};
    }

    Debouncer debouncer{false};
    milliseconds lastEdge{0};
    const auto transitions = Run(debouncer, milliseconds{0}, Bouncing(true, bounce), lastEdge);
    REQUIRE(transitions.size() == 1);
    CHECK(transitions.at(0).level);
    CHECK(transitions.at(0).at == lastEdge + kSwitchDebounceTime);
    CHECK(debouncer.Level());
}

TEST_CASE("a bouncing press and release give one transition each") {
    Debouncer debouncer{false};
    milliseconds lastEdge{0};
    const auto press = Run(debouncer, milliseconds{0}, Bouncing(true, kLongBounce), lastEdge);
    const auto release = Run(debouncer, kRun, Bouncing(false, kLongBounce), lastEdge);
    REQUIRE(press.size() == 1);
    REQUIRE(release.size() == 1);
    CHECK(press.at(0).level);
    CHECK_FALSE(release.at(0).level);
    CHECK_FALSE(debouncer.Level());
}

TEST_CASE("a glitch shorter than the debounce time gives no transition") {
    Debouncer debouncer{false};
    milliseconds lastEdge{0};
    const milliseconds glitch = kSwitchDebounceTime - kTick;
    const auto transitions =
        Run(debouncer, milliseconds{0}, [glitch](milliseconds t) { return t < glitch; }, lastEdge);
    CHECK(transitions.empty());
    CHECK_FALSE(debouncer.Level());
}

TEST_CASE("a level is accepted after exactly the debounce time") {
    Debouncer debouncer{false};
    CHECK_FALSE(debouncer.Update(true, kEdge).has_value());
    CHECK_FALSE(debouncer.Update(true, kEdge + kSwitchDebounceTime - kTick).has_value());
    CHECK(debouncer.Update(true, kEdge + kSwitchDebounceTime) == std::optional{true});
    CHECK_FALSE(debouncer.Update(true, kEdge + 2 * kSwitchDebounceTime).has_value());
}

TEST_CASE("sparse samples (edges plus a late poll) work") {
    Debouncer debouncer{true};
    CHECK_FALSE(debouncer.Update(false, kEdge).has_value());
    CHECK(debouncer.Update(false, kEdge + kRun) == std::optional{false});
}

TEST_CASE("a custom debounce time is honored") {
    const milliseconds stable = kShortBounce;
    Debouncer debouncer{false, stable};
    CHECK_FALSE(debouncer.Update(true, milliseconds{0}).has_value());
    CHECK(debouncer.Update(true, stable) == std::optional{true});
}
