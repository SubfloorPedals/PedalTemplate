/*
 *  codec_bus.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-05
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

#include "codec_bus.h"

#include <array>

namespace {

constexpr const char* kFromBus = "codec";

constexpr unsigned RegNumber(pedal::da7212::Reg reg) {
    return static_cast<unsigned>(reg);
}

}  // namespace

bool CodecBus::Write(pedal::da7212::Reg reg, std::uint8_t value) {
    const std::array<std::uint8_t, 2> frame{static_cast<std::uint8_t>(reg), value};
    const int result = m_i2c->Write(pedal::da7212::kI2cAddress, frame.data(), frame.size());
    if (result != static_cast<int>(frame.size())) {
        m_logger->Write(kFromBus, LogError, "write 0x%02X = 0x%02X failed (%d)", RegNumber(reg),
                        value, result);
        return false;
    }
    return true;
}

std::optional<std::uint8_t> CodecBus::Read(pedal::da7212::Reg reg) {
    // Datasheet figure 23, second form: address write, STOP, then a read.
    const auto address = static_cast<std::uint8_t>(reg);
    if (m_i2c->Write(pedal::da7212::kI2cAddress, &address, 1) != 1) {
        m_logger->Write(kFromBus, LogError, "read 0x%02X: address phase failed", RegNumber(reg));
        return std::nullopt;
    }
    std::uint8_t value = 0;
    if (m_i2c->Read(pedal::da7212::kI2cAddress, &value, 1) != 1) {
        m_logger->Write(kFromBus, LogError, "read 0x%02X: data phase failed", RegNumber(reg));
        return std::nullopt;
    }
    return value;
}

bool CodecBus::Update(pedal::da7212::Reg reg, std::uint8_t set, std::uint8_t clear) {
    const auto current = Read(reg);
    if (!current) {
        return false;
    }
    const auto value = static_cast<std::uint8_t>((*current & ~clear) | set);
    return Write(reg, value);
}

bool CodecBus::WriteVerified(pedal::da7212::Reg reg, std::uint8_t value) {
    if (!Write(reg, value)) {
        return false;
    }
    const auto readBack = Read(reg);
    if (!readBack || *readBack != value) {
        m_logger->Write(kFromBus, LogWarning, "0x%02X: wrote 0x%02X, read back 0x%02X",
                        RegNumber(reg), value, readBack.value_or(0));
        return false;
    }
    return true;
}
