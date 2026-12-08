/*
 *  control_inputs.cpp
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

#include <pedal/control_inputs.h>

#include <algorithm>

namespace pedal {

namespace {

constexpr float kOn = 1.0F;
constexpr float kOff = 0.0F;
constexpr float kOnThreshold = 0.5F;

}  // namespace

void ControlInputs::Start(const StoredControlValues& stored, IControlPins& pins,
                          std::chrono::milliseconds now) noexcept {
    static_cast<void>(now);
    std::size_t index = 0;
    for (const Control& control : m_pControls->Items()) {
        State& state = m_States.at(index);
        const float value = stored.at(index);
        switch (control.type) {
            case ControlType::Switch: {
                const bool closed = control.pinA && pins.Closed(*control.pinA);
                state.emplace<SwitchState>(SwitchState{Debouncer{closed}});
                const bool level = control.switchMode == SwitchMode::Level;
                m_pValues->Set(
                    index, level ? (closed ? kOn : kOff) : (value >= kOnThreshold ? kOn : kOff));
                break;
            }
            case ControlType::Encoder: {
                const bool a = control.pinA && pins.Closed(*control.pinA);
                const bool b = control.pinB && pins.Closed(*control.pinB);
                state.emplace<EncoderState>(
                    EncoderState{QuadratureDecoder{a, b, control.transitionsPerDetent}});
                m_pValues->Set(index, SnapToRange(value, control.range));
                break;
            }
            case ControlType::Potentiometer:
                state.emplace<PotControl>(control.range, value);
                m_pValues->Set(index, std::get<PotControl>(state).Value());
                break;
        }
        ++index;
    }
    m_Changed.store(0, std::memory_order_relaxed);
}

void ControlInputs::Restore(const StoredControlValues& stored) noexcept {
    std::size_t index = 0;
    for (const Control& control : m_pControls->Items()) {
        const float value = stored.at(index);
        State& state = m_States.at(index);
        if (std::holds_alternative<SwitchState>(state)) {
            if (control.switchMode == SwitchMode::Toggle) {
                m_pValues->Set(index, value >= kOnThreshold ? kOn : kOff);
            }
        } else if (std::holds_alternative<EncoderState>(state)) {
            m_pValues->Set(index, SnapToRange(value, control.range));
        } else if (auto* pot = std::get_if<PotControl>(&state); pot != nullptr) {
            // The main loop owns the potentiometers: no race with the interrupt.
            pot->Hold(value);
            m_pValues->Set(index, pot->Value());
        }
        ++index;
    }
}

void ControlInputs::SamplePins(IControlPins& pins, std::chrono::milliseconds now) noexcept {
    std::size_t index = 0;
    for (const Control& control : m_pControls->Items()) {
        State& state = m_States.at(index);
        if (auto* sw = std::get_if<SwitchState>(&state); sw != nullptr && control.pinA) {
            if (const std::optional<bool> level =
                    sw->debouncer.Update(pins.Closed(*control.pinA), now)) {
                if (control.switchMode == SwitchMode::Level) {
                    Publish(index, *level ? kOn : kOff);
                } else if (*level) {  // a press flips the value; the release does nothing
                    Publish(index, m_pValues->Value(index) >= kOnThreshold ? kOff : kOn);
                }
            }
        } else if (auto* encoder = std::get_if<EncoderState>(&state);
                   encoder != nullptr && control.pinA && control.pinB) {
            const int detents =
                encoder->decoder.Update(pins.Closed(*control.pinA), pins.Closed(*control.pinB));
            if (detents != 0) {
                Publish(index, StepValue(m_pValues->Value(index), detents, control.range));
            }
        }
        ++index;
    }
}

bool ControlInputs::SampleAdc(IAdc& adc) noexcept {
    std::size_t index = 0;
    for (const Control& control : m_pControls->Items()) {
        if (auto* pot = std::get_if<PotControl>(&m_States.at(index));
            pot != nullptr && control.adcChannel) {
            const std::optional<std::uint16_t> raw = adc.Read(*control.adcChannel);
            if (!raw) {
                return false;
            }
            Publish(index, pot->Update(*raw));
        }
        ++index;
    }
    return true;
}

bool ControlInputs::HasPinControls() const noexcept {
    return std::ranges::any_of(m_pControls->Items(), [](const Control& control) {
        return control.type != ControlType::Potentiometer;
    });
}

bool ControlInputs::HasPotentiometers() const noexcept {
    return std::ranges::any_of(m_pControls->Items(), [](const Control& control) {
        return control.type == ControlType::Potentiometer;
    });
}

void ControlInputs::Publish(std::size_t index, float value) noexcept {
    if (m_pValues->Value(index) == value) {
        return;
    }
    m_pValues->Set(index, value);
    m_Changed.fetch_or(1U << index, std::memory_order_release);
}

}  // namespace pedal
