/*
 *  test_watchdog.cpp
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
#include <pedal/watchdog.h>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>

using pedal::kWatchdogSeconds;
using pedal::kWatchdogServiceInterval;
using pedal::WatchdogGate;
using std::chrono::milliseconds;

namespace {

constexpr milliseconds kLoopTick{1};
constexpr int kTimeoutSpecSeconds = 2;             // true-bypass spec default
constexpr std::uint64_t kBlocksPerInterval = 187;  // 250 ms at 48 kHz, 64 frames
constexpr int kIntervals = 10;

}  // namespace

TEST_CASE("the steady-state watchdog timeout is the spec's 2 s") {
    CHECK(kWatchdogSeconds == kTimeoutSpecSeconds);
}

TEST_CASE("without the audio loop the main loop re-arms once per interval") {
    WatchdogGate gate;
    CHECK(gate.Poll(milliseconds{0}, 0, false));
    CHECK_FALSE(gate.Poll(kLoopTick, 0, false));
    CHECK_FALSE(gate.Poll(kWatchdogServiceInterval - kLoopTick, 0, false));
    CHECK(gate.Poll(kWatchdogServiceInterval, 0, false));
}

TEST_CASE("a running audio loop that completes blocks keeps the watchdog armed") {
    WatchdogGate gate;
    std::uint64_t blocks = 1;
    milliseconds now{0};
    for (int i = 0; i < kIntervals; ++i) {
        CHECK(gate.Poll(now, blocks, true));
        now += kWatchdogServiceInterval;
        blocks += kBlocksPerInterval;
    }
}

TEST_CASE("a stalled audio loop stops the re-arming") {
    WatchdogGate gate;
    REQUIRE(gate.Poll(milliseconds{0}, 100, true));
    // Core 1 hangs: the count stays, however long the main loop keeps asking.
    for (milliseconds now = kWatchdogServiceInterval; now < std::chrono::seconds{kWatchdogSeconds};
         now += kLoopTick) {
        CHECK_FALSE(gate.Poll(now, 100, true));
    }
}

TEST_CASE("an audio loop that has not completed its first block does not re-arm") {
    WatchdogGate gate;
    REQUIRE(gate.Poll(milliseconds{0}, 0, false));  // startup, before the audio start
    CHECK_FALSE(gate.Poll(kWatchdogServiceInterval, 0, true));
    CHECK(gate.Poll(kWatchdogServiceInterval + kLoopTick, 1, true));
}

TEST_CASE("audio progress alone does not re-arm before the interval") {
    WatchdogGate gate;
    REQUIRE(gate.Poll(milliseconds{0}, 1, true));
    CHECK_FALSE(gate.Poll(kLoopTick, 2, true));
}
