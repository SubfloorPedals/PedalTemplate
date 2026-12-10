/*
 *  test_trial_monitor.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-08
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
#include <pedal/trial_monitor.h>

#include <doctest/doctest.h>

#include <chrono>
#include <string_view>

using pedal::TrialEvent;
using pedal::TrialFault;
using pedal::TrialMonitor;
using std::chrono::milliseconds;

namespace {

constexpr milliseconds kStart{1000};
constexpr milliseconds kTick{10};
constexpr milliseconds kAudioUp{200};

// Polls healthy every tick from `from` until `until` (exclusive); returns the
// first event other than None, and when it came.
struct Seen {
    TrialEvent event = TrialEvent::None;
    milliseconds at{0};
};

Seen RunHealthy(TrialMonitor& trial, milliseconds from, milliseconds until) {
    for (milliseconds now = from; now < until; now += kTick) {
        if (const TrialEvent event = trial.Poll(now, true); event != TrialEvent::None) {
            return Seen{.event = event, .at = now};
        }
    }
    return Seen{};
}

}  // namespace

TEST_CASE("without a trial the monitor does nothing and the watchdog is fed") {
    TrialMonitor trial;
    CHECK(trial.Poll(kStart, false) == TrialEvent::None);
    CHECK(trial.Poll(kStart + pedal::kTrialHealthyTime * 2, true) == TrialEvent::None);
    CHECK_FALSE(trial.Pending());
    CHECK(trial.MayFeedWatchdog());
}

TEST_CASE("the trial confirms after 10 s of fault-free audio") {
    TrialMonitor trial;
    trial.Start(kStart);
    CHECK(trial.Pending());
    // The audio path comes up a little after startup.
    CHECK(trial.Poll(kStart, false) == TrialEvent::None);
    const milliseconds healthyFrom = kStart + kAudioUp;
    const Seen seen = RunHealthy(trial, healthyFrom, healthyFrom + pedal::kTrialHealthyTime * 2);
    CHECK(seen.event == TrialEvent::Confirm);
    CHECK(seen.at == healthyFrom + pedal::kTrialHealthyTime);
    trial.Confirmed();
    CHECK_FALSE(trial.Pending());
    CHECK(trial.MayFeedWatchdog());
    // Nothing more, whatever happens.
    CHECK(trial.Poll(seen.at + kTick, false) == TrialEvent::None);
    CHECK(trial.MayFeedWatchdog());
}

TEST_CASE("a confirmation that could not be written is retried") {
    TrialMonitor trial;
    trial.Start(kStart);
    const Seen first = RunHealthy(trial, kStart, kStart + pedal::kTrialHealthyTime * 2);
    REQUIRE(first.event == TrialEvent::Confirm);
    trial.ConfirmFailed(first.at);
    const Seen retry = RunHealthy(trial, first.at + kTick, first.at + pedal::kTrialHealthyTime);
    CHECK(retry.event == TrialEvent::Confirm);
    CHECK(retry.at == first.at + pedal::kTrialConfirmRetryInterval);
    CHECK(trial.Pending());
}

TEST_CASE("an unanswered confirm is not repeated before the retry interval") {
    TrialMonitor trial;
    trial.Start(kStart);
    const Seen first = RunHealthy(trial, kStart, kStart + pedal::kTrialHealthyTime * 2);
    REQUIRE(first.event == TrialEvent::Confirm);
    CHECK(trial.Poll(first.at + kTick, true) == TrialEvent::None);
    CHECK(trial.Poll(first.at + pedal::kTrialConfirmRetryInterval, true) == TrialEvent::Confirm);
}

TEST_CASE("audio that stops during the trial fails it") {
    TrialMonitor trial;
    trial.Start(kStart);
    const Seen seen = RunHealthy(trial, kStart, kStart + pedal::kTrialHealthyTime / 2);
    REQUIRE(seen.event == TrialEvent::None);
    CHECK(trial.Poll(kStart + pedal::kTrialHealthyTime / 2, false) == TrialEvent::Failed);
    CHECK(trial.Fault() == TrialFault::AudioLost);
    CHECK_FALSE(trial.MayFeedWatchdog());
    CHECK(trial.Pending());
    // Reported once; healthy audio afterwards changes nothing.
    CHECK(trial.Poll(kStart + pedal::kTrialHealthyTime, true) == TrialEvent::None);
    CHECK_FALSE(trial.MayFeedWatchdog());
}

TEST_CASE("audio that never starts fails the trial after the start deadline") {
    TrialMonitor trial;
    trial.Start(kStart);
    CHECK(trial.Poll(kStart + pedal::kTrialAudioStartDeadline - kTick, false) == TrialEvent::None);
    CHECK(trial.MayFeedWatchdog());
    CHECK(trial.Poll(kStart + pedal::kTrialAudioStartDeadline, false) == TrialEvent::Failed);
    CHECK(trial.Fault() == TrialFault::NoAudio);
    CHECK_FALSE(trial.MayFeedWatchdog());
}

TEST_CASE("trial faults are named for the log") {
    CHECK(std::string_view{pedal::TrialFaultName(TrialFault::None)} == "none");
    CHECK(std::string_view{pedal::TrialFaultName(TrialFault::NoAudio)} ==
          "the audio path did not start");
    CHECK(std::string_view{pedal::TrialFaultName(TrialFault::AudioLost)} ==
          "the audio path stopped");
}
