/*
 *  trial_monitor.cpp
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

#include <pedal/trial_monitor.h>

namespace pedal {

const char* TrialFaultName(TrialFault fault) noexcept {
    switch (fault) {
        case TrialFault::None:
            return "none";
        case TrialFault::NoAudio:
            return "the audio path did not start";
        case TrialFault::AudioLost:
            return "the audio path stopped";
    }
    return "?";
}

void TrialMonitor::Start(std::chrono::milliseconds now) noexcept {
    m_state = State::Waiting;
    m_fault = TrialFault::None;
    m_started = now;
    m_healthySince.reset();
    m_nextConfirm = now;
}

TrialEvent TrialMonitor::Poll(std::chrono::milliseconds now, bool healthy) noexcept {
    if (m_state != State::Waiting) {
        return TrialEvent::None;
    }
    if (!healthy) {
        if (m_healthySince.has_value()) {
            return Fail(TrialFault::AudioLost);
        }
        if (now - m_started >= kTrialAudioStartDeadline) {
            return Fail(TrialFault::NoAudio);
        }
        return TrialEvent::None;
    }
    if (!m_healthySince.has_value()) {
        m_healthySince = now;
    }
    if (now - *m_healthySince < kTrialHealthyTime || now < m_nextConfirm) {
        return TrialEvent::None;
    }
    // Not again before the retry interval, should the caller not answer.
    m_nextConfirm = now + kTrialConfirmRetryInterval;
    return TrialEvent::Confirm;
}

void TrialMonitor::Confirmed() noexcept {
    if (m_state == State::Waiting) {
        m_state = State::Confirmed;
    }
}

void TrialMonitor::ConfirmFailed(std::chrono::milliseconds now) noexcept {
    m_nextConfirm = now + kTrialConfirmRetryInterval;
}

TrialEvent TrialMonitor::Fail(TrialFault fault) noexcept {
    m_state = State::Failed;
    m_fault = fault;
    return TrialEvent::Failed;
}

}  // namespace pedal
