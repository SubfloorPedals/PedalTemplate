/*
 *  controls.cpp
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

#include "io/controls.h"

#include <circle/logger.h>
#include <circle/timer.h>

namespace {

constexpr const char* kFrom = "controls";
constexpr unsigned kSamplePeriodMicros =
    std::chrono::duration_cast<std::chrono::microseconds>(pedal::kPinSamplePeriod).count();

std::chrono::milliseconds Now() {
    // CTimer's clock runs at 1 MHz; reading it is safe in an interrupt.
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::microseconds{CTimer::GetClockTicks64()});
}

}  // namespace

CControls::CControls(CInterruptSystem* pInterrupt, const pedal::Hardware& hardware,
                     pedal::ControlValues& values)
    : m_pHardware(&hardware),
      m_Inputs(hardware.controls, values),
      m_SampleTimer(pInterrupt, SampleTimerHandler, this) {}

bool CControls::Start(const pedal::StoredControlValues& stored, std::chrono::milliseconds now) {
    ConfigureInput(m_pHardware->footswitch);
    for (const pedal::Control& control : m_pHardware->controls.Items()) {
        for (const std::optional<pedal::Gpio>& pin : {control.pinA, control.pinB}) {
            if (pin) {
                ConfigureInput(*pin);
            }
        }
    }
    // Let the pull-ups charge the lines before the first reading.
    CTimer::SimpleusDelay(kSamplePeriodMicros);
    m_Footswitch.Start(Closed(m_pHardware->footswitch));
    m_Inputs.Start(stored, *this, now);

    if (m_Inputs.HasPotentiometers()) {
        StartAdc();
    }
    // The timer also paces the main loop for the potentiometers.
    if (!m_SampleTimer.Initialize()) {
        CLogger::Get()->Write(kFrom, LogError, "sampling timer did not start");
        return false;
    }
    m_SampleTimer.Start(kSamplePeriodMicros);
    return true;
}

void CControls::ConfigureInput(pedal::Gpio pin) {
    CGPIOPin& gpio = m_Pins.at(pin.number);
    gpio.AssignPin(pin.number);
    gpio.SetMode(GPIOModeInputPullUp);
}

void CControls::StartAdc() {
    if (!m_pHardware->adc) {
        return;  // the validator rejects potentiometers without an MCP3008
    }
    m_Adc.emplace(*m_pHardware->adc);
    m_AdcAvailable = m_Adc->Initialize();
    if (!m_AdcAvailable) {
        CLogger::Get()->Write(kFrom, LogError,
                              "MCP3008 does not answer: potentiometers keep their stored values");
    }
}

void CControls::Poll(std::chrono::milliseconds now) {
    if (!m_AdcAvailable || now - m_LastAdcSample < pedal::kAdcSamplePeriod) {
        return;
    }
    m_LastAdcSample = now;
    if (!m_Inputs.SampleAdc(*m_Adc) && !m_AdcFailureLogged) {
        CLogger::Get()->Write(kFrom, LogWarning, "MCP3008 reading failed");
        m_AdcFailureLogged = true;  // once: a loose connector must not flood the log
    }
}

bool CControls::Closed(pedal::Gpio pin) noexcept {
    return m_Pins.at(pin.number).Read() == LOW;
}

void CControls::SampleTimerHandler(CUserTimer* pTimer, void* pParam) {
    auto* self = static_cast<CControls*>(pParam);
    const std::chrono::milliseconds now = Now();
    self->m_Footswitch.Sample(self->Closed(self->m_pHardware->footswitch), now);
    self->m_Inputs.SamplePins(*self, now);
    pTimer->Start(kSamplePeriodMicros);  // one-shot: re-armed for the next period
}
