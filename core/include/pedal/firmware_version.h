/*
 *  firmware_version.h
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

// Packed semantic version of a firmware image (design D3, D5): the boot state
// stores it per slot, update.begin carries it as "major.minor.patch". It is
// informational: nothing decides on it.
//
//   bits 31..24 major, 23..16 minor, 15..0 patch
//
// Core 0 (FormatVersion allocates).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pedal {

struct FirmwareVersion {
    std::uint8_t major = 0;
    std::uint8_t minor = 0;
    std::uint16_t patch = 0;

    friend constexpr bool operator==(const FirmwareVersion&, const FirmwareVersion&) = default;
};

inline constexpr unsigned kVersionMajorShift = 24;
inline constexpr unsigned kVersionMinorShift = 16;
inline constexpr std::uint32_t kVersionByteMask = 0xFF;
inline constexpr std::uint32_t kVersionPatchMask = 0xFFFF;

[[nodiscard]] constexpr std::uint32_t PackVersion(FirmwareVersion version) noexcept {
    return (std::uint32_t{version.major} << kVersionMajorShift) |
           (std::uint32_t{version.minor} << kVersionMinorShift) | version.patch;
}

[[nodiscard]] constexpr FirmwareVersion UnpackVersion(std::uint32_t packed) noexcept {
    return FirmwareVersion{
        .major = static_cast<std::uint8_t>((packed >> kVersionMajorShift) & kVersionByteMask),
        .minor = static_cast<std::uint8_t>((packed >> kVersionMinorShift) & kVersionByteMask),
        .patch = static_cast<std::uint16_t>(packed & kVersionPatchMask)};
}

// "1.2.3": three decimal numbers without signs or leading '+', each within
// its field (major and minor up to 255, patch up to 65535). Nothing otherwise.
[[nodiscard]] std::optional<std::uint32_t> ParseVersion(std::string_view text) noexcept;

// "1.2.3"
[[nodiscard]] std::string FormatVersion(std::uint32_t packed);

}  // namespace pedal
