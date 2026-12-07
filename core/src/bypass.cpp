/*
 *  bypass.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-07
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

#include <pedal/bypass.h>

namespace pedal {

bool AudioActivity::Update(std::uint64_t blocks, std::chrono::milliseconds now) noexcept {
    if (!m_blocks || *m_blocks != blocks) {
        // The first look only starts the clock: a block must complete after it.
        const bool first = !m_blocks.has_value();
        m_blocks = blocks;
        if (!first) {
            m_advanced = now;
            return true;
        }
        m_advanced = now - kAudioStallTime;
        return false;
    }
    return now - m_advanced < kAudioStallTime;
}

bool BypassController::Toggle() noexcept {
    if (Blocked()) {
        return false;
    }
    m_target = !m_target;
    return true;
}

void BypassController::Enter(BypassPhase phase, std::chrono::milliseconds deadline) noexcept {
    m_phase = phase;
    m_deadline = deadline;
}

BypassEvent BypassController::DropRelay(IBypassOutputs& outputs) noexcept {
    // The relay drops even when the mute failed: bypass is the safe side.
    const bool muted = outputs.SetCodecMuted(true);
    outputs.SetRelayEnergized(false);
    m_phase = BypassPhase::Bypassed;
    if (!muted) {
        m_codecFault = true;
        return BypassEvent::CodecFault;
    }
    return BypassEvent::Bypassed;
}

BypassEvent BypassController::Poll(std::chrono::milliseconds now,
                                   IBypassOutputs& outputs) noexcept {
    const bool engage = Engaging();
    switch (m_phase) {
        case BypassPhase::Bypassed:
            if (engage) {
                // The codec stays muted and the output silent until the
                // contacts settled.
                outputs.SetRelayEnergized(true);
                Enter(BypassPhase::Settling, now + kRelayOperateTime + kRelaySettleMargin);
            }
            return BypassEvent::None;

        case BypassPhase::Settling:
            if (!engage) {
                // Nothing was audible yet: the relay can drop at once.
                outputs.SetRelayEnergized(false);
                m_phase = BypassPhase::Bypassed;
                return BypassEvent::Bypassed;
            }
            if (now < m_deadline) {
                return BypassEvent::None;
            }
            if (!outputs.SetCodecMuted(false)) {
                m_codecFault = true;
                return DropRelay(outputs);
            }
            outputs.SetOutputRamp(true);
            Enter(BypassPhase::RampingUp, now + kOutputRampTime);
            return BypassEvent::None;

        case BypassPhase::RampingUp:
            if (!engage) {
                outputs.SetOutputRamp(false);
                Enter(BypassPhase::RampingDown, now + kOutputRampTime + kOutputLatency);
                return BypassEvent::None;
            }
            if (now < m_deadline) {
                return BypassEvent::None;
            }
            m_phase = BypassPhase::Engaged;
            return BypassEvent::Engaged;

        case BypassPhase::Engaged:
            if (!engage) {
                outputs.SetOutputRamp(false);
                Enter(BypassPhase::RampingDown, now + kOutputRampTime + kOutputLatency);
            }
            return BypassEvent::None;

        case BypassPhase::RampingDown:
            if (engage) {
                // Pressed again mid-fade: fade back in, the relay never moved.
                outputs.SetOutputRamp(true);
                Enter(BypassPhase::RampingUp, now + kOutputRampTime);
                return BypassEvent::None;
            }
            if (now < m_deadline) {
                return BypassEvent::None;
            }
            return DropRelay(outputs);
    }
    return BypassEvent::None;  // not reached: every phase is handled above
}

}  // namespace pedal
