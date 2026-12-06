/*
 *  test_cobs.cpp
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
#include <pedal/cobs.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using pedal::CobsDecode;
using pedal::CobsEncode;
using pedal::CobsError;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kFullBlock = 0xFF;  // code byte of a block of 254 data bytes
constexpr std::size_t kShortLength = 10;
constexpr std::size_t kScratchSize = 16;
constexpr std::size_t kSplitStep = 7;

// first, first + 1, ..., wrapping at 256
Bytes Sequence(std::uint8_t first, std::size_t count) {
    Bytes bytes(count);
    for (std::uint8_t& byte : bytes) {
        byte = first++;
    }
    return bytes;
}

Bytes Concat(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

Bytes Encode(const Bytes& data) {
    Bytes out(pedal::CobsMaxEncodedSize(data.size()));
    const auto size = CobsEncode(data, out);
    REQUIRE(size.has_value());
    out.resize(*size);
    return out;
}

Bytes Decode(const Bytes& encoded) {
    Bytes out(encoded.size());
    const auto size = CobsDecode(encoded, out);
    REQUIRE(size.has_value());
    out.resize(*size);
    return out;
}

struct Vector {
    const char* name;
    Bytes data;
    Bytes encoded;
};

// The examples of the COBS article on Wikipedia (Cheshire and Baker encoding),
// written out as published.
// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)
std::vector<Vector> Vectors() {
    return {
        {.name = "empty", .data = {}, .encoded = {0x01}},
        {.name = "one zero", .data = {0x00}, .encoded = {0x01, 0x01}},
        {.name = "two zeros", .data = {0x00, 0x00}, .encoded = {0x01, 0x01, 0x01}},
        {.name = "zero data zero", .data = {0x00, 0x11, 0x00}, .encoded = {0x01, 0x02, 0x11, 0x01}},
        {.name = "zero inside",
         .data = {0x11, 0x22, 0x00, 0x33},
         .encoded = {0x03, 0x11, 0x22, 0x02, 0x33}},
        {.name = "no zero",
         .data = {0x11, 0x22, 0x33, 0x44},
         .encoded = {0x05, 0x11, 0x22, 0x33, 0x44}},
        {.name = "trailing zeros",
         .data = {0x11, 0x00, 0x00, 0x00},
         .encoded = {0x02, 0x11, 0x01, 0x01, 0x01}},
        {.name = "254 non-zero bytes",
         .data = Sequence(0x01, 254),
         .encoded = Concat({{kFullBlock}, Sequence(0x01, 254)})},
        {.name = "zero then 254 non-zero bytes",
         .data = Concat({{0x00}, Sequence(0x01, 254)}),
         .encoded = Concat({{0x01, kFullBlock}, Sequence(0x01, 254)})},
        {.name = "255 non-zero bytes",
         .data = Sequence(0x01, 255),
         .encoded = Concat({{kFullBlock}, Sequence(0x01, 254), {0x02, 0xFF}})},
        {.name = "254 non-zero bytes then zero",
         .data = Concat({Sequence(0x02, 254), {0x00}}),
         .encoded = Concat({{kFullBlock}, Sequence(0x02, 254), {0x01, 0x01}})},
        {.name = "253 non-zero bytes, zero, one byte",
         .data = Concat({Sequence(0x03, 253), {0x00, 0x01}}),
         .encoded = Concat({{0xFE}, Sequence(0x03, 253), {0x02, 0x01}})},
    };
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

}  // namespace

TEST_CASE("COBS encodes the reference examples") {
    for (const Vector& vector : Vectors()) {
        CAPTURE(vector.name);
        CHECK(Encode(vector.data) == vector.encoded);
    }
}

TEST_CASE("COBS decodes the reference examples") {
    for (const Vector& vector : Vectors()) {
        CAPTURE(vector.name);
        CHECK(Decode(vector.encoded) == vector.data);
    }
}

TEST_CASE("COBS output never contains the delimiter and round-trips") {
    for (const std::size_t size : {1U, 253U, 254U, 255U, 508U, 509U, 1000U}) {
        for (const std::uint8_t fill : {std::uint8_t{0x00}, std::uint8_t{0x5A}}) {
            CAPTURE(size);
            CAPTURE(fill);
            Bytes data(size, fill);
            data.front() = 0x00;
            const Bytes encoded = Encode(data);
            CHECK(std::ranges::find(encoded, 0x00) == encoded.end());
            CHECK(encoded.size() <= pedal::CobsMaxEncodedSize(size));
            CHECK(Decode(encoded) == data);
        }
    }
}

TEST_CASE("COBS encoder reports a too small output buffer") {
    const Bytes data = Sequence(0x01, kShortLength);
    Bytes out(data.size());  // needs one more byte
    CHECK_FALSE(CobsEncode(data, out).has_value());
    Bytes none;
    CHECK_FALSE(CobsEncode(Bytes{}, none).has_value());
}

TEST_CASE("COBS decoder rejects malformed input") {
    Bytes out(kScratchSize);
    CHECK(CobsDecode(Bytes{}, out).error() == CobsError::Truncated);
    CHECK(CobsDecode(Bytes{0x05, 0x11, 0x22}, out).error() == CobsError::Truncated);
    CHECK(CobsDecode(Bytes{0x00}, out).error() == CobsError::ZeroByte);
    CHECK(CobsDecode(Bytes{0x03, 0x11, 0x00}, out).error() == CobsError::ZeroByte);
}

TEST_CASE("COBS decoder reports a too small output buffer") {
    const Bytes encoded = Encode(Sequence(0x01, kShortLength));
    Bytes out(kShortLength - 1);
    CHECK(CobsDecode(encoded, out).error() == CobsError::OutputTooSmall);
    const Bytes zeros = Encode(Bytes{0x11, 0x00});
    Bytes one(1);
    CHECK(CobsDecode(zeros, one).error() == CobsError::OutputTooSmall);
}

TEST_CASE("incremental COBS encoder matches the one-shot encoder for every split") {
    const Bytes data = Concat({Sequence(0x01, 300), {0x00, 0x00}, Sequence(0x10, 20)});
    const Bytes expected = Encode(data);
    for (std::size_t split = 0; split <= data.size(); split += kSplitStep) {
        CAPTURE(split);
        Bytes out(pedal::CobsMaxEncodedSize(data.size()));
        pedal::CobsEncoder encoder{out};
        const std::span<const std::uint8_t> all{data};
        CHECK(encoder.Put(all.first(split)));
        CHECK(encoder.Put(all.subspan(split)));
        const auto size = encoder.Finish();
        REQUIRE(size.has_value());
        out.resize(*size);
        CHECK(out == expected);
    }
}

TEST_CASE("incremental COBS encoder stays failed after running out of space") {
    Bytes out(3);
    pedal::CobsEncoder encoder{out};
    CHECK_FALSE(encoder.Put(Sequence(0x01, 5)));
    CHECK_FALSE(encoder.Put(Bytes{0x01}));
    CHECK_FALSE(encoder.Finish().has_value());
}
