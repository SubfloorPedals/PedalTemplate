/*
 *  codec_bus.h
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

// DA7212 register access over I2C for the Codec Zero spike. Every access is
// logged on failure; errors are returned, never thrown.

#pragma once

#include <circle/i2cmaster.h>
#include <circle/logger.h>

#include <pedal/da7212.h>

#include <cstdint>
#include <optional>

class CodecBus {
public:
    CodecBus(CI2CMaster& i2c, CLogger& logger) : m_i2c(&i2c), m_logger(&logger) {}

    [[nodiscard]] bool Write(pedal::da7212::Reg reg, std::uint8_t value);
    [[nodiscard]] std::optional<std::uint8_t> Read(pedal::da7212::Reg reg);

    // Read-modify-write: sets the bits in `set` and clears the bits in `clear`.
    [[nodiscard]] bool Update(pedal::da7212::Reg reg, std::uint8_t set, std::uint8_t clear);

    // Writes and reads back; logs a mismatch.
    [[nodiscard]] bool WriteVerified(pedal::da7212::Reg reg, std::uint8_t value);

private:
    CI2CMaster* m_i2c;  // not owned
    CLogger* m_logger;  // not owned
};
