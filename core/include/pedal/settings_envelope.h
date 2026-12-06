/*
 *  settings_envelope.h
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

// Settings document envelope and the double-file rule (design D10):
//
//   {"format":1,"generation":42,"crc32":"9a3c11f0","payload":{...}}
//
// The CRC32 (lower-case hex) covers the exact payload text. Each save goes to
// the file that does not hold the newest valid document, with the generation
// incremented; a load takes the valid document with the highest generation.
// File I/O stays in the framework: these functions work on text.

#pragma once

#include <pedal/limits.h>
#include <pedal/settings.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace pedal {

inline constexpr std::uint32_t kSettingsFormat = 1;

struct SettingsLimits {
    std::size_t maxPresets = kMaxPresets;
    std::size_t maxDocumentSize = kMaxSettingsDocumentSize;
};

enum class SaveError : std::uint8_t {
    TooManyPresets,
    DocumentTooLarge,
    Serialization,
};

// Serializes payload and wraps it. Checks the limits; nothing is returned
// for a document that exceeds them.
[[nodiscard]] std::expected<std::string, SaveError> WriteSettingsDocument(
    const SettingsPayload& payload, std::uint64_t generation, const SettingsLimits& limits = {});

// Adds preset, or replaces the one with the same id, and returns the new
// document text. On rejection payload is left exactly as it was, so nothing
// changes in memory or on the card.
[[nodiscard]] std::expected<std::string, SaveError> SavePreset(SettingsPayload& payload,
                                                               Preset preset,
                                                               std::uint64_t generation,
                                                               const SettingsLimits& limits = {});

struct SettingsDocument {
    std::uint64_t generation = 0;
    SettingsPayload payload;
};

enum class LoadError : std::uint8_t {
    TooLarge,           // above kMaxSettingsDocumentSize: not parsed at all
    Malformed,          // not JSON, truncated, or the envelope has wrong types
    UnsupportedFormat,  // missing or unknown "format"
    BadChecksum,        // the payload text does not match "crc32"
    BadPayload,         // CRC fine, but the payload does not fit the structs
};

using LoadResult = std::expected<SettingsDocument, LoadError>;

// Unknown keys are ignored and missing keys keep their defaults, at every level.
[[nodiscard]] LoadResult ReadSettingsDocument(std::string_view text);

// --- Two files -----------------------------------------------------------------

enum class SettingsFile : std::uint8_t {
    First,   // settings.0.json
    Second,  // settings.1.json
};

[[nodiscard]] constexpr std::string_view SettingsFileName(SettingsFile file) {
    return file == SettingsFile::First ? "settings.0.json" : "settings.1.json";
}

struct SettingsLocation {
    SettingsFile file = SettingsFile::First;
    std::uint64_t generation = 0;

    friend constexpr bool operator==(const SettingsLocation&, const SettingsLocation&) = default;
};

// The valid document with the higher generation; on a tie the first file.
// Nothing if neither is valid (use defaults).
[[nodiscard]] std::optional<SettingsLocation> SelectSettingsDocument(const LoadResult& first,
                                                                     const LoadResult& second);

// Where the next save goes: the other file than the newest valid document, one
// generation higher. Without a valid document: the first file, generation 1.
[[nodiscard]] SettingsLocation PlanSettingsSave(std::optional<SettingsLocation> newest);

// Names for the log.
[[nodiscard]] const char* LoadErrorName(LoadError error) noexcept;
[[nodiscard]] const char* SaveErrorName(SaveError error) noexcept;

}  // namespace pedal
