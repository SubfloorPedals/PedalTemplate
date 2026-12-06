/*
 *  sha256.h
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

// SHA-256 (FIPS 180-4) with an incremental API. The firmware update checks a
// transferred and read-back app.bin against the digest the host sent (design
// D5). No allocation, no exceptions; the state is about 110 bytes.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace pedal {

class Sha256 {
public:
    static constexpr std::size_t kDigestSize = 32;
    static constexpr std::size_t kBlockSize = 64;
    using Digest = std::array<std::uint8_t, kDigestSize>;

    Sha256() noexcept { Reset(); }

    void Update(std::span<const std::uint8_t> data) noexcept;

    // Digest of everything passed to Update since construction or Reset. Pads
    // a copy of the state, so Update may continue afterwards.
    [[nodiscard]] Digest Final() const noexcept;

    void Reset() noexcept;

private:
    static constexpr std::size_t kStateWords = 8;

    void Compress(std::span<const std::uint8_t, kBlockSize> block) noexcept;

    std::array<std::uint32_t, kStateWords> m_state{};
    std::array<std::uint8_t, kBlockSize> m_buffer{};
    std::size_t m_buffered = 0;  // bytes in m_buffer, always < kBlockSize between calls
    std::uint64_t m_length = 0;  // total message length in bytes
};

[[nodiscard]] Sha256::Digest ComputeSha256(std::span<const std::uint8_t> data) noexcept;

}  // namespace pedal
