/*
 *  mcp3008.h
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

// MCP3008 on SPI0 (task 16.4, design D8): single-ended readings for the
// potentiometers, through Circle's polled SPI0 master (mode 0). The protocol
// is pedal::Mcp3008Request/Decode (core/include/pedal/mcp3008.h).
//
// Core 0 only (the main loop).

#pragma once

#include <circle/gpiopin.h>
#include <circle/spimaster.h>
#include <pedal/control_inputs.h>
#include <pedal/hardware.h>

#include <cstdint>
#include <optional>

class CMcp3008 final : public pedal::IAdc {
public:
    explicit CMcp3008(const pedal::Mcp3008Bus& bus);
    ~CMcp3008() = default;
    CMcp3008(const CMcp3008&) = delete;
    CMcp3008& operator=(const CMcp3008&) = delete;
    CMcp3008(CMcp3008&&) = delete;
    CMcp3008& operator=(CMcp3008&&) = delete;

    // Claims SPI0 (GPIO 7 to 11), pulls MISO up and reads channel 0 once.
    // False when SPI0 cannot be set up or no converter answers (task 16.5).
    bool Initialize();

    [[nodiscard]] std::optional<std::uint16_t> Read(std::uint8_t channel) noexcept override;

private:
    CSPIMaster m_Spi;
    unsigned m_ChipSelect;  // 0: CE0 (GPIO 8), 1: CE1 (GPIO 7)
    CGPIOPin m_Miso;        // only for its pull-up
};
