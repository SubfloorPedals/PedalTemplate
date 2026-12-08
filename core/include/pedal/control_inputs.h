/*
 *  control_inputs.h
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

// Decoding the effect's controls (design D8, effect-api spec "Control value
// delivery", "Potentiometer reading"): switches and encoders from their
// contacts, potentiometers from MCP3008 readings, into ControlValues.
//
//   - SamplePins: switches (debounced, kSwitchDebounceTime) and encoders
//     (quadrature decoded, stepped and clamped to the range). Called every
//     kPinSamplePeriod from a timer interrupt on core 0, so a stalled main
//     loop (an SD write) loses no encoder transitions.
//   - SampleAdc: potentiometers through PotFilter and the pickup rule, every
//     kAdcSamplePeriod (200 Hz) from core 0's main loop.
//   - TakeChanges: which controls changed since the last call, for the
//     settings writer (main loop).
// The two samplers touch different controls; values and change bits are
// atomics. Neither allocates, locks or blocks.
//
// Start sets the stored values first: encoders and toggle switches continue
// from them, potentiometers hold them until the knob moves (pickup rule), and
// a level switch takes its contact's level. Start must run before the first
// sample and is not safe against a running sampler.

#pragma once

#include <pedal/control_values.h>
#include <pedal/debounce.h>
#include <pedal/hardware.h>
#include <pedal/potentiometer.h>
#include <pedal/quadrature.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <variant>

namespace pedal {

inline constexpr std::chrono::milliseconds kPinSamplePeriod{1};
inline constexpr std::chrono::milliseconds kAdcSamplePeriod{5};  // 200 Hz

// Reads the contacts of switches and encoders. Called from an interrupt.
class IControlPins {
public:
    IControlPins() = default;
    IControlPins(const IControlPins&) = delete;
    IControlPins& operator=(const IControlPins&) = delete;
    IControlPins(IControlPins&&) = delete;
    IControlPins& operator=(IControlPins&&) = delete;

    // True: the contact is closed (pulls the pin to ground).
    [[nodiscard]] virtual bool Closed(Gpio pin) noexcept = 0;

protected:
    ~IControlPins() = default;
};

// An analog-to-digital converter for potentiometers (task 16.3).
class IAdc {
public:
    IAdc() = default;
    IAdc(const IAdc&) = delete;
    IAdc& operator=(const IAdc&) = delete;
    IAdc(IAdc&&) = delete;
    IAdc& operator=(IAdc&&) = delete;

    // One single-ended reading, 0..kPotMaxRaw; nothing when the converter
    // does not answer.
    [[nodiscard]] virtual std::optional<std::uint16_t> Read(std::uint8_t channel) noexcept = 0;

protected:
    ~IAdc() = default;
};

using StoredControlValues = std::array<float, kMaxControls>;

class ControlInputs {
public:
    ControlInputs(const ControlList& controls, ControlValues& values) noexcept
        : m_pControls(&controls), m_pValues(&values) {}

    // Core 0, before sampling. stored: per control index (control_settings.h).
    void Start(const StoredControlValues& stored, IControlPins& pins,
               std::chrono::milliseconds now) noexcept;

    // Main loop, after Start: new values from the host (settings.put, later a
    // preset), per control index. Encoders and toggle switches continue from
    // them, potentiometers hold them until the knob moves (pickup rule), level
    // switches keep following their contact. Sets no change bits: the caller
    // records the values. Touches no decoder state of the interrupt; an
    // encoder step in the same millisecond may be lost.
    void Restore(const StoredControlValues& stored) noexcept;

    // Timer interrupt, every kPinSamplePeriod: switches and encoders.
    void SamplePins(IControlPins& pins, std::chrono::milliseconds now) noexcept;

    // Main loop, every kAdcSamplePeriod: potentiometers. False when the
    // converter did not answer; the potentiometers keep their values.
    [[nodiscard]] bool SampleAdc(IAdc& adc) noexcept;

    // Bit i: control i changed since the last call.
    [[nodiscard]] std::uint32_t TakeChanges() noexcept {
        return m_Changed.exchange(0, std::memory_order_acquire);
    }

    [[nodiscard]] bool HasPinControls() const noexcept;
    [[nodiscard]] bool HasPotentiometers() const noexcept;

private:
    static_assert(kMaxControls <= std::numeric_limits<std::uint32_t>::digits,
                  "change bits are one 32-bit word");

    struct SwitchState {
        Debouncer debouncer;
    };
    struct EncoderState {
        QuadratureDecoder decoder;
    };
    using State = std::variant<std::monostate, SwitchState, EncoderState, PotControl>;

    // Stores value and marks the control changed if it differs.
    void Publish(std::size_t index, float value) noexcept;

    const ControlList* m_pControls;
    ControlValues* m_pValues;
    std::array<State, kMaxControls> m_States{};
    std::atomic<std::uint32_t> m_Changed{0};
};

}  // namespace pedal
