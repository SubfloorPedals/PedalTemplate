/*
 *  test_startup.cpp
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
#include <pedal/startup.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

using pedal::Capabilities;
using pedal::Capability;
using pedal::kStartupStepCount;
using pedal::OutcomeName;
using pedal::RunStartup;
using pedal::StartupReport;
using pedal::StartupStep;
using pedal::StepName;
using pedal::StepOutcome;
using pedal::StepResult;

namespace {

// Spec order (framework-startup, "Initialization order"), after Circle's core
// services, with the effect setup and the bypass restore from design D6.
constexpr std::array<StartupStep, kStartupStepCount> kSpecOrder{
    StartupStep::RelayBypass,   StartupStep::Watchdog,    StartupStep::Storage,
    StartupStep::SettingsLoad,  StartupStep::EffectSetup, StartupStep::Codec,
    StartupStep::AudioStream,   StartupStep::Controls,    StartupStep::Display,
    StartupStep::EffectInit,    StartupStep::AudioStart,  StartupStep::UsbLink,
    StartupStep::BypassRestore,
};

// Steps answer as programmed (Done by default) and record what they saw.
class FakeSteps final : public pedal::IStartupSteps {
public:
    std::map<StartupStep, StepResult> results;
    std::vector<StartupStep> ran;
    std::vector<std::pair<StartupStep, StepOutcome>> completed;
    std::map<StartupStep, Capabilities> seen;

    StepResult RunStep(StartupStep step, Capabilities available) override {
        ran.push_back(step);
        seen[step] = available;
        const auto found = results.find(step);
        return found == results.end() ? StepResult::Done : found->second;
    }

    void Completed(StartupStep step, StepOutcome outcome) override {
        completed.emplace_back(step, outcome);
    }

    [[nodiscard]] bool Ran(StartupStep step) const {
        return std::ranges::find(ran, step) != ran.end();
    }
};

}  // namespace

TEST_CASE("startup runs every step in the spec's order") {
    FakeSteps steps;
    const StartupReport report = RunStartup(steps);
    CHECK(std::ranges::equal(steps.ran, kSpecOrder));
    CHECK_FALSE(report.halted);
    CHECK_FALSE(report.Degraded());
    CHECK(report.capabilities == Capabilities::All());
    for (const StartupStep step : kSpecOrder) {
        CHECK(report.Outcome(step) == StepOutcome::Done);
    }
}

TEST_CASE("every step is reported as completed, in order, with its outcome") {
    FakeSteps steps;
    steps.results[StartupStep::Codec] = StepResult::Failed;
    steps.results[StartupStep::Display] = StepResult::NotNeeded;
    const StartupReport report = RunStartup(steps);
    REQUIRE(steps.completed.size() == kStartupStepCount);
    for (std::size_t i = 0; i < kStartupStepCount; ++i) {
        CHECK(steps.completed.at(i).first == kSpecOrder.at(i));
        CHECK(steps.completed.at(i).second == report.Outcome(kSpecOrder.at(i)));
    }
}

TEST_CASE("a codec failure keeps bypass, starts no audio and still starts USB") {
    FakeSteps steps;
    steps.results[StartupStep::Codec] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);

    CHECK(report.Outcome(StartupStep::Codec) == StepOutcome::Failed);
    for (const StartupStep step : {StartupStep::AudioStream, StartupStep::EffectInit,
                                   StartupStep::AudioStart, StartupStep::BypassRestore}) {
        CAPTURE(StepName(step));
        CHECK_FALSE(steps.Ran(step));
        CHECK(report.Outcome(step) == StepOutcome::Skipped);
    }
    for (const StartupStep step :
         {StartupStep::Controls, StartupStep::Display, StartupStep::UsbLink}) {
        CAPTURE(StepName(step));
        CHECK(report.Outcome(step) == StepOutcome::Done);
    }
    CHECK(report.Degraded());
    CHECK_FALSE(report.halted);
    CHECK_FALSE(report.capabilities.Has(Capability::AudioPath));
    CHECK(report.capabilities.Has(Capability::UsbLink));
    CHECK(report.capabilities.Has(Capability::Storage));
}

TEST_CASE("an I2S stream failure is the degraded path as well") {
    FakeSteps steps;
    steps.results[StartupStep::AudioStream] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);
    CHECK(report.Degraded());
    CHECK_FALSE(steps.Ran(StartupStep::EffectInit));
    CHECK_FALSE(steps.Ran(StartupStep::AudioStart));
    CHECK(steps.Ran(StartupStep::UsbLink));
}

TEST_CASE("a failed effect init never starts the audio loop") {
    FakeSteps steps;
    steps.results[StartupStep::EffectInit] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);
    CHECK_FALSE(steps.Ran(StartupStep::AudioStart));
    CHECK(report.Degraded());
}

TEST_CASE("without the SD card the settings step still runs and sees no storage") {
    FakeSteps steps;
    steps.results[StartupStep::Storage] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);
    REQUIRE(steps.Ran(StartupStep::SettingsLoad));
    CHECK_FALSE(steps.seen.at(StartupStep::SettingsLoad).Has(Capability::Storage));
    CHECK_FALSE(report.capabilities.Has(Capability::Storage));
    CHECK_FALSE(report.Degraded());  // audio still runs, on default settings
}

TEST_CASE("a relay failure halts the sequence") {
    FakeSteps steps;
    steps.results[StartupStep::RelayBypass] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);
    CHECK(report.halted);
    CHECK_FALSE(report.Degraded());
    CHECK(steps.ran.size() == 1);
    CHECK(steps.completed.size() == kStartupStepCount);
    for (std::size_t i = 1; i < kStartupStepCount; ++i) {
        CHECK(report.Outcome(kSpecOrder.at(i)) == StepOutcome::Skipped);
    }
    CHECK(report.capabilities == Capabilities{});
}

TEST_CASE("a USB failure leaves the audio path running") {
    FakeSteps steps;
    steps.results[StartupStep::UsbLink] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);
    CHECK_FALSE(report.capabilities.Has(Capability::UsbLink));
    CHECK(report.capabilities.Has(Capability::AudioPath));
    CHECK(steps.Ran(StartupStep::BypassRestore));
}

TEST_CASE("a step with nothing to do counts as success") {
    FakeSteps steps;
    steps.results[StartupStep::Codec] = StepResult::NotNeeded;
    const StartupReport report = RunStartup(steps);
    CHECK(report.Outcome(StartupStep::Codec) == StepOutcome::NotNeeded);
    CHECK(report.capabilities.Has(Capability::AudioPath));
}

TEST_CASE("failures of steps without a capability are logged but change nothing") {
    FakeSteps steps;
    steps.results[StartupStep::Watchdog] = StepResult::Failed;
    steps.results[StartupStep::Controls] = StepResult::Failed;
    steps.results[StartupStep::BypassRestore] = StepResult::Failed;
    const StartupReport report = RunStartup(steps);
    CHECK(report.capabilities == Capabilities::All());
    CHECK(std::ranges::equal(steps.ran, kSpecOrder));
}

TEST_CASE("steps and outcomes have names for the log") {
    for (const StartupStep step : kSpecOrder) {
        CHECK_FALSE(std::string_view(StepName(step)).empty());
        CHECK(std::string_view(StepName(step)) != "?");
    }
    for (const StepOutcome outcome :
         {StepOutcome::Done, StepOutcome::NotNeeded, StepOutcome::Failed, StepOutcome::Skipped}) {
        CHECK(std::string_view(OutcomeName(outcome)) != "?");
    }
}

TEST_CASE("capabilities can be removed one by one") {
    Capabilities capabilities = Capabilities::All();
    capabilities.Remove(Capability::AudioPath);
    CHECK(capabilities.Has(Capability::Storage));
    CHECK_FALSE(capabilities.Has(Capability::AudioPath));
    CHECK(capabilities.Has(Capability::UsbLink));
    capabilities.Remove(Capability::AudioPath);  // idempotent
    capabilities.Remove(Capability::Storage);
    capabilities.Remove(Capability::UsbLink);
    CHECK(capabilities == Capabilities{});
}
