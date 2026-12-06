/*
 *  test_save_scheduler.cpp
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
#include <pedal/save_scheduler.h>

#include <doctest/doctest.h>

#include <chrono>
#include <vector>

using pedal::kSettingsSaveInterval;
using pedal::SaveScheduler;
using std::chrono::milliseconds;

namespace {

constexpr milliseconds kPoll{10};  // main loop
constexpr int kSpecIntervalMs = 2000;
constexpr int kBurstChanges = 50;
constexpr milliseconds kBurstLength{1000};
constexpr milliseconds kObservation{10000};

}  // namespace

TEST_CASE("the save interval is the spec's 2 s") {
    CHECK(kSettingsSaveInterval == milliseconds{kSpecIntervalMs});
}

TEST_CASE("nothing is due without a change") {
    SaveScheduler scheduler;
    CHECK_FALSE(scheduler.Pending());
    CHECK_FALSE(scheduler.Due(milliseconds{0}));
}

TEST_CASE("a single change after a quiet period is written at once") {
    SaveScheduler scheduler;
    scheduler.MarkChanged();
    CHECK(scheduler.Due(milliseconds{0}));
    scheduler.Done(milliseconds{0});
    CHECK_FALSE(scheduler.Pending());
    CHECK_FALSE(scheduler.Due(kObservation));
}

TEST_CASE("an encoder burst of 50 changes in 1 s costs at most one write per 2 s") {
    SaveScheduler scheduler;
    std::vector<milliseconds> writes;
    const milliseconds step = kBurstLength / kBurstChanges;
    milliseconds lastChange{0};
    for (milliseconds now{0}; now < kObservation; now += kPoll) {
        if (now < kBurstLength && now % step == milliseconds{0}) {
            scheduler.MarkChanged();
            lastChange = now;
        }
        if (scheduler.Due(now)) {
            writes.push_back(now);
            scheduler.Done(now);
        }
    }
    REQUIRE(writes.size() == 2);
    CHECK(writes.at(1) - writes.at(0) >= kSettingsSaveInterval);
    // The last change reaches the card at most one interval later.
    CHECK(writes.back() >= lastChange);
    CHECK(writes.back() - lastChange <= kSettingsSaveInterval);
    CHECK_FALSE(scheduler.Pending());
}

TEST_CASE("a failed write stays pending and is retried after the interval") {
    SaveScheduler scheduler;
    scheduler.MarkChanged();
    REQUIRE(scheduler.Due(milliseconds{0}));
    scheduler.Retry(milliseconds{0});
    CHECK(scheduler.Pending());
    CHECK_FALSE(scheduler.Due(kSettingsSaveInterval - kPoll));
    CHECK(scheduler.Due(kSettingsSaveInterval));
}
