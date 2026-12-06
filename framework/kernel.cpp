/*
 *  kernel.cpp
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

#include "kernel.h"

#include <circle/memory.h>
#include <circle/synchronize.h>
#include <pedal/effect_registration.h>

#include <chrono>

using pedal::Capabilities;
using pedal::Capability;
using pedal::StartupStep;
using pedal::StepOutcome;
using pedal::StepResult;

namespace {

constexpr const char* kFrom = "pedal";
constexpr unsigned kBaudRate = 115200;

std::chrono::milliseconds Now() {
    // CTimer's clock runs at 1 MHz.
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::microseconds{CTimer::GetClockTicks64()});
}

}  // namespace

CKernel::CKernel()
    : m_Serial(&m_Interrupt),
      m_Timer(&m_Interrupt),
      m_RamLog(&m_Serial),
      m_Logger(m_Options.GetLogLevel(), &m_Timer),
      m_Cores(CMemorySystem::Get()) {}

bool CKernel::Initialize() {
    if (!InitializeCircle()) {
        return false;
    }
    m_Startup = pedal::RunStartup(*this);
    LogSummary();
    m_AudioRunning = m_Startup.Outcome(StartupStep::AudioStart) == StepOutcome::Done;
    return !m_Startup.halted;
}

bool CKernel::InitializeCircle() {
    // The interrupt system first: the UART and the timer attach to it. The
    // log always goes to the RAM log and the UART, whatever cmdline.txt says.
    if (!m_Interrupt.Initialize() || !m_Serial.Initialize(kBaudRate) ||
        !m_Logger.Initialize(&m_RamLog) || !m_Timer.Initialize()) {
        return false;
    }
    m_Logger.Write(kFrom, LogNotice, "PedalTemplate app starting");
    // Cores 1 to 3 start now; core 1 waits for the audio start.
    if (!m_Cores.Initialize()) {
        m_Logger.Write(kFrom, LogError, "secondary cores did not start");
        return false;
    }
    return true;
}

void CKernel::Run() {
    for (;;) {
        m_Watchdog.Service(Now(), m_Cores.AudioBlocks(), m_AudioRunning);
        // To come: USB link, settings writer, log writer, update session.
        WaitForInterrupt();  // the 100 Hz timer tick wakes the loop at the latest
    }
}

StepResult CKernel::RunStep(StartupStep step, Capabilities available) {
    static_cast<void>(available);  // used by the settings step (task group 13)
    switch (step) {
        case StartupStep::RelayBypass:
            // First of all: the relay pin of the registered effect, without
            // constructing the effect (design D8).
            if (!m_Relay.Configure(pedal::kRegisteredEffect.hardware->relay)) {
                m_Logger.Write(kFrom, LogError, "relay GPIO %u is not in BCM 9..27",
                               pedal::kRegisteredEffect.hardware->relay.number);
                return StepResult::Failed;
            }
            return StepResult::Done;
        case StartupStep::Watchdog:
            m_Watchdog.StartForStartup();
            return StepResult::Done;
        case StartupStep::Display:
            // pedal::Hardware has no display yet (task group 21).
            return StepResult::NotNeeded;
        case StartupStep::Storage:        // task group 13
        case StartupStep::SettingsLoad:   // task group 13
        case StartupStep::EffectSetup:    // task group 15
        case StartupStep::Codec:          // task group 14
        case StartupStep::AudioStream:    // task group 14
        case StartupStep::Controls:       // task groups 16, 17
        case StartupStep::EffectInit:     // task group 15
        case StartupStep::AudioStart:     // task group 14
        case StartupStep::UsbLink:        // task group 18
        case StartupStep::BypassRestore:  // task group 17
            return NotImplemented(step);
    }
    return StepResult::Failed;  // not reached: every enumerator is handled above
}

StepResult CKernel::NotImplemented(StartupStep step) {
    m_Logger.Write(kFrom, LogWarning, "startup: %s: not implemented yet", pedal::StepName(step));
    return StepResult::Failed;
}

void CKernel::Completed(StartupStep step, StepOutcome outcome) {
    TLogSeverity severity = LogNotice;
    if (outcome == StepOutcome::Failed) {
        severity = LogError;
    } else if (outcome == StepOutcome::Skipped) {
        severity = LogWarning;
    }
    m_Logger.Write(kFrom, severity, "startup: %s: %s", pedal::StepName(step),
                   pedal::OutcomeName(outcome));
    m_Watchdog.ServiceStartup();
}

void CKernel::LogSummary() {
    if (m_Startup.halted) {
        m_Logger.Write(kFrom, LogError, "startup halted; the relay stays in bypass");
        return;
    }
    if (!m_Startup.capabilities.Has(Capability::Storage)) {
        m_Logger.Write(kFrom, LogWarning, "no SD card storage: settings and log are not saved");
    }
    if (!m_Startup.capabilities.Has(Capability::UsbLink)) {
        m_Logger.Write(kFrom, LogWarning, "no USB link");
    }
    if (m_Startup.Degraded()) {
        m_Logger.Write(kFrom, LogWarning, "degraded: no audio path, the pedal stays in bypass");
    } else {
        m_Logger.Write(kFrom, LogNotice, "startup complete");
    }
}
