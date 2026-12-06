/*
 *  cobs.h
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

// Consistent Overhead Byte Stuffing (Cheshire and Baker, 1999). The encoded
// data contains no 0x00 byte, so 0x00 can delimit frames on the USB link
// (design D11). Callers provide the buffers; nothing allocates or throws.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace pedal {

// Worst case: one code byte per 254 data bytes, plus one.
[[nodiscard]] constexpr std::size_t CobsMaxEncodedSize(std::size_t dataSize) {
    constexpr std::size_t kMaxBlockData = 254;
    return dataSize + (dataSize / kMaxBlockData) + 1;
}

// Encodes data passed in pieces, so a frame's header, payload and CRC can be
// encoded without first copying them into one buffer.
class CobsEncoder {
public:
    explicit CobsEncoder(std::span<std::uint8_t> out) noexcept;

    // False once the output buffer is too small; the encoder then stays failed.
    bool Put(std::span<const std::uint8_t> data) noexcept;

    // Completes the last block. Returns the encoded size (without delimiter).
    [[nodiscard]] std::optional<std::size_t> Finish() noexcept;

private:
    bool Emit(std::size_t index, std::uint8_t value) noexcept;
    bool Reserve() noexcept;

    std::span<std::uint8_t> m_out;
    std::size_t m_position = 0;   // next free output byte
    std::size_t m_codeIndex = 0;  // where the current block's code byte goes
    std::uint8_t m_code = 1;      // current block length + 1
    bool m_blockClosed = false;   // a full block ended; reserve a code byte on the next byte
    bool m_ok = true;
};

// One-shot encode. Returns the encoded size, or nothing if out is too small
// (CobsMaxEncodedSize(data.size()) always suffices).
[[nodiscard]] std::optional<std::size_t> CobsEncode(std::span<const std::uint8_t> data,
                                                    std::span<std::uint8_t> out) noexcept;

enum class CobsError : std::uint8_t {
    Truncated,       // empty input, or a code byte promises more bytes than follow
    ZeroByte,        // encoded data must not contain 0x00
    OutputTooSmall,  // decoded data does not fit into the output buffer
};

// Decodes one frame's encoded bytes (without delimiters). Returns the decoded size.
[[nodiscard]] std::expected<std::size_t, CobsError> CobsDecode(
    std::span<const std::uint8_t> encoded, std::span<std::uint8_t> out) noexcept;

}  // namespace pedal
