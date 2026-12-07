/*
 *  mcp3008.cpp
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

#include "io/mcp3008.h"

#include <pedal/mcp3008.h>

namespace {

constexpr unsigned kSpi0Device = 0;
constexpr unsigned kCpol = 0;
constexpr unsigned kCpha = 0;

}  // namespace

CMcp3008::CMcp3008(const pedal::Mcp3008Bus& bus)
    : m_Spi(bus.clockHz, kCpol, kCpha, kSpi0Device),
      m_ChipSelect(bus.chipSelect == pedal::kSpi0Ce1 ? 1U : 0U) {}

bool CMcp3008::Initialize() {
    if (!m_Spi.Initialize()) {
        return false;
    }
    // GPIO 9 resets to pull-down, which would read a missing converter as a
    // valid 0. Pulled up, its null bit reads high and the reply is rejected.
    m_Miso.AssignPin(pedal::kSpi0Miso.number);
    m_Miso.SetPullMode(GPIOPullModeUp);
    return Read(0).has_value();
}

std::optional<std::uint16_t> CMcp3008::Read(std::uint8_t channel) noexcept {
    const pedal::Mcp3008Transfer request = pedal::Mcp3008Request(channel);
    pedal::Mcp3008Transfer reply{};
    if (m_Spi.WriteRead(m_ChipSelect, request.data(), reply.data(), reply.size()) !=
        static_cast<int>(reply.size())) {
        return std::nullopt;
    }
    return pedal::Mcp3008Decode(reply);
}
