/*
 *  controls.h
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

// The effect's controls on the pedal (task group 16, design D8) and the
// bypass footswitch (task 17.2): switch and encoder contacts and the
// footswitch, sampled every millisecond from a timer interrupt on core 0
// (Circle's CUserTimer, system timer 1), and potentiometers on the MCP3008,
// read at 200 Hz from the main loop. Decoding is pedal::ControlInputs; the
// values go to pedal::ControlValues, which the effect reads on core 1. The
// footswitch presses go to the main loop (pedal::Footswitch), which runs the
// bypass.
//
// The timer interrupt also wakes the main loop from WFI every millisecond,
// so the 200 Hz potentiometer sampling keeps its rate.
//
// Pins: each switch and encoder contact and the footswitch is an input with
// pull-up, switched to ground. The MCP3008 uses SPI0 (GPIO 7 to 11).

#pragma once

#include <circle/gpiopin.h>
#include <circle/interrupt.h>
#include <circle/usertimer.h>
#include <pedal/control_inputs.h>
#include <pedal/control_values.h>
#include <pedal/footswitch.h>
#include <pedal/hardware.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

#include "io/mcp3008.h"

class CControls final : private pedal::IControlPins {
public:
    CControls(CInterruptSystem* pInterrupt, const pedal::Hardware& hardware,
              pedal::ControlValues& values);
    ~CControls() = default;
    CControls(const CControls&) = delete;
    CControls& operator=(const CControls&) = delete;
    CControls(CControls&&) = delete;
    CControls& operator=(CControls&&) = delete;

    [[nodiscard]] bool Declared() const { return m_pHardware->controls.Size() != 0; }

    // Startup: configures the pins, restores stored (per control index),
    // starts the sampling timer (also without controls: the footswitch needs
    // it) and looks for the MCP3008. A missing MCP3008
    // is logged; the potentiometers then keep their stored values (task
    // 16.5). False only when the timer cannot start.
    bool Start(const pedal::StoredControlValues& stored, std::chrono::milliseconds now);

    // Main loop: values from the host (settings.put), per control index.
    void Restore(const pedal::StoredControlValues& values) noexcept { m_Inputs.Restore(values); }

    // Main loop: the potentiometers, every pedal::kAdcSamplePeriod.
    void Poll(std::chrono::milliseconds now);

    // Bit i: control i changed since the last call.
    [[nodiscard]] std::uint32_t TakeChanges() noexcept { return m_Inputs.TakeChanges(); }

    // Footswitch presses since the last call.
    [[nodiscard]] std::uint32_t TakeFootswitchPresses() noexcept {
        return m_Footswitch.TakePresses();
    }

private:
    // pedal::IControlPins, from the timer interrupt.
    [[nodiscard]] bool Closed(pedal::Gpio pin) noexcept override;

    static void SampleTimerHandler(CUserTimer* pTimer, void* pParam);
    void StartAdc();
    void ConfigureInput(pedal::Gpio pin);

    const pedal::Hardware* m_pHardware;
    pedal::ControlInputs m_Inputs;
    pedal::Footswitch m_Footswitch;
    std::array<CGPIOPin, pedal::kLastGpio + 1>
        m_Pins;  // by GPIO number; only control and footswitch pins assigned
    CUserTimer m_SampleTimer;
    std::optional<CMcp3008> m_Adc;  // created when potentiometers are declared
    bool m_AdcAvailable = false;
    bool m_AdcFailureLogged = false;
    std::chrono::milliseconds m_LastAdcSample{0};
};
