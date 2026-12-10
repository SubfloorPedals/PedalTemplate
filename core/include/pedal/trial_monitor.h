/*
 *  trial_monitor.h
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

// Trial confirmation of new firmware (design D5, firmware-update spec
// "Reboot and trial confirmation", task 20.7). Firmware that boots with the
// boot state's trial flag set runs under the Trial write policy and confirms
// itself once startup has completed and the audio path has run for
// kTrialHealthyTime without a fault. The framework then writes the
// confirmed record (pedal::BuildTrialConfirmed) and returns to Normal.
//
// A fault ends the trial for this boot: the audio path stops after it ran,
// or it never comes up within kTrialAudioStartDeadline (a degraded startup).
// From then on the framework no longer re-arms the watchdog, the watchdog
// resets the pedal and the bootloader counts the attempt; after the last one
// it rolls back to the previous slot.
//
// Pure logic; core 0's main loop calls it.

#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace pedal {

// Fault-free audio before the firmware confirms itself.
inline constexpr std::chrono::milliseconds kTrialHealthyTime{std::chrono::seconds{10}};

// The audio path must be up this long after startup; a degraded startup never is.
inline constexpr std::chrono::milliseconds kTrialAudioStartDeadline{std::chrono::seconds{5}};

// A confirmed record that could not be written is retried this often.
inline constexpr std::chrono::milliseconds kTrialConfirmRetryInterval{std::chrono::seconds{1}};

enum class TrialEvent : std::uint8_t {
    None,
    Confirm,  // write the confirmed record now, then report Confirmed() or ConfirmFailed()
    Failed,   // the trial failed: stop re-arming the watchdog (reported once)
};

enum class TrialFault : std::uint8_t {
    None,
    NoAudio,    // the audio path did not come up within kTrialAudioStartDeadline
    AudioLost,  // the audio path stopped after it ran
};

[[nodiscard]] const char* TrialFaultName(TrialFault fault) noexcept;

class TrialMonitor {
public:
    // At the end of startup, when the boot state's trial flag is set.
    // now: monotonic time since boot.
    void Start(std::chrono::milliseconds now) noexcept;

    // Main loop. healthy: the audio path runs (core 1 completes blocks) and
    // the codec has no fault.
    [[nodiscard]] TrialEvent Poll(std::chrono::milliseconds now, bool healthy) noexcept;

    // The confirmed record is on the card.
    void Confirmed() noexcept;
    // Writing it failed: Poll asks again after kTrialConfirmRetryInterval.
    void ConfirmFailed(std::chrono::milliseconds now) noexcept;

    // On trial and not yet confirmed (also after a fault).
    [[nodiscard]] bool Pending() const noexcept {
        return m_state == State::Waiting || m_state == State::Failed;
    }
    [[nodiscard]] TrialFault Fault() const noexcept { return m_fault; }

    // False once the trial failed: the watchdog shall reset the pedal.
    [[nodiscard]] bool MayFeedWatchdog() const noexcept { return m_state != State::Failed; }

private:
    enum class State : std::uint8_t { Off, Waiting, Confirmed, Failed };

    [[nodiscard]] TrialEvent Fail(TrialFault fault) noexcept;

    State m_state = State::Off;
    TrialFault m_fault = TrialFault::None;
    std::chrono::milliseconds m_started{0};
    std::optional<std::chrono::milliseconds> m_healthySince;
    std::chrono::milliseconds m_nextConfirm{0};
};

}  // namespace pedal
