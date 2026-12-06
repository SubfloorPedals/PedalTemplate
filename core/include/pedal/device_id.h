/*
 *  device_id.h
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

// 64-bit device ID the pedal reports on the USB link (design D8, D11):
// upper 32 bits vendor, lower 32 bits device type, 0xmmmmmmmmdddddddd. In JSON
// it travels as "0x" plus 16 hex digits, because JSON numbers above 2^53 lose
// precision in common parsers. Header-only and constexpr, no allocation.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace pedal {

inline constexpr std::size_t kDeviceIdTextLength = 18;  // "0x" + 16 hex digits

struct DeviceIdText {
    std::array<char, kDeviceIdTextLength + 1> chars{};  // NUL-terminated

    [[nodiscard]] constexpr std::string_view View() const {
        return {chars.data(), kDeviceIdTextLength};
    }
    [[nodiscard]] constexpr const char* CStr() const { return chars.data(); }
};

struct DeviceId {
    std::uint32_t vendor = 0;  // 0: development builds
    std::uint32_t deviceType = 0;

    static constexpr unsigned kVendorShift = 32;

    [[nodiscard]] constexpr std::uint64_t Value() const {
        return (std::uint64_t{vendor} << kVendorShift) | deviceType;
    }

    [[nodiscard]] static constexpr DeviceId FromValue(std::uint64_t value) {
        return DeviceId{.vendor = static_cast<std::uint32_t>(value >> kVendorShift),
                        .deviceType = static_cast<std::uint32_t>(value)};
    }

    [[nodiscard]] constexpr bool IsDevelopment() const { return vendor == 0; }

    friend constexpr bool operator==(const DeviceId&, const DeviceId&) = default;
};

[[nodiscard]] constexpr DeviceIdText FormatDeviceId(DeviceId id) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr unsigned kNibbleBits = 4;
    constexpr unsigned kBitsPerByte = 8;
    constexpr std::uint64_t kNibbleMask = 0xF;
    constexpr std::size_t kPrefixLength = 2;

    DeviceIdText text{};
    std::get<0>(text.chars) = '0';
    std::get<1>(text.chars) = 'x';
    const std::uint64_t value = id.Value();
    const auto digits =
        std::span{text.chars}.subspan<kPrefixLength, kDeviceIdTextLength - kPrefixLength>();
    unsigned shift = sizeof(value) * kBitsPerByte;
    for (char& digit : digits) {  // most significant nibble first
        shift -= kNibbleBits;
        // The index is masked to 0..15.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
        digit = kDigits[(value >> shift) & kNibbleMask];
    }
    return text;
}

}  // namespace pedal
