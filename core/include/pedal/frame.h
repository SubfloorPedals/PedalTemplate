/*
 *  frame.h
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

// USB link framing (design D11). On the wire every frame is
//
//   0x00 | COBS( type u8 | flags u8 | request_id u16 | payload | crc32 u32 ) | 0x00
//
// little endian, with the CRC32 over header and payload. The leading delimiter
// ends whatever garbage preceded the frame, so a receiver resynchronizes
// before every frame; empty frames between delimiters are ignored.
//
// No allocation, no exceptions. FrameDecoder holds its buffers inline (about
// 16 KiB), so the framework keeps one instance in static storage.

#pragma once

#include <pedal/cobs.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace pedal {

inline constexpr std::size_t kFrameHeaderSize = 4;
inline constexpr std::size_t kFrameCrcSize = 4;
inline constexpr std::size_t kMaxFrameSize = 8 * 1024;  // decoded: header, payload, CRC
inline constexpr std::size_t kMaxPayloadSize = kMaxFrameSize - kFrameHeaderSize - kFrameCrcSize;
// Largest frame on the wire, both delimiters included.
inline constexpr std::size_t kMaxEncodedFrameSize = CobsMaxEncodedSize(kMaxFrameSize) + 2;

struct FrameHeader {
    std::uint8_t type = 0;
    std::uint8_t flags = 0;
    std::uint16_t requestId = 0;  // 0 is reserved for unsolicited messages (hello)

    friend constexpr bool operator==(const FrameHeader&, const FrameHeader&) = default;
};

struct FrameView {
    FrameHeader header;
    std::span<const std::uint8_t> payload;  // points into the decoder's buffer
};

enum class FrameError : std::uint8_t {
    TooLarge,        // payload or frame exceeds kMaxPayloadSize / kMaxFrameSize
    OutputTooSmall,  // the encode buffer cannot hold the frame
    BadEncoding,     // invalid COBS
    TooShort,        // fewer bytes than header plus CRC
    BadCrc,          // corrupted frame
};

struct FrameFailure {
    FrameError error = FrameError::BadEncoding;
    // Request id of a rejected frame, if enough bytes arrived to read it, so the
    // pedal can name it in its error response.
    std::optional<std::uint16_t> requestId;
};

using FrameResult = std::expected<FrameView, FrameFailure>;

// Writes one complete frame, delimiters included. Returns the bytes written.
[[nodiscard]] std::expected<std::size_t, FrameError> EncodeFrame(
    const FrameHeader& header, std::span<const std::uint8_t> payload,
    std::span<std::uint8_t> out) noexcept;

// Parses an already COBS-decoded frame: size, CRC32 and header.
[[nodiscard]] FrameResult DecodeFrame(std::span<const std::uint8_t> raw) noexcept;

// Byte-stream decoder for the receive path on core 0.
class FrameDecoder {
public:
    // Feeds one received byte. Returns a result when a delimiter ends a
    // non-empty frame: the frame, or why it was rejected. A returned payload
    // view stays valid until the next call.
    [[nodiscard]] std::optional<FrameResult> Push(std::uint8_t byte) noexcept;

    // Drops a partly received frame, e.g. after the host closed the port.
    void Reset() noexcept {
        m_length = 0;
        m_overflow = false;
    }

private:
    std::array<std::uint8_t, CobsMaxEncodedSize(kMaxFrameSize)> m_encoded{};
    std::array<std::uint8_t, kMaxFrameSize> m_decoded{};
    std::size_t m_length = 0;  // bytes in m_encoded
    bool m_overflow = false;   // current frame is too large; skip to the next delimiter
};

}  // namespace pedal
