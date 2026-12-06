/*
 *  test_frame.cpp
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
#include <pedal/frame.h>

#include <pedal/cobs.h>
#include <pedal/crc32.h>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

using pedal::DecodeFrame;
using pedal::EncodeFrame;
using pedal::FrameDecoder;
using pedal::FrameError;
using pedal::FrameHeader;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kTypeSettingsGet = 0x10;
constexpr std::uint8_t kFlagResponse = 0x01;
constexpr std::uint16_t kRequestId = 0xBEEF;
constexpr FrameHeader kHeader{
    .type = kTypeSettingsGet, .flags = kFlagResponse, .requestId = kRequestId};
constexpr std::uint8_t kDelimiter = 0x00;
constexpr std::size_t kPayloadByte = 5;  // a byte inside the payload of a decoded frame
constexpr std::size_t kLateJoin = 5;     // bytes of a frame missed by a late receiver
constexpr std::uint8_t kBitFlip = 0x80;
constexpr std::size_t kOverrun = 100;
constexpr std::uint8_t kFiller = 0x55;

Bytes Text(std::string_view text) {
    return {text.begin(), text.end()};
}

Bytes Encode(const FrameHeader& header, const Bytes& payload) {
    Bytes out(pedal::kMaxEncodedFrameSize);
    const auto size = EncodeFrame(header, payload, out);
    REQUIRE(size.has_value());
    out.resize(*size);
    return out;
}

Bytes CobsDecodeBody(const Bytes& wire) {
    // Strip the two delimiters, undo COBS.
    REQUIRE(wire.size() >= 2);
    const Bytes body(wire.begin() + 1, wire.end() - 1);
    Bytes raw(body.size());
    const auto size = pedal::CobsDecode(body, raw);
    REQUIRE(size.has_value());
    raw.resize(*size);
    return raw;
}

Bytes CobsEncodeWire(const Bytes& raw) {
    Bytes out(pedal::CobsMaxEncodedSize(raw.size()));
    const auto size = pedal::CobsEncode(raw, out);
    REQUIRE(size.has_value());
    out.resize(*size);
    out.insert(out.begin(), kDelimiter);
    out.push_back(kDelimiter);
    return out;
}

// Feeds bytes one by one and collects every result the decoder reports.
std::vector<pedal::FrameResult> FeedAll(FrameDecoder& decoder, const Bytes& bytes,
                                        std::vector<Bytes>* payloads = nullptr) {
    std::vector<pedal::FrameResult> results;
    for (const std::uint8_t byte : bytes) {
        if (auto result = decoder.Push(byte)) {
            if (payloads != nullptr && result->has_value()) {
                payloads->emplace_back((*result)->payload.begin(), (*result)->payload.end());
            }
            results.push_back(*result);
        }
    }
    return results;
}

}  // namespace

// --- 6.3 frame codec --------------------------------------------------------

TEST_CASE("frame on the wire is delimiter, COBS(header, payload, CRC32), delimiter") {
    const Bytes payload = Text(R"({"level":1.0})");
    const Bytes wire = Encode(kHeader, payload);
    CHECK(wire.front() == kDelimiter);
    CHECK(wire.back() == kDelimiter);
    CHECK(std::count(wire.begin(), wire.end(), kDelimiter) == 2);

    const Bytes raw = CobsDecodeBody(wire);
    REQUIRE(raw.size() == pedal::kFrameHeaderSize + payload.size() + pedal::kFrameCrcSize);
    CHECK(raw.at(0) == kTypeSettingsGet);
    CHECK(raw.at(1) == kFlagResponse);
    CHECK(raw.at(2) == 0xEF);  // request id, little endian
    CHECK(raw.at(3) == 0xBE);
    CHECK(Bytes(raw.begin() + 4, raw.end() - 4) == payload);
    const std::uint32_t crc = pedal::ComputeCrc32(std::span{raw}.first(raw.size() - 4));
    CHECK(raw.at(raw.size() - 4) == static_cast<std::uint8_t>(crc));
    CHECK(raw.at(raw.size() - 1) == static_cast<std::uint8_t>(crc >> 24U));
}

TEST_CASE("frame round-trips header and payload") {
    for (const std::size_t size :
         {std::size_t{0}, std::size_t{1}, std::size_t{300}, pedal::kMaxPayloadSize}) {
        CAPTURE(size);
        Bytes payload(size, 0x00);  // zeros exercise COBS
        for (std::size_t i = 0; i < size; i += 3) {
            payload.at(i) = static_cast<std::uint8_t>(i);
        }
        const Bytes wire = Encode(kHeader, payload);
        const Bytes raw = CobsDecodeBody(wire);
        const auto frame = DecodeFrame(raw);
        REQUIRE(frame.has_value());
        CHECK(frame->header == kHeader);
        CHECK(Bytes(frame->payload.begin(), frame->payload.end()) == payload);
    }
}

TEST_CASE("frame encoder rejects an oversize payload and a too small buffer") {
    const Bytes tooLarge(pedal::kMaxPayloadSize + 1, 0x42);
    Bytes out(pedal::kMaxEncodedFrameSize);
    CHECK(EncodeFrame(kHeader, tooLarge, out).error() == FrameError::TooLarge);
    Bytes small(4);
    CHECK(EncodeFrame(kHeader, Text("hello"), small).error() == FrameError::OutputTooSmall);
}

TEST_CASE("frame decoder rejects a bad CRC but still reports the request id") {
    Bytes raw = CobsDecodeBody(Encode(kHeader, Text("payload")));
    raw.at(kPayloadByte) ^= 0x01U;
    const auto frame = DecodeFrame(raw);
    REQUIRE_FALSE(frame.has_value());
    CHECK(frame.error().error == FrameError::BadCrc);
    CHECK(frame.error().requestId == kRequestId);
}

TEST_CASE("frame decoder rejects frames shorter than header plus CRC") {
    const Bytes raw{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
    const auto frame = DecodeFrame(raw);
    REQUIRE_FALSE(frame.has_value());
    CHECK(frame.error().error == FrameError::TooShort);
    CHECK(frame.error().requestId == std::optional<std::uint16_t>{0x0403});
    const auto tiny = DecodeFrame(Bytes{0x01});
    REQUIRE_FALSE(tiny.has_value());
    CHECK_FALSE(tiny.error().requestId.has_value());
}

// --- 6.5 streaming decoder --------------------------------------------------

TEST_CASE("streaming decoder delivers consecutive frames fed byte by byte") {
    const auto decoder = std::make_unique<FrameDecoder>();
    const Bytes stream = [] {
        Bytes bytes = Encode(kHeader, Text("first"));
        const Bytes second =
            Encode(FrameHeader{.type = 2, .flags = 0, .requestId = 7}, Text("second"));
        bytes.insert(bytes.end(), second.begin(), second.end());
        return bytes;
    }();
    std::vector<Bytes> payloads;
    const auto results = FeedAll(*decoder, stream, &payloads);
    REQUIRE(results.size() == 2);
    CHECK(results.at(0).has_value());
    CHECK(results.at(1).has_value());
    CHECK(payloads.at(0) == Text("first"));
    CHECK(payloads.at(1) == Text("second"));
}

TEST_CASE("streaming decoder resynchronizes after garbage between frames") {
    const auto decoder = std::make_unique<FrameDecoder>();
    Bytes stream = Encode(kHeader, Text("one"));
    const Bytes garbage{0x13, 0x37, 0xC0, 0xDE, 0x42};  // no delimiter inside
    stream.insert(stream.end(), garbage.begin(), garbage.end());
    const Bytes second = Encode(kHeader, Text("two"));
    stream.insert(stream.end(), second.begin(), second.end());

    std::vector<Bytes> payloads;
    const auto results = FeedAll(*decoder, stream, &payloads);
    REQUIRE(results.size() == 3);
    CHECK(results.at(0).has_value());
    CHECK_FALSE(results.at(1).has_value());  // the garbage, reported once
    CHECK(results.at(2).has_value());
    REQUIRE(payloads.size() == 2);
    CHECK(payloads.at(1) == Text("two"));
}

TEST_CASE("streaming decoder starts cleanly in the middle of a frame") {
    const auto decoder = std::make_unique<FrameDecoder>();
    const Bytes first = Encode(kHeader, Text("cut off"));
    Bytes stream(first.begin() + kLateJoin, first.end());  // connected late
    const Bytes second = Encode(kHeader, Text("whole"));
    stream.insert(stream.end(), second.begin(), second.end());
    std::vector<Bytes> payloads;
    const auto results = FeedAll(*decoder, stream, &payloads);
    REQUIRE_FALSE(results.empty());
    CHECK(results.back().has_value());
    CHECK(payloads.back() == Text("whole"));
}

TEST_CASE("streaming decoder ignores empty frames between delimiters") {
    const auto decoder = std::make_unique<FrameDecoder>();
    const Bytes stream(10, kDelimiter);
    CHECK(FeedAll(*decoder, stream).empty());
}

TEST_CASE("streaming decoder reports a corrupted frame with its request id") {
    const auto decoder = std::make_unique<FrameDecoder>();
    Bytes raw = CobsDecodeBody(Encode(kHeader, Text("payload")));
    raw.at(kPayloadByte + 1) ^= kBitFlip;
    const auto results = FeedAll(*decoder, CobsEncodeWire(raw));
    REQUIRE(results.size() == 1);
    REQUIRE_FALSE(results.at(0).has_value());
    CHECK(results.at(0).error().error == FrameError::BadCrc);
    CHECK(results.at(0).error().requestId == kRequestId);
}

TEST_CASE("streaming decoder reports invalid COBS") {
    const auto decoder = std::make_unique<FrameDecoder>();
    const Bytes stream{kDelimiter, 0x09, 0x11, 0x22, kDelimiter};  // code says 8 bytes follow
    const auto results = FeedAll(*decoder, stream);
    REQUIRE(results.size() == 1);
    CHECK(results.at(0).error().error == FrameError::BadEncoding);
}

TEST_CASE("streaming decoder discards an oversize frame and recovers") {
    const auto decoder = std::make_unique<FrameDecoder>();
    Bytes stream(pedal::kMaxEncodedFrameSize + kOverrun, kFiller);
    stream.push_back(kDelimiter);
    const Bytes good = Encode(kHeader, Text("after"));
    stream.insert(stream.end(), good.begin(), good.end());
    std::vector<Bytes> payloads;
    const auto results = FeedAll(*decoder, stream, &payloads);
    REQUIRE(results.size() == 2);
    CHECK(results.at(0).error().error == FrameError::TooLarge);
    CHECK(results.at(1).has_value());
    CHECK(payloads.back() == Text("after"));
}

TEST_CASE("streaming decoder accepts a frame with the largest payload") {
    const auto decoder = std::make_unique<FrameDecoder>();
    const Bytes payload(pedal::kMaxPayloadSize, 0xA5);
    std::vector<Bytes> payloads;
    const auto results = FeedAll(*decoder, Encode(kHeader, payload), &payloads);
    REQUIRE(results.size() == 1);
    CHECK(results.at(0).has_value());
    CHECK(payloads.at(0) == payload);
}
