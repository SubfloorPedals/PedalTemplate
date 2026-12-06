/*
 *  frame.cpp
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

#include <pedal/frame.h>

#include <pedal/crc32.h>

namespace pedal {

namespace {

constexpr std::uint8_t kDelimiter = 0x00;
constexpr unsigned kBitsPerByte = 8;
constexpr std::size_t kRequestIdOffset = 2;
constexpr std::size_t kRequestIdSize = 2;

template <typename T>
constexpr T LoadLittleEndian(std::span<const std::uint8_t> bytes) {
    T value = 0;
    unsigned shift = 0;
    for (const std::uint8_t byte : bytes) {
        value = static_cast<T>(value | static_cast<T>(T{byte} << shift));
        shift += kBitsPerByte;
    }
    return value;
}

template <typename T>
constexpr std::array<std::uint8_t, sizeof(T)> StoreLittleEndian(T value) {
    std::array<std::uint8_t, sizeof(T)> bytes{};
    for (std::uint8_t& byte : bytes) {
        byte = static_cast<std::uint8_t>(value);
        value = static_cast<T>(value >> kBitsPerByte);
    }
    return bytes;
}

FrameFailure Failure(FrameError error, std::optional<std::uint16_t> requestId = std::nullopt) {
    return FrameFailure{.error = error, .requestId = requestId};
}

}  // namespace

std::expected<std::size_t, FrameError> EncodeFrame(const FrameHeader& header,
                                                   std::span<const std::uint8_t> payload,
                                                   std::span<std::uint8_t> out) noexcept {
    if (payload.size() > kMaxPayloadSize) {
        return std::unexpected(FrameError::TooLarge);
    }
    if (out.size() < 2) {
        return std::unexpected(FrameError::OutputTooSmall);
    }

    const auto requestId = StoreLittleEndian(header.requestId);
    const std::array<std::uint8_t, kFrameHeaderSize> head{
        header.type, header.flags, std::get<0>(requestId), std::get<1>(requestId)};
    Crc32 crc;
    crc.Update(head);
    crc.Update(payload);
    const auto crcBytes = StoreLittleEndian(crc.Final());

    out.front() = kDelimiter;
    // Leave room for the trailing delimiter.
    CobsEncoder encoder{out.subspan(1, out.size() - 2)};
    const bool fits = encoder.Put(head) && encoder.Put(payload) && encoder.Put(crcBytes);
    const auto encodedSize = fits ? encoder.Finish() : std::nullopt;
    if (!encodedSize) {
        return std::unexpected(FrameError::OutputTooSmall);
    }
    out.subspan(1 + *encodedSize).front() = kDelimiter;
    return *encodedSize + 2;
}

FrameResult DecodeFrame(std::span<const std::uint8_t> raw) noexcept {
    std::optional<std::uint16_t> requestId;
    if (raw.size() >= kFrameHeaderSize) {
        requestId = LoadLittleEndian<std::uint16_t>(raw.subspan(kRequestIdOffset, kRequestIdSize));
    }
    if (raw.size() > kMaxFrameSize) {
        return std::unexpected(Failure(FrameError::TooLarge, requestId));
    }
    if (raw.size() < kFrameHeaderSize + kFrameCrcSize) {
        return std::unexpected(Failure(FrameError::TooShort, requestId));
    }

    const auto covered = raw.first(raw.size() - kFrameCrcSize);
    if (LoadLittleEndian<std::uint32_t>(raw.last(kFrameCrcSize)) != ComputeCrc32(covered)) {
        return std::unexpected(Failure(FrameError::BadCrc, requestId));
    }

    return FrameView{
        .header = FrameHeader{.type = raw.front(),
                              .flags = raw.subspan(1).front(),
                              .requestId = requestId.value_or(0)},
        .payload = covered.subspan(kFrameHeaderSize),
    };
}

std::optional<FrameResult> FrameDecoder::Push(std::uint8_t byte) noexcept {
    if (byte != kDelimiter) {
        if (m_overflow) {
            return std::nullopt;
        }
        if (m_length == m_encoded.size()) {
            m_overflow = true;  // reported once, at the next delimiter
            return std::nullopt;
        }
        // Index checked above.
        // NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
        // NOLINTBEGIN(cppcoreguidelines-pro-bounds-constant-array-index)
        m_encoded[m_length++] = byte;
        // NOLINTEND(cppcoreguidelines-pro-bounds-constant-array-index)
        // NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
        return std::nullopt;
    }

    if (m_overflow) {
        Reset();
        return std::unexpected(Failure(FrameError::TooLarge));
    }
    if (m_length == 0) {
        return std::nullopt;  // empty frame, e.g. the leading delimiter
    }

    const auto decoded = CobsDecode(std::span{m_encoded}.first(m_length), m_decoded);
    m_length = 0;
    if (!decoded) {
        return std::unexpected(Failure(decoded.error() == CobsError::OutputTooSmall
                                           ? FrameError::TooLarge
                                           : FrameError::BadEncoding));
    }
    return DecodeFrame(std::span{m_decoded}.first(*decoded));
}

}  // namespace pedal
