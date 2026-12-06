/*
 *  crc32.h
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

// CRC-32/ISO-HDLC, the CRC32 of zlib, Ethernet and PNG: reflected polynomial
// 0xEDB88320, initial value and final XOR 0xFFFFFFFF.
//
// Used by the bootloader (image and boot-state checks), the USB framing and
// the settings envelope. Freestanding: fixed-width integers, <span> and
// <string_view> only,
// no allocation, no exceptions.

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace pedal {

class Crc32 {
public:
    void Update(std::span<const std::uint8_t> data) noexcept;
    void Update(std::string_view text) noexcept;  // the bytes of the text

    // CRC of everything passed to Update since construction or Reset. Does not
    // change the state, so Update may continue afterwards.
    [[nodiscard]] std::uint32_t Final() const noexcept { return m_state ^ kInitial; }

    void Reset() noexcept { m_state = kInitial; }

private:
    static constexpr std::uint32_t kInitial = 0xFFFFFFFFU;
    std::uint32_t m_state = kInitial;
};

[[nodiscard]] std::uint32_t ComputeCrc32(std::span<const std::uint8_t> data) noexcept;
[[nodiscard]] std::uint32_t ComputeCrc32(std::string_view text) noexcept;

}  // namespace pedal
