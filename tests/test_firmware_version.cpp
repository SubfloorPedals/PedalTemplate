/*
 *  test_firmware_version.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-08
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
#include <pedal/firmware_version.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string_view>

using pedal::FirmwareVersion;

namespace {

constexpr std::uint32_t kPacked123 = 0x0102'0003;
constexpr std::uint32_t kPackedMax = 0xFFFF'FFFF;
constexpr std::uint8_t kMaxByte = 255;
constexpr std::uint16_t kMaxPatch = 65535;

}  // namespace

TEST_CASE("firmware versions pack major, minor and patch into 8, 8 and 16 bits") {
    static_assert(pedal::PackVersion({.major = 1, .minor = 2, .patch = 3}) == kPacked123);
    static_assert(pedal::UnpackVersion(kPacked123) ==
                  FirmwareVersion{.major = 1, .minor = 2, .patch = 3});
    static_assert(pedal::PackVersion({.major = kMaxByte, .minor = kMaxByte, .patch = kMaxPatch}) ==
                  kPackedMax);
    CHECK(pedal::FormatVersion(kPacked123) == "1.2.3");
    CHECK(pedal::FormatVersion(kPackedMax) == "255.255.65535");
    CHECK(pedal::FormatVersion(0) == "0.0.0");
}

TEST_CASE("firmware versions parse from major.minor.patch") {
    CHECK(pedal::ParseVersion("1.2.3") == std::optional<std::uint32_t>{kPacked123});
    CHECK(pedal::ParseVersion("255.255.65535") == std::optional<std::uint32_t>{kPackedMax});
    CHECK(pedal::ParseVersion("0.0.0") == std::optional<std::uint32_t>{0});
    for (const std::string_view text :
         {"", "1", "1.2", "1.2.", "1.2.3.", "1.2.3.4", "256.0.0", "0.256.0", "0.0.65536", "-1.0.0",
          "+1.0.0", " 1.2.3", "1.2.3 ", "1..3", "a.b.c", "99999999999.0.0"}) {
        CAPTURE(text);
        CHECK_FALSE(pedal::ParseVersion(text).has_value());
    }
}
