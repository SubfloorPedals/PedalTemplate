/*
 *  passthrough_effect.h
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

// The template's default effect (effect-api spec "Passthrough default
// effect"): copies the input to the output, scaled by the `level` setting,
// which defaults to unity gain. At unity every output sample equals its
// input sample, so the audio path stays bit-transparent.
//
// Copy this directory to start a new effect: rename the classes, pick a
// device ID, adapt the pins, and change the settings and Process.

#pragma once

#include <pedal/audio_block.h>
#include <pedal/control_values.h>
#include <pedal/device_id.h>
#include <pedal/effect.h>
#include <pedal/hardware.h>

#include <algorithm>
#include <cstddef>
#include <string_view>

struct PassthroughSettings {
    static constexpr unsigned schema = 1;  // raise it when the members change

    float level = 1.0F;  // output gain, linear; 1.0 = unity
};

class PassthroughEffect final : public pedal::Effect<PassthroughSettings> {
public:
    // Reported to the companion app (device information).
    static constexpr std::string_view kName = "passthrough";
    static constexpr std::string_view kVersion = "1.0.0";

    // Default pins (docs/dev/codec-zero.md, task 2.7): all free on the Codec
    // Zero, the UART (14/15) left alone. The MCP3008 on SPI0 CE0 reserves
    // GPIO 7 to 11 for the bus; drop .adc if the pedal has no potentiometers.
    static constexpr pedal::Hardware kHardware{
        .relay = pedal::Gpio{.number = 17},      // pull-down at reset: bypass while booting
        .footswitch = pedal::Gpio{.number = 5},  // to ground, pull-up at reset
        .statusLed = pedal::Gpio{.number = 22},  // pull-down at reset: off while booting
        .controls = {},
        .adc = pedal::Mcp3008Bus{.chipSelect = pedal::kSpi0Ce0,
                                 .clockHz = pedal::kMcp3008DefaultClockHz},
        .display = {},
    };

    // Vendor 0: a development build (effect-api spec "Device identity").
    static constexpr pedal::DeviceId kDeviceId{.vendor = 0x00000000, .deviceType = 0x00000001};

    void Process(pedal::AudioBlock& block,
                 const pedal::ControlValues& /*controls*/) noexcept override {
        const float level = LiveSettings().level;
        for (std::size_t channel = 0; channel < block.in.size(); ++channel) {
            std::ranges::transform(block.in.at(channel), block.out.at(channel).begin(),
                                   [level](float sample) { return sample * level; });
        }
    }
};
