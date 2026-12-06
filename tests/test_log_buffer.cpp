/*
 *  test_log_buffer.cpp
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
#include <pedal/log_buffer.h>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

using pedal::LogBuffer;

namespace {

constexpr std::size_t kCapacity = 8;

void Write(LogBuffer& buffer, std::string_view text) {
    buffer.Write(std::span<const char>(text.data(), text.size()));
}

std::string DrainAll(LogBuffer& buffer) {
    std::array<char, kCapacity * 2> out{};
    const std::size_t count = buffer.Drain(out);
    return {out.data(), count};
}

}  // namespace

TEST_CASE("text written to the log buffer drains back in order") {
    std::array<char, kCapacity> storage{};
    LogBuffer buffer(storage);
    Write(buffer, "abc");
    Write(buffer, "de");
    CHECK(buffer.Pending() == 5);
    CHECK(DrainAll(buffer) == "abcde");
    CHECK(buffer.Pending() == 0);
    CHECK(buffer.TakeLostBytes() == 0);
}

TEST_CASE("a small drain buffer takes the oldest text first") {
    std::array<char, kCapacity> storage{};
    LogBuffer buffer(storage);
    Write(buffer, "abcdef");
    std::array<char, 4> out{};
    REQUIRE(buffer.Drain(out) == out.size());
    CHECK(std::string_view(out.data(), out.size()) == "abcd");
    CHECK(DrainAll(buffer) == "ef");
}

TEST_CASE("text wraps around the end of the storage") {
    std::array<char, kCapacity> storage{};
    LogBuffer buffer(storage);
    Write(buffer, "abcdef");
    CHECK(DrainAll(buffer) == "abcdef");
    Write(buffer, "ghijkl");  // starts at index 6, wraps
    CHECK(DrainAll(buffer) == "ghijkl");
    CHECK(buffer.TakeLostBytes() == 0);
}

TEST_CASE("a full log buffer overwrites the oldest text and counts the loss") {
    std::array<char, kCapacity> storage{};
    LogBuffer buffer(storage);
    Write(buffer, "abcdef");
    Write(buffer, "ghij");  // 10 bytes into 8: "ab" lost
    CHECK(buffer.Pending() == kCapacity);
    CHECK(DrainAll(buffer) == "cdefghij");
    CHECK(buffer.TakeLostBytes() == 2);
    CHECK(buffer.TakeLostBytes() == 0);  // reported once
}

TEST_CASE("text longer than the buffer keeps only its end") {
    std::array<char, kCapacity> storage{};
    LogBuffer buffer(storage);
    Write(buffer, "xy");
    Write(buffer, "0123456789");
    CHECK(DrainAll(buffer) == "23456789");
    CHECK(buffer.TakeLostBytes() == 4);  // "xy" and "01"
}

TEST_CASE("a log buffer without storage loses everything") {
    LogBuffer buffer(std::span<char>{});
    Write(buffer, "abc");
    CHECK(buffer.Capacity() == 0);
    CHECK(buffer.Pending() == 0);
    CHECK(DrainAll(buffer).empty());
    CHECK(buffer.TakeLostBytes() == 3);
}
