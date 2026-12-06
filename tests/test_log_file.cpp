/*
 *  test_log_file.cpp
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
#include <pedal/log_file.h>

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

using pedal::FormatLostLogMarker;
using pedal::kLogFileLimit;
using pedal::kLogFlushInterval;
using pedal::LogFlushDue;
using pedal::LogNeedsRotation;
using std::chrono::milliseconds;

namespace {

constexpr std::size_t kChunk = 4096;
constexpr std::size_t kRing = 65536;
constexpr std::uint64_t kLost = 1234;
constexpr std::size_t kRoomy = 64;
constexpr std::size_t kTooSmallForNumber = 8;
// "[log] 18446744073709551615" fits, the suffix does not.
constexpr std::size_t kNoRoomForSuffix = 26;

}  // namespace

TEST_CASE("the log rotates when the next chunk would pass the limit") {
    CHECK_FALSE(LogNeedsRotation(0, kChunk));
    CHECK_FALSE(LogNeedsRotation(kLogFileLimit - kChunk, kChunk));
    CHECK(LogNeedsRotation(kLogFileLimit - kChunk + 1, kChunk));
    CHECK(LogNeedsRotation(kLogFileLimit, 1));
}

TEST_CASE("an empty log file is never rotated, even for a huge chunk") {
    CHECK_FALSE(LogNeedsRotation(0, static_cast<std::size_t>(kLogFileLimit) * 2));
}

TEST_CASE("the RAM log is flushed once per interval while text is pending") {
    CHECK_FALSE(LogFlushDue(std::nullopt, milliseconds{0}, 0, kRing));
    CHECK(LogFlushDue(std::nullopt, milliseconds{0}, 1, kRing));
    CHECK_FALSE(LogFlushDue(milliseconds{0}, kLogFlushInterval - milliseconds{1}, 1, kRing));
    CHECK(LogFlushDue(milliseconds{0}, kLogFlushInterval, 1, kRing));
    CHECK_FALSE(LogFlushDue(milliseconds{0}, kLogFlushInterval, 0, kRing));
}

TEST_CASE("a half-full RAM log is flushed before the interval") {
    CHECK(LogFlushDue(milliseconds{0}, milliseconds{1}, kRing / 2, kRing));
    CHECK_FALSE(LogFlushDue(milliseconds{0}, milliseconds{1}, (kRing / 2) - 1, kRing));
}

TEST_CASE("the lost-text marker names the lost byte count") {
    std::array<char, kRoomy> out{};
    const std::size_t length = FormatLostLogMarker(kLost, out);
    CHECK(std::string_view(out.data(), length) == "[log] 1234 bytes lost\n");
}

TEST_CASE("the lost-text marker is left out when it does not fit") {
    std::array<char, kTooSmallForNumber> tiny{};
    CHECK(FormatLostLogMarker(kLost, tiny) == 0);
    std::array<char, 3> tinier{};
    CHECK(FormatLostLogMarker(kLost, tinier) == 0);
    std::array<char, kNoRoomForSuffix> exact{};
    CHECK(FormatLostLogMarker(std::numeric_limits<std::uint64_t>::max(), exact) == 0);
}
