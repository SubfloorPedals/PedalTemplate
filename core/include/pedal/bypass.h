/*
 *  bypass.h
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

// True bypass switching (design D12, true-bypass spec, tasks 17.3 to 17.6).
//
// BypassController keeps what the player wants (the target: engaged or
// bypassed) apart from what is allowed, and walks the relay, the DA7212 mute
// and the output ramp through the click-free sequences without blocking:
//
//   engage:  relay on (codec muted, output silent), wait the relay operate
//            time plus 5 ms, unmute the codec, fade in over 5 ms
//   bypass:  fade out over 5 ms, wait until the silence left the DAC, mute
//            the codec, relay off
//
// Engaging is blocked while the audio path is missing (codec, I2S stream or
// effect failed at startup, or core 1 stopped completing blocks), after a
// codec mute failed, and during a firmware update. A block keeps the target:
// when it lifts, the pedal returns to the state the player chose. A
// footswitch press while blocked is ignored.
//
// Core 0 (main loop). No allocation.

#pragma once

#include <pedal/audio_config.h>
#include <pedal/output_ramp.h>
#include <pedal/settings.h>

#include <chrono>
#include <cstdint>
#include <optional>

namespace pedal {

// Relay operate time: TQ2-5V at most 4 ms, G6K-2F-Y (5 V) at most 3 ms.
inline constexpr std::chrono::milliseconds kRelayOperateTime{4};

// Waited after the operate time, for contact bounce (D12).
inline constexpr std::chrono::milliseconds kRelaySettleMargin{5};

// From a new ramp direction to the last affected sample leaving the DAC: up
// to one block until core 1 starts the next one, plus the write queue.
inline constexpr std::chrono::milliseconds kOutputLatency{
    (((kQueueBlocks + 1) * kBlockFrames * kMillisecondsPerSecond) + kSampleRateHz - 1) /
    kSampleRateHz};

// Without a completed block for this long, the audio path counts as stalled.
inline constexpr std::chrono::milliseconds kAudioStallTime{20};

// The bypass state after power-on (task 17.6).
[[nodiscard]] constexpr bool PowerOnEngaged(const BypassSettings& settings) noexcept {
    switch (settings.powerOn) {
        case BypassPowerOn::Bypassed:
            return false;
        case BypassPowerOn::Engaged:
            return true;
        case BypassPowerOn::Last:
            break;
    }
    return settings.engaged;
}

// Under "last state", each toggle goes into the settings, which the deferred
// writer saves (task 17.6); the other modes never write it.
[[nodiscard]] constexpr bool SavesBypassToggles(const BypassSettings& settings) noexcept {
    return settings.powerOn == BypassPowerOn::Last;
}

// What the controller switches: the relay GPIO, the DA7212 output mute and
// the output ramp on core 1.
class IBypassOutputs {
public:
    IBypassOutputs() = default;
    IBypassOutputs(const IBypassOutputs&) = delete;
    IBypassOutputs& operator=(const IBypassOutputs&) = delete;
    IBypassOutputs(IBypassOutputs&&) = delete;
    IBypassOutputs& operator=(IBypassOutputs&&) = delete;

    virtual void SetRelayEnergized(bool energized) noexcept = 0;
    // False when the codec did not take it (I2C failure).
    [[nodiscard]] virtual bool SetCodecMuted(bool muted) noexcept = 0;
    virtual void SetOutputRamp(bool up) noexcept = 0;

protected:
    ~IBypassOutputs() = default;
};

enum class BypassPhase : std::uint8_t {
    Bypassed,     // relay off, codec muted, output silent
    Settling,     // relay on, waiting for its contacts
    RampingUp,    // codec unmuted, fading in
    Engaged,      // signal through the Codec Zero
    RampingDown,  // fading out, relay still on
};

// What a Poll finished, for the log.
enum class BypassEvent : std::uint8_t {
    None,
    Engaged,     // the fade-in completed
    Bypassed,    // the relay dropped
    CodecFault,  // the codec mute failed; engaging stays blocked
};

// Watches core 1's block counter: the audio path is alive while it advances.
class AudioActivity {
public:
    // blocks: completed blocks so far. True while a block completed within
    // kAudioStallTime.
    [[nodiscard]] bool Update(std::uint64_t blocks, std::chrono::milliseconds now) noexcept;

private:
    std::optional<std::uint64_t> m_blocks;
    std::chrono::milliseconds m_advanced{0};
};

class BypassController {
public:
    // Whether the audio path exists and runs. Starts without one.
    void SetAudioPath(bool available) noexcept { m_audioPath = available; }

    // A firmware update forces bypass; its end restores the target (task 17.5).
    void BeginUpdate() noexcept { m_updating = true; }
    void EndUpdate() noexcept { m_updating = false; }

    // Sets the target, also while blocked (power-on state).
    void Request(bool engaged) noexcept { m_target = engaged; }

    // Footswitch press: flips the target. False, with the target unchanged,
    // while engaging is blocked.
    [[nodiscard]] bool Toggle() noexcept;

    // Advances the switching sequence. Call it often (every millisecond or
    // so); a late call only lengthens a wait.
    [[nodiscard]] BypassEvent Poll(std::chrono::milliseconds now, IBypassOutputs& outputs) noexcept;

    [[nodiscard]] bool Target() const noexcept { return m_target; }
    [[nodiscard]] bool Updating() const noexcept { return m_updating; }
    [[nodiscard]] bool AudioFault() const noexcept { return !m_audioPath || m_codecFault; }
    [[nodiscard]] bool Blocked() const noexcept { return AudioFault() || m_updating; }
    // The pedal is engaged or about to be.
    [[nodiscard]] bool Engaging() const noexcept { return m_target && !Blocked(); }
    [[nodiscard]] BypassPhase Phase() const noexcept { return m_phase; }

private:
    void Enter(BypassPhase phase, std::chrono::milliseconds deadline) noexcept;
    [[nodiscard]] BypassEvent DropRelay(IBypassOutputs& outputs) noexcept;

    bool m_target = false;
    bool m_audioPath = false;
    bool m_updating = false;
    bool m_codecFault = false;
    BypassPhase m_phase = BypassPhase::Bypassed;
    std::chrono::milliseconds m_deadline{0};
};

}  // namespace pedal
