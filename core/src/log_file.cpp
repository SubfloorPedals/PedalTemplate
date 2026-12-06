/*
 *  log_file.cpp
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

#include <pedal/log_file.h>

#include <algorithm>
#include <charconv>

namespace pedal {

bool LogFlushDue(std::optional<std::chrono::milliseconds> lastFlush, std::chrono::milliseconds now,
                 std::size_t pending, std::size_t capacity) noexcept {
    if (pending == 0) {
        return false;
    }
    return !lastFlush.has_value() || now - *lastFlush >= kLogFlushInterval ||
           pending >= capacity / 2;
}

std::size_t FormatLostLogMarker(std::uint64_t lost, std::span<char> out) noexcept {
    constexpr std::string_view kPrefix = "[log] ";
    constexpr std::string_view kSuffix = " bytes lost\n";
    if (out.size() < kPrefix.size()) {
        return 0;
    }
    auto* const begin = out.data();
    auto* const end =
        begin + out.size();  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    auto* position = std::ranges::copy(kPrefix, begin).out;
    const std::to_chars_result number = std::to_chars(position, end, lost);
    if (number.ec != std::errc{} ||
        end - number.ptr < static_cast<std::ptrdiff_t>(kSuffix.size())) {
        return 0;
    }
    position = std::ranges::copy(kSuffix, number.ptr).out;
    return static_cast<std::size_t>(position - begin);
}

}  // namespace pedal
