/*
 *  test_device_id.cpp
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
#include <pedal/device_id.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>

using pedal::DeviceId;

namespace {

constexpr DeviceId kExample{.vendor = 0x0000'1234, .deviceType = 0x0000'0001};
constexpr DeviceId kPassthrough{.vendor = 0, .deviceType = 1};
constexpr DeviceId kAllOnes{.vendor = 0xFFFF'FFFF, .deviceType = 0xFFFF'FFFF};
constexpr DeviceId kMixed{.vendor = 0xDEAD'BEEF, .deviceType = 0x0A0B'0C0D};

// Formatting works at compile time.
static_assert(pedal::FormatDeviceId(kExample).View() == "0x0000123400000001");

}  // namespace

TEST_CASE("device id puts the vendor in the upper and the device type in the lower 32 bits") {
    CHECK(kExample.Value() == 0x0000'1234'0000'0001ULL);
    CHECK(kAllOnes.Value() == 0xFFFF'FFFF'FFFF'FFFFULL);
    CHECK(kMixed.Value() == 0xDEAD'BEEF'0A0B'0C0DULL);
}

TEST_CASE("device id round-trips through its 64-bit value") {
    CHECK(DeviceId::FromValue(kMixed.Value()) == kMixed);
    CHECK(DeviceId::FromValue(0) == DeviceId{});
}

TEST_CASE("device id is formatted as 0x and 16 lower-case hex digits") {
    CHECK(pedal::FormatDeviceId(kExample).View() == "0x0000123400000001");
    CHECK(pedal::FormatDeviceId(kPassthrough).View() == "0x0000000000000001");
    CHECK(pedal::FormatDeviceId(kAllOnes).View() == "0xffffffffffffffff");
    CHECK(pedal::FormatDeviceId(kMixed).View() == "0xdeadbeef0a0b0c0d");
}

TEST_CASE("formatted device id is NUL-terminated for C logging APIs") {
    const auto text = pedal::FormatDeviceId(kMixed);
    CHECK(std::string_view{text.CStr()} == "0xdeadbeef0a0b0c0d");
    CHECK(text.View().size() == pedal::kDeviceIdTextLength);
}

TEST_CASE("vendor 0 marks development builds") {
    CHECK(kPassthrough.IsDevelopment());
    CHECK_FALSE(kExample.IsDevelopment());
}
