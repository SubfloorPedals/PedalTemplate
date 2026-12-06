/*
 *  test_sha256.cpp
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
#include <pedal/sha256.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::vector<std::uint8_t> Bytes(std::string_view text) {
    return {text.begin(), text.end()};
}

std::string Hex(const pedal::Sha256::Digest& digest) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr unsigned kNibbleBits = 4;
    constexpr std::uint8_t kNibbleMask = 0x0F;
    std::string text;
    for (const std::uint8_t byte : digest) {
        text += kDigits.at(byte >> kNibbleBits);
        text += kDigits.at(byte & kNibbleMask);
    }
    return text;
}

std::string HashHex(std::span<const std::uint8_t> data) {
    return Hex(pedal::ComputeSha256(data));
}

struct Vector {
    std::string_view name;
    std::string_view input;
    std::string_view digest;
};

// FIPS 180-2 appendix B and NIST CAVS examples.
constexpr std::array kNistVectors{
    Vector{.name = "empty",
           .input = "",
           .digest = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
    Vector{.name = "abc (one block)",
           .input = "abc",
           .digest = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
    Vector{.name = "448 bits (two blocks)",
           .input = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
           .digest = "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
    Vector{.name = "896 bits",
           .input = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjk"
                    "lmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
           .digest = "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"},
};

struct LengthVector {
    std::size_t length;  // of a run of 'a'
    std::string_view digest;
};

// Lengths around the padding boundaries (55/56 and 119/120 bytes change the
// number of padded blocks). Values from Python's hashlib.
constexpr std::array kBoundaryVectors{
    LengthVector{.length = 55,
                 .digest = "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"},
    LengthVector{.length = 56,
                 .digest = "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"},
    LengthVector{.length = 63,
                 .digest = "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"},
    LengthVector{.length = 64,
                 .digest = "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"},
    LengthVector{.length = 119,
                 .digest = "31eba51c313a5c08226adf18d4a359cfdfd8d2e816b13f4af952f7ea6584dcfb"},
    LengthVector{.length = 120,
                 .digest = "2f3d335432c70b580af0e8e1b3674a7c020d683aa5f73aaaedfdc55af904c21c"},
};

constexpr std::string_view kMillionADigest =
    "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";
constexpr std::size_t kMillion = 1'000'000;

}  // namespace

TEST_CASE("SHA-256 of the NIST example messages") {
    for (const Vector& vector : kNistVectors) {
        CAPTURE(vector.name);
        CHECK(HashHex(Bytes(vector.input)) == vector.digest);
    }
}

TEST_CASE("SHA-256 around the padding boundaries") {
    for (const LengthVector& vector : kBoundaryVectors) {
        CAPTURE(vector.length);
        const std::vector<std::uint8_t> message(vector.length, 'a');
        CHECK(HashHex(message) == vector.digest);
    }
}

TEST_CASE("SHA-256 of one million 'a' in one update") {
    const std::vector<std::uint8_t> message(kMillion, 'a');
    CHECK(HashHex(message) == kMillionADigest);
}

TEST_CASE("SHA-256 of one million 'a' in uneven chunks") {
    const std::vector<std::uint8_t> message(kMillion, 'a');
    const std::span<const std::uint8_t> all{message};
    // Chunk sizes that land on, before and after the 64-byte block size.
    constexpr std::array<std::size_t, 7> kChunkSizes{1, 63, 64, 65, 127, 1000, 4096};
    pedal::Sha256 sha;
    std::size_t offset = 0;
    std::size_t next = 0;
    while (offset < all.size()) {
        const std::size_t size =
            std::min(kChunkSizes.at(next % kChunkSizes.size()), all.size() - offset);
        sha.Update(all.subspan(offset, size));
        offset += size;
        ++next;
    }
    CHECK(Hex(sha.Final()) == kMillionADigest);
}

TEST_CASE("SHA-256 incremental updates match a single update for every split point") {
    const auto bytes = Bytes(kNistVectors.at(3).input);
    const std::span<const std::uint8_t> all{bytes};
    for (std::size_t split = 0; split <= all.size(); ++split) {
        CAPTURE(split);
        pedal::Sha256 sha;
        sha.Update(all.first(split));
        sha.Update(all.subspan(split));
        CHECK(Hex(sha.Final()) == kNistVectors.at(3).digest);
    }
}

TEST_CASE("SHA-256 Final does not end the computation") {
    const auto bytes = Bytes("abc");
    const std::span<const std::uint8_t> all{bytes};
    pedal::Sha256 sha;
    sha.Update(all.first(1));
    CHECK(Hex(sha.Final()) == HashHex(all.first(1)));
    sha.Update(all.subspan(1));
    CHECK(Hex(sha.Final()) == kNistVectors.at(1).digest);
}

TEST_CASE("SHA-256 Reset starts over") {
    pedal::Sha256 sha;
    sha.Update(Bytes("garbage"));
    sha.Reset();
    CHECK(Hex(sha.Final()) == kNistVectors.at(0).digest);
    sha.Update(Bytes("abc"));
    CHECK(Hex(sha.Final()) == kNistVectors.at(1).digest);
}
