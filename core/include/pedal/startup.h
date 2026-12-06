/*
 *  startup.h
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

// Framework startup sequence (framework-startup spec, design D6): the steps
// after Circle's core services, in their fixed order, and what a failed step
// costs. The framework runs each step through IStartupSteps; this file
// decides which steps run and what the pedal can still do afterwards.
//
// Failure handling, per step (kStartupRules):
//   - A step may provide a capability (SD card, audio path, USB link). When it
//     fails, the capability is gone for the rest of the boot.
//   - A step may require a capability; without it, the step is skipped.
//   - Only the relay step halts the sequence: without a defined relay level
//     nothing else is safe to start.
// A failed codec therefore keeps the pedal in bypass and never starts audio
// processing, but USB still starts, so the host can read the log and update
// the firmware (the degraded path).
//
// No allocation; core 0.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace pedal {

enum class StartupStep : std::uint8_t {
    RelayBypass,    // relay GPIO from the effect's kHardware, driven low
    Watchdog,       // watchdog armed and serviced from here on
    Storage,        // SD card, file system on partition 4
    SettingsLoad,   // settings from partition 4, or defaults
    EffectSetup,    // construct the effect, hand it its settings
    Codec,          // I2C, DA7212 configuration
    AudioStream,    // I2S stream
    Controls,       // switches, encoders, potentiometers
    Display,        // optional display
    EffectInit,     // Effect::Init
    AudioStart,     // audio loop on core 1
    UsbLink,        // USB gadget link
    BypassRestore,  // power-on bypass state, with the mute ramp
};

inline constexpr std::size_t kStartupStepCount = 13;

// What the pedal can do after startup.
enum class Capability : std::uint8_t {
    Storage,    // partition 4 is mounted: settings and logs can be saved
    AudioPath,  // the effect processes audio; the footswitch may engage it
    UsbLink,    // the host link runs
};

class Capabilities {
public:
    [[nodiscard]] static constexpr Capabilities All() noexcept {
        Capabilities all;
        all.m_bits = kAllBits;
        return all;
    }

    [[nodiscard]] constexpr bool Has(Capability capability) const noexcept {
        return (m_bits & Bit(capability)) != 0;
    }

    constexpr void Remove(Capability capability) noexcept {
        m_bits = static_cast<std::uint8_t>(m_bits & ~Bit(capability));
    }

    friend constexpr bool operator==(Capabilities, Capabilities) = default;

private:
    static constexpr std::uint8_t kAllBits = 0b111;

    [[nodiscard]] static constexpr std::uint8_t Bit(Capability capability) noexcept {
        return static_cast<std::uint8_t>(1U << static_cast<unsigned>(capability));
    }

    std::uint8_t m_bits = 0;
};

struct StartupRule {
    StartupStep step = StartupStep::RelayBypass;
    std::optional<Capability> needs;     // skipped without it
    std::optional<Capability> provides;  // lost when the step fails or is skipped
    bool haltOnFailure = false;
};

inline constexpr std::array<StartupRule, kStartupStepCount> kStartupRules{{
    {.step = StartupStep::RelayBypass, .needs = {}, .provides = {}, .haltOnFailure = true},
    {.step = StartupStep::Watchdog, .needs = {}, .provides = {}, .haltOnFailure = false},
    {.step = StartupStep::Storage,
     .needs = {},
     .provides = Capability::Storage,
     .haltOnFailure = false},
    // Falls back to default settings without the SD card.
    {.step = StartupStep::SettingsLoad, .needs = {}, .provides = {}, .haltOnFailure = false},
    {.step = StartupStep::EffectSetup,
     .needs = {},
     .provides = Capability::AudioPath,
     .haltOnFailure = false},
    {.step = StartupStep::Codec,
     .needs = {},
     .provides = Capability::AudioPath,
     .haltOnFailure = false},
    {.step = StartupStep::AudioStream,
     .needs = Capability::AudioPath,
     .provides = Capability::AudioPath,
     .haltOnFailure = false},
    {.step = StartupStep::Controls, .needs = {}, .provides = {}, .haltOnFailure = false},
    {.step = StartupStep::Display, .needs = {}, .provides = {}, .haltOnFailure = false},
    {.step = StartupStep::EffectInit,
     .needs = Capability::AudioPath,
     .provides = Capability::AudioPath,
     .haltOnFailure = false},
    {.step = StartupStep::AudioStart,
     .needs = Capability::AudioPath,
     .provides = Capability::AudioPath,
     .haltOnFailure = false},
    {.step = StartupStep::UsbLink,
     .needs = {},
     .provides = Capability::UsbLink,
     .haltOnFailure = false},
    {.step = StartupStep::BypassRestore,
     .needs = Capability::AudioPath,
     .provides = {},
     .haltOnFailure = false},
}};

// The rules are indexed by step: the table must follow the enum order.
[[nodiscard]] consteval bool StartupRulesInStepOrder() {
    for (std::size_t i = 0; i < kStartupRules.size(); ++i) {
        if (static_cast<std::size_t>(kStartupRules.at(i).step) != i) {
            return false;
        }
    }
    return true;
}
static_assert(StartupRulesInStepOrder(), "kStartupRules must list every step in enum order");

// What a step reports.
enum class StepResult : std::uint8_t {
    Done,       // carried out
    NotNeeded,  // nothing to do in this build (no display declared, ...)
    Failed,     // the framework has logged why
};

// What happened to a step in the sequence.
enum class StepOutcome : std::uint8_t {
    Done,
    NotNeeded,
    Failed,
    Skipped,  // not run: a required capability was missing, or the sequence halted
};

// Names for the log, null-terminated for printf-style loggers such as Circle's.
[[nodiscard]] const char* StepName(StartupStep step) noexcept;
[[nodiscard]] const char* OutcomeName(StepOutcome outcome) noexcept;

// The framework's side of the sequence.
class IStartupSteps {
public:
    IStartupSteps() = default;
    IStartupSteps(const IStartupSteps&) = delete;
    IStartupSteps& operator=(const IStartupSteps&) = delete;
    IStartupSteps(IStartupSteps&&) = delete;
    IStartupSteps& operator=(IStartupSteps&&) = delete;

    // Carries out one step. available: the capabilities left so far (the
    // settings step, for one, falls back to defaults without Storage).
    virtual StepResult RunStep(StartupStep step, Capabilities available) = 0;

    // Called after every step, also a skipped one, in sequence order: log the
    // outcome, re-arm the watchdog.
    virtual void Completed(StartupStep step, StepOutcome outcome) = 0;

protected:
    ~IStartupSteps() = default;
};

struct StartupReport {
    std::array<StepOutcome, kStartupStepCount> outcomes{};
    Capabilities capabilities = Capabilities::All();
    bool halted = false;

    [[nodiscard]] StepOutcome Outcome(StartupStep step) const noexcept {
        return outcomes.at(static_cast<std::size_t>(step));
    }

    // Running, but without audio processing: the pedal stays in bypass.
    [[nodiscard]] bool Degraded() const noexcept {
        return !halted && !capabilities.Has(Capability::AudioPath);
    }
};

// Runs every step in order and applies kStartupRules.
[[nodiscard]] StartupReport RunStartup(IStartupSteps& steps);

}  // namespace pedal
