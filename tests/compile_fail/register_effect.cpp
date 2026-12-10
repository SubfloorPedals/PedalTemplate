/*
 *  register_effect.cpp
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

// Negative compile tests of PEDAL_REGISTER_EFFECT (tasks 15.3, 15.5, 15.7),
// built by ctest (tests/CMakeLists.txt): each PEDAL_CASE_* define breaks one
// rule, and the test passes when the build fails with that rule's message.
// Without a define the source builds: the control case, which declares no
// display and so links without the framework's display library.

#include <pedal/effect_registration.h>

// Glaze reflects only types with linkage: not in the unnamed namespace.
struct CheckedSettings {
    static constexpr unsigned schema = 1;
    float level = 1.0F;
};

namespace compile_case {

constexpr pedal::Hardware Declaration() {
    pedal::Hardware hardware{.relay = pedal::Gpio{.number = 17},
                             .footswitch = pedal::Gpio{.number = 5},
                             .statusLed = {},
                             .controls = {},
                             .adc = {},
                             .display = {}};
#if defined(PEDAL_CASE_PIN_USED_TWICE)
    hardware.footswitch = hardware.relay;
#elif defined(PEDAL_CASE_CODEC_ZERO_PIN)
    hardware.statusLed = pedal::Gpio{.number = 18};  // I2S BCLK
#elif defined(PEDAL_CASE_RELAY_RANGE)
    hardware.relay = pedal::Gpio{.number = 4};
#elif defined(PEDAL_CASE_SPI0_OVERLAP)
    hardware.adc = pedal::Mcp3008Bus{};
    hardware.statusLed = pedal::kSpi0Mosi;
#elif defined(PEDAL_CASE_DISPLAY_WITHOUT_DRIVER)
    hardware.display = pedal::DisplayConfig{};
    hardware.display->height = 48;  // the SSD1306 driver takes 32 or 64 rows
#elif defined(PEDAL_CASE_DISPLAY_NEEDS_SERVICE)
    // Links only with the framework's display library (task 21.7).
    hardware.display = pedal::DisplayConfig{};
#endif
    return hardware;
}

class CheckedEffect final : public pedal::Effect<CheckedSettings> {
public:
    static constexpr pedal::Hardware kHardware = Declaration();
#if !defined(PEDAL_CASE_MISSING_DEVICE_ID)
    static constexpr pedal::DeviceId kDeviceId{.vendor = 0, .deviceType = 1};
#endif

    void Process(pedal::AudioBlock& /*block*/,
                 const pedal::ControlValues& /*controls*/) noexcept override {}
};

}  // namespace compile_case

#if !defined(PEDAL_CASE_NO_REGISTRATION)
PEDAL_REGISTER_EFFECT(compile_case::CheckedEffect);
#endif
#if defined(PEDAL_CASE_TWO_REGISTRATIONS)
PEDAL_REGISTER_EFFECT(compile_case::CheckedEffect);
#endif

#if !defined(PEDAL_SECOND_UNIT)
int main() {
    return pedal::kRegisteredEffect.hardware == nullptr ? 1 : 0;
}
#endif
