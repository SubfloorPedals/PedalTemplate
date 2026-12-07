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

// MCP3008 protocol (design D8): a 10-bit, 8-channel ADC on SPI (mode 0,
// at most 1.35 MHz at 2.7 V). One single-ended reading is a 3-byte transfer:
//
//   out:  0000 0001   1 ccc 0000   xxxx xxxx    start bit, single-ended, channel
//   in:   ???? ????   ???? ?0 98   7654 3210    null bit, then B9..B0
//
// The converter drives the null bit low. With MISO pulled up, a missing
// MCP3008 reads it high, so a reply with the null bit set is rejected.
//
// Freestanding, constexpr.

#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace pedal {

using Mcp3008Transfer = std::array<std::uint8_t, 3>;

inline constexpr std::uint8_t kMcp3008StartBit = 0x01;
inline constexpr std::uint8_t kMcp3008SingleEnded = 0x80;
inline constexpr unsigned kMcp3008ChannelShift = 4;
inline constexpr std::uint8_t kMcp3008ChannelMask = 0x07;
inline constexpr std::uint8_t kMcp3008NullBit = 0x04;
inline constexpr std::uint8_t kMcp3008HighBitsMask = 0x03;
inline constexpr unsigned kBitsPerByte = 8;

// The bytes to send for one single-ended reading of channel (0..7).
[[nodiscard]] constexpr Mcp3008Transfer Mcp3008Request(std::uint8_t channel) noexcept {
    return Mcp3008Transfer{
        kMcp3008StartBit,
        static_cast<std::uint8_t>(kMcp3008SingleEnded |
                                  ((channel & kMcp3008ChannelMask) << kMcp3008ChannelShift)),
        0x00};
}

// The reading in a reply, 0..1023; nothing when the null bit is not low
// (no converter answered).
[[nodiscard]] constexpr std::optional<std::uint16_t> Mcp3008Decode(
    const Mcp3008Transfer& reply) noexcept {
    const std::uint8_t high = std::get<1>(reply);
    if ((high & kMcp3008NullBit) != 0) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(((high & kMcp3008HighBitsMask) << kBitsPerByte) |
                                      std::get<2>(reply));
}

}  // namespace pedal
