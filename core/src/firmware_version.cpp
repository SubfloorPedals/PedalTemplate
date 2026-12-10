/*
 *  firmware_version.cpp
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

#include <pedal/firmware_version.h>

#include <charconv>
#include <iterator>
#include <limits>
#include <memory>
#include <system_error>

namespace pedal {

namespace {

// Reads one decimal field up to max from the front of text and drops it.
std::optional<std::uint32_t> TakeField(std::string_view& text, std::uint32_t max) noexcept {
    std::uint32_t value = 0;
    const char* const first = text.data();
    const auto [next, error] = std::from_chars(first, std::to_address(text.end()), value);
    if (error != std::errc{} || value > max) {
        return std::nullopt;
    }
    text.remove_prefix(static_cast<std::size_t>(std::distance(first, next)));
    return value;
}

bool TakeDot(std::string_view& text) noexcept {
    if (text.empty() || text.front() != '.') {
        return false;
    }
    text.remove_prefix(1);
    return true;
}

}  // namespace

std::optional<std::uint32_t> ParseVersion(std::string_view text) noexcept {
    constexpr std::uint32_t kMaxByte = std::numeric_limits<std::uint8_t>::max();
    constexpr std::uint32_t kMaxPatch = std::numeric_limits<std::uint16_t>::max();
    const std::optional<std::uint32_t> major = TakeField(text, kMaxByte);
    if (!major || !TakeDot(text)) {
        return std::nullopt;
    }
    const std::optional<std::uint32_t> minor = TakeField(text, kMaxByte);
    if (!minor || !TakeDot(text)) {
        return std::nullopt;
    }
    const std::optional<std::uint32_t> patch = TakeField(text, kMaxPatch);
    if (!patch || !text.empty()) {
        return std::nullopt;
    }
    return PackVersion(FirmwareVersion{.major = static_cast<std::uint8_t>(*major),
                                       .minor = static_cast<std::uint8_t>(*minor),
                                       .patch = static_cast<std::uint16_t>(*patch)});
}

std::string FormatVersion(std::uint32_t packed) {
    const FirmwareVersion version = UnpackVersion(packed);
    std::string text = std::to_string(version.major);
    text += '.';
    text += std::to_string(version.minor);
    text += '.';
    text += std::to_string(version.patch);
    return text;
}

}  // namespace pedal
