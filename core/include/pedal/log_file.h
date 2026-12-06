/*
 *  log_file.h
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

// Log files on partition 4 (settings-storage spec "Logs on partition 4"):
// the RAM log is appended to kLogFileName by core 0; when the next chunk
// would take the file past kLogFileLimit, the file becomes
// kPreviousLogFileName (replacing the older one) and a new file starts.
//
// No allocation; core 0.

#pragma once

#include <pedal/limits.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace pedal {

inline constexpr std::string_view kLogFileName = "pedal.log";
inline constexpr std::string_view kPreviousLogFileName = "pedal.1.log";

// Size limit of one log file; with the previous file the log takes at most
// twice this on partition 4.
inline constexpr std::uint64_t kLogFileLimit = 1 * kMiB;

// How often the RAM log is written out while text is pending. A flush ends
// with f_sync, so text older than this survives a crash or power loss.
inline constexpr std::chrono::milliseconds kLogFlushInterval{1000};

// The current file must be rotated before `bytes` more are appended. An empty
// file is never rotated, so a chunk larger than the limit still gets written.
[[nodiscard]] constexpr bool LogNeedsRotation(std::uint64_t fileSize, std::size_t bytes,
                                              std::uint64_t limit = kLogFileLimit) noexcept {
    return fileSize > 0 && fileSize + bytes > limit;
}

// The RAM log should be written out now: text is pending, and the flush
// interval has passed or the RAM ring is at least half full.
[[nodiscard]] bool LogFlushDue(std::optional<std::chrono::milliseconds> lastFlush,
                               std::chrono::milliseconds now, std::size_t pending,
                               std::size_t capacity) noexcept;

// Writes "[log] <lost> bytes lost\n" into out, for text the RAM ring
// overwrote before it was flushed; returns the length, 0 if out is too small.
[[nodiscard]] std::size_t FormatLostLogMarker(std::uint64_t lost, std::span<char> out) noexcept;

}  // namespace pedal
