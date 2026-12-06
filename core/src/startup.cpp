/*
 *  startup.cpp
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

#include <pedal/startup.h>

namespace pedal {

const char* StepName(StartupStep step) noexcept {
    switch (step) {
        case StartupStep::RelayBypass:
            return "relay";
        case StartupStep::Watchdog:
            return "watchdog";
        case StartupStep::Storage:
            return "storage";
        case StartupStep::SettingsLoad:
            return "settings";
        case StartupStep::EffectSetup:
            return "effect setup";
        case StartupStep::Codec:
            return "codec";
        case StartupStep::AudioStream:
            return "audio stream";
        case StartupStep::Controls:
            return "controls";
        case StartupStep::Display:
            return "display";
        case StartupStep::EffectInit:
            return "effect init";
        case StartupStep::AudioStart:
            return "audio start";
        case StartupStep::UsbLink:
            return "usb link";
        case StartupStep::BypassRestore:
            return "bypass restore";
    }
    return "?";  // not reached: every enumerator is handled above
}

const char* OutcomeName(StepOutcome outcome) noexcept {
    switch (outcome) {
        case StepOutcome::Done:
            return "done";
        case StepOutcome::NotNeeded:
            return "not needed";
        case StepOutcome::Failed:
            return "failed";
        case StepOutcome::Skipped:
            return "skipped";
    }
    return "?";  // not reached: every enumerator is handled above
}

namespace {

StepOutcome ToOutcome(StepResult result) {
    switch (result) {
        case StepResult::Done:
            return StepOutcome::Done;
        case StepResult::NotNeeded:
            return StepOutcome::NotNeeded;
        case StepResult::Failed:
            return StepOutcome::Failed;
    }
    return StepOutcome::Failed;  // not reached: every enumerator is handled above
}

}  // namespace

StartupReport RunStartup(IStartupSteps& steps) {
    StartupReport report;
    for (const StartupRule& rule : kStartupRules) {
        StepOutcome outcome = StepOutcome::Skipped;
        const bool runnable =
            !report.halted && (!rule.needs.has_value() || report.capabilities.Has(*rule.needs));
        if (runnable) {
            outcome = ToOutcome(steps.RunStep(rule.step, report.capabilities));
        }
        const bool succeeded = outcome == StepOutcome::Done || outcome == StepOutcome::NotNeeded;
        if (!succeeded && rule.provides.has_value()) {
            report.capabilities.Remove(*rule.provides);
        }
        if (outcome == StepOutcome::Failed && rule.haltOnFailure) {
            report.halted = true;
        }
        report.outcomes.at(static_cast<std::size_t>(rule.step)) = outcome;
        steps.Completed(rule.step, outcome);
    }
    if (report.halted) {
        report.capabilities = Capabilities{};
    }
    return report;
}

}  // namespace pedal
