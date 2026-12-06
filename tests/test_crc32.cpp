/*
 *  test_crc32.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/crc32.h>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

std::vector<std::uint8_t> Bytes(std::string_view text) {
    return {text.begin(), text.end()};
}

struct Vector {
    std::string_view input;
    std::uint32_t crc;
};

// CRC-32/ISO-HDLC (zlib, Ethernet, PNG): reflected polynomial 0xEDB88320,
// initial value and final XOR 0xFFFFFFFF. Values cross-checked with zlib.crc32.
constexpr std::array kVectors{
    Vector{.input = "", .crc = 0x00000000},
    Vector{.input = "a", .crc = 0xE8B7BE43},
    Vector{.input = "123456789", .crc = 0xCBF43926},  // the standard check value
    Vector{.input = "The quick brown fox jumps over the lazy dog", .crc = 0x414FA339},
};

}  // namespace

TEST_CASE("CRC32 of known vectors in one call") {
    for (const Vector& vector : kVectors) {
        CAPTURE(vector.input);
        const auto bytes = Bytes(vector.input);
        CHECK(pedal::ComputeCrc32(bytes) == vector.crc);
    }
}

TEST_CASE("CRC32 of text equals the CRC32 of its bytes") {
    for (const Vector& vector : kVectors) {
        CAPTURE(vector.input);
        CHECK(pedal::ComputeCrc32(vector.input) == vector.crc);
        pedal::Crc32 crc;
        crc.Update(vector.input.substr(0, vector.input.size() / 2));
        crc.Update(Bytes(vector.input.substr(vector.input.size() / 2)));
        CHECK(crc.Final() == vector.crc);
    }
}

TEST_CASE("CRC32 incremental updates match a single update for every split point") {
    const auto bytes = Bytes("The quick brown fox jumps over the lazy dog");
    const std::span<const std::uint8_t> all{bytes};
    for (std::size_t split = 0; split <= all.size(); ++split) {
        CAPTURE(split);
        pedal::Crc32 crc;
        crc.Update(all.first(split));
        crc.Update(all.subspan(split));
        CHECK(crc.Final() == 0x414FA339U);
    }
}

TEST_CASE("CRC32 Final does not end the computation") {
    const auto bytes = Bytes("123456789");
    const std::span<const std::uint8_t> all{bytes};
    pedal::Crc32 crc;
    crc.Update(all.first(4));
    CHECK(crc.Final() == pedal::ComputeCrc32(all.first(4)));
    crc.Update(all.subspan(4));
    CHECK(crc.Final() == 0xCBF43926U);
}

TEST_CASE("CRC32 of no data is zero and Reset starts over") {
    pedal::Crc32 crc;
    CHECK(crc.Final() == 0U);
    crc.Update(Bytes("garbage"));
    crc.Reset();
    crc.Update(Bytes("123456789"));
    CHECK(crc.Final() == 0xCBF43926U);
}

TEST_CASE("CRC32 detects a single flipped bit") {
    auto bytes = Bytes("123456789");
    const std::uint32_t original = pedal::ComputeCrc32(bytes);
    bytes.at(4) ^= 0x01U;
    CHECK(pedal::ComputeCrc32(bytes) != original);
}
