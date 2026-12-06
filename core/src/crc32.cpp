/*
 *  crc32.cpp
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

#include <pedal/crc32.h>

#include <array>
#include <cstddef>

namespace pedal {

namespace {

constexpr std::uint32_t kPolynomial = 0xEDB88320U;  // 0x04C11DB7, bit-reversed
constexpr std::size_t kTableSize = 256;
constexpr unsigned kBitsPerByte = 8;
constexpr std::uint32_t kByteMask = 0xFFU;

// One entry per byte value: the CRC register after shifting that byte
// through bit by bit. 1 KiB of read-only data, built at compile time.
constexpr std::array<std::uint32_t, kTableSize> MakeTable() {
    std::array<std::uint32_t, kTableSize> table{};
    std::uint32_t byteValue = 0;
    for (std::uint32_t& entry : table) {
        std::uint32_t crc = byteValue++;
        for (unsigned bit = 0; bit < kBitsPerByte; ++bit) {
            crc = (crc & 1U) != 0 ? (crc >> 1U) ^ kPolynomial : crc >> 1U;
        }
        entry = crc;
    }
    return table;
}

constexpr auto kTable = MakeTable();

// First and last entries of the well-known zlib table.
constexpr std::uint32_t kZlibTableEntry1 = 0x77073096U;
constexpr std::uint32_t kZlibTableEntry255 = 0x2D02EF8DU;
static_assert(std::get<1>(kTable) == kZlibTableEntry1 &&
              std::get<kTableSize - 1>(kTable) == kZlibTableEntry255);

template <typename Bytes>
std::uint32_t Feed(std::uint32_t state, const Bytes& bytes) noexcept {
    for (const auto value : bytes) {
        const auto byte = static_cast<std::uint8_t>(value);
        // Index masked to 0..255, so always inside the 256-entry table.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
        state = kTable[(state ^ byte) & kByteMask] ^ (state >> kBitsPerByte);
    }
    return state;
}

}  // namespace

void Crc32::Update(std::span<const std::uint8_t> data) noexcept {
    m_state = Feed(m_state, data);
}

void Crc32::Update(std::string_view text) noexcept {
    m_state = Feed(m_state, text);
}

std::uint32_t ComputeCrc32(std::span<const std::uint8_t> data) noexcept {
    Crc32 crc;
    crc.Update(data);
    return crc.Final();
}

std::uint32_t ComputeCrc32(std::string_view text) noexcept {
    Crc32 crc;
    crc.Update(text);
    return crc.Final();
}

}  // namespace pedal
