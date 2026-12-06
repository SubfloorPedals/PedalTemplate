/*
 *  sha256.cpp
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

#include <pedal/sha256.h>

#include <algorithm>
#include <bit>
#include <functional>

namespace pedal {

namespace {

constexpr std::size_t kRounds = 64;
constexpr std::size_t kWordBytes = 4;
constexpr std::size_t kLengthBytes = 8;
constexpr std::size_t kLengthOffset = Sha256::kBlockSize - kLengthBytes;  // 56
constexpr unsigned kBitsPerByte = 8;
constexpr std::uint8_t kPaddingStart = 0x80;

// FIPS 180-4 section 5.3.3: initial hash value.
constexpr std::array<std::uint32_t, 8> kInitialState{
    0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
    0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
};

// FIPS 180-4 section 4.2.2: round constants.
constexpr std::array<std::uint32_t, kRounds> kRoundConstants{
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U,
};

// The functions below are FIPS 180-4 section 4.1.2 verbatim. Their rotation and
// shift counts are the standard's constants; naming each would not help a
// reader compare the code with the standard.
// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
constexpr std::uint32_t BigSigma0(std::uint32_t x) {
    return std::rotr(x, 2) ^ std::rotr(x, 13) ^ std::rotr(x, 22);
}
constexpr std::uint32_t BigSigma1(std::uint32_t x) {
    return std::rotr(x, 6) ^ std::rotr(x, 11) ^ std::rotr(x, 25);
}
constexpr std::uint32_t SmallSigma0(std::uint32_t x) {
    return std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3U);
}
constexpr std::uint32_t SmallSigma1(std::uint32_t x) {
    return std::rotr(x, 17) ^ std::rotr(x, 19) ^ (x >> 10U);
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)

constexpr std::uint32_t Choose(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    return (x & y) ^ (~x & z);
}

constexpr std::uint32_t Majority(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    return (x & y) ^ (x & z) ^ (y & z);
}

constexpr std::uint32_t LoadBigEndian(std::span<const std::uint8_t, kWordBytes> bytes) {
    std::uint32_t word = 0;
    for (const std::uint8_t byte : bytes) {
        word = (word << kBitsPerByte) | byte;
    }
    return word;
}

template <std::size_t N, typename T>
constexpr void StoreBigEndian(T value, std::span<std::uint8_t, N> bytes) {
    for (auto it = bytes.rbegin(); it != bytes.rend(); ++it) {
        *it = static_cast<std::uint8_t>(value);
        value >>= kBitsPerByte;
    }
}

}  // namespace

void Sha256::Reset() noexcept {
    m_state = kInitialState;
    m_buffer = {};
    m_buffered = 0;
    m_length = 0;
}

void Sha256::Update(std::span<const std::uint8_t> data) noexcept {
    m_length += data.size();

    // Complete a partly filled block first.
    if (m_buffered > 0) {
        const std::size_t take = std::min(kBlockSize - m_buffered, data.size());
        std::ranges::copy(data.first(take), std::span{m_buffer}.subspan(m_buffered).begin());
        m_buffered += take;
        data = data.subspan(take);
        if (m_buffered < kBlockSize) {
            return;
        }
        Compress(m_buffer);
        m_buffered = 0;
    }

    // Whole blocks straight from the input, without copying.
    while (data.size() >= kBlockSize) {
        Compress(data.first<kBlockSize>());
        data = data.subspan(kBlockSize);
    }

    std::ranges::copy(data, m_buffer.begin());
    m_buffered = data.size();
}

Sha256::Digest Sha256::Final() const noexcept {
    // FIPS 180-4 section 5.1.1: append 0x80, zeros up to 56 bytes in the last
    // block, then the message length in bits as a 64-bit big-endian number.
    Sha256 padded = *this;
    const std::uint64_t bitLength = m_length * kBitsPerByte;

    constexpr std::array<std::uint8_t, 1> kStart{kPaddingStart};
    padded.Update(kStart);
    constexpr std::array<std::uint8_t, kBlockSize> kZeros{};
    const std::size_t zeros = padded.m_buffered <= kLengthOffset
                                  ? kLengthOffset - padded.m_buffered
                                  : kBlockSize + kLengthOffset - padded.m_buffered;
    padded.Update(std::span{kZeros}.first(zeros));
    std::array<std::uint8_t, kLengthBytes> length{};
    StoreBigEndian(bitLength, std::span{length});
    padded.Update(length);

    Digest digest{};
    std::span<std::uint8_t> out{digest};
    for (const std::uint32_t word : padded.m_state) {
        StoreBigEndian(word, out.first<kWordBytes>());
        out = out.subspan(kWordBytes);
    }
    return digest;
}

void Sha256::Compress(std::span<const std::uint8_t, kBlockSize> block) noexcept {
    constexpr std::size_t kBlockWords = kBlockSize / kWordBytes;  // 16

    // Message schedule (section 6.2.2 step 1). The indices are loop-bounded
    // constants of the standard, so the arrays are never indexed out of range.
    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)
    std::array<std::uint32_t, kRounds> schedule{};
    for (std::size_t t = 0; t < kBlockWords; ++t) {
        schedule[t] = LoadBigEndian(block.subspan(t * kWordBytes).first<kWordBytes>());
    }
    for (std::size_t t = kBlockWords; t < kRounds; ++t) {
        schedule[t] = SmallSigma1(schedule[t - 2]) + schedule[t - 7] +
                      SmallSigma0(schedule[t - 15]) + schedule[t - 16];
    }

    // Steps 2 to 4.
    auto [a, b, c, d, e, f, g, h] = m_state;
    for (std::size_t t = 0; t < kRounds; ++t) {
        const std::uint32_t t1 =
            h + BigSigma1(e) + Choose(e, f, g) + kRoundConstants[t] + schedule[t];
        const std::uint32_t t2 = BigSigma0(a) + Majority(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    // NOLINTEND(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)

    // Step 5: intermediate hash value.
    const std::array<std::uint32_t, kStateWords> working{a, b, c, d, e, f, g, h};
    std::ranges::transform(m_state, working, m_state.begin(), std::plus<>{});
}

Sha256::Digest ComputeSha256(std::span<const std::uint8_t> data) noexcept {
    Sha256 sha;
    sha.Update(data);
    return sha.Final();
}

}  // namespace pedal
