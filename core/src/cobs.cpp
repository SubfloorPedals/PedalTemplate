/*
 *  cobs.cpp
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

#include <pedal/cobs.h>

namespace pedal {

namespace {

constexpr std::uint8_t kFullBlockCode = 0xFF;  // 254 data bytes, no implied zero

}  // namespace

CobsEncoder::CobsEncoder(std::span<std::uint8_t> out) noexcept : m_out(out) {
    // Reserve the first code byte; Reserve marks the encoder failed if out is empty.
    static_cast<void>(Reserve());
}

bool CobsEncoder::Emit(std::size_t index, std::uint8_t value) noexcept {
    if (index >= m_out.size()) {
        m_ok = false;
        return false;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): checked above
    m_out[index] = value;
    return true;
}

bool CobsEncoder::Reserve() noexcept {
    if (m_position >= m_out.size()) {
        m_ok = false;
        return false;
    }
    m_codeIndex = m_position++;
    m_code = 1;
    m_blockClosed = false;
    return true;
}

bool CobsEncoder::Put(std::span<const std::uint8_t> data) noexcept {
    for (const std::uint8_t byte : data) {
        if (!m_ok) {
            return false;
        }
        // A full block ended on the previous byte; this byte starts a new one.
        if (m_blockClosed && !Reserve()) {
            return false;
        }
        if (byte == 0) {
            // The zero is implied by ending the block.
            if (!Emit(m_codeIndex, m_code) || !Reserve()) {
                return false;
            }
            continue;
        }
        if (!Emit(m_position++, byte)) {
            return false;
        }
        if (++m_code == kFullBlockCode) {
            if (!Emit(m_codeIndex, m_code)) {
                return false;
            }
            // Reserve lazily: a full block at the very end needs no further code byte.
            m_blockClosed = true;
        }
    }
    return m_ok;
}

std::optional<std::size_t> CobsEncoder::Finish() noexcept {
    if (!m_ok) {
        return std::nullopt;
    }
    if (!m_blockClosed && !Emit(m_codeIndex, m_code)) {
        return std::nullopt;
    }
    return m_position;
}

std::optional<std::size_t> CobsEncode(std::span<const std::uint8_t> data,
                                      std::span<std::uint8_t> out) noexcept {
    CobsEncoder encoder{out};
    if (!encoder.Put(data)) {
        return std::nullopt;
    }
    return encoder.Finish();
}

std::expected<std::size_t, CobsError> CobsDecode(std::span<const std::uint8_t> encoded,
                                                 std::span<std::uint8_t> out) noexcept {
    if (encoded.empty()) {
        return std::unexpected(CobsError::Truncated);
    }
    auto output = out.begin();
    const auto write = [&](std::uint8_t value) {
        if (output == out.end()) {
            return false;
        }
        *output++ = value;
        return true;
    };

    auto input = encoded.begin();
    while (input != encoded.end()) {
        const std::uint8_t code = *input++;
        if (code == 0) {
            return std::unexpected(CobsError::ZeroByte);
        }
        for (std::uint8_t i = 1; i < code; ++i) {
            if (input == encoded.end()) {
                return std::unexpected(CobsError::Truncated);
            }
            const std::uint8_t byte = *input++;
            if (byte == 0) {
                return std::unexpected(CobsError::ZeroByte);
            }
            if (!write(byte)) {
                return std::unexpected(CobsError::OutputTooSmall);
            }
        }
        // Every block but a full one ends with an implied zero, except the last.
        if (code != kFullBlockCode && input != encoded.end() && !write(0)) {
            return std::unexpected(CobsError::OutputTooSmall);
        }
    }
    return static_cast<std::size_t>(output - out.begin());
}

}  // namespace pedal
