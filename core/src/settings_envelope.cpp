/*
 *  settings_envelope.cpp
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

#include <pedal/settings_envelope.h>

#include <pedal/crc32.h>

#include <pedal/json_options.h>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include <array>
#include <charconv>
#include <memory>
#include <utility>

namespace pedal {

// Reflected by Glaze, which needs types with linkage: not in an anonymous namespace.
namespace detail {

// Read first, on its own: a later format may change the rest of the envelope.
struct FormatProbe {
    std::uint32_t format = 0;
};

// Members in the order they are written.
struct Envelope {
    std::uint32_t format = kSettingsFormat;
    std::uint64_t generation = 0;
    std::string crc32;
    glz::raw_json payload;
};

}  // namespace detail

namespace {

constexpr std::size_t kCrcHexDigits = 8;
constexpr int kHexBase = 16;

std::string FormatCrc(std::uint32_t crc) {
    std::array<char, kCrcHexDigits> digits{};
    // Cannot fail: eight hex digits hold any 32-bit value.
    const auto result = std::to_chars(digits.data(), std::to_address(digits.end()), crc, kHexBase);
    const std::string_view written{digits.data(), result.ptr};
    // to_chars writes no leading zeros.
    return std::string(kCrcHexDigits - written.size(), '0').append(written);
}

std::optional<std::uint32_t> ParseCrc(std::string_view text) {
    if (text.size() != kCrcHexDigits) {
        return std::nullopt;
    }
    std::uint32_t crc = 0;
    const char* const last = std::to_address(text.end());
    const auto [end, error] = std::from_chars(text.data(), last, crc, kHexBase);
    if (error != std::errc{} || end != last) {
        return std::nullopt;
    }
    return crc;
}

}  // namespace

std::expected<std::string, SaveError> WriteSettingsDocument(const SettingsPayload& payload,
                                                            std::uint64_t generation,
                                                            const SettingsLimits& limits) {
    if (payload.presets.size() > limits.maxPresets) {
        return std::unexpected(SaveError::TooManyPresets);
    }
    detail::Envelope envelope{
        .format = kSettingsFormat, .generation = generation, .crc32 = {}, .payload = {}};
    if (glz::write_json(payload, envelope.payload.str)) {
        return std::unexpected(SaveError::Serialization);
    }
    envelope.crc32 = FormatCrc(ComputeCrc32(envelope.payload.str));
    std::string document;
    if (glz::write_json(envelope, document)) {
        return std::unexpected(SaveError::Serialization);
    }
    if (document.size() > limits.maxDocumentSize) {
        return std::unexpected(SaveError::DocumentTooLarge);
    }
    return document;
}

std::expected<std::string, SaveError> SavePreset(SettingsPayload& payload, Preset preset,
                                                 std::uint64_t generation,
                                                 const SettingsLimits& limits) {
    // Work on a copy and commit only when the whole document is accepted.
    SettingsPayload candidate = payload;
    const auto existing = std::ranges::find(candidate.presets, preset.id, &Preset::id);
    if (existing != candidate.presets.end()) {
        *existing = std::move(preset);
    } else {
        candidate.presets.push_back(std::move(preset));
    }
    auto document = WriteSettingsDocument(candidate, generation, limits);
    if (document) {
        payload = std::move(candidate);
    }
    return document;
}

LoadResult ReadSettingsDocument(std::string_view text) {
    if (text.size() > kMaxSettingsDocumentSize) {
        return std::unexpected(LoadError::TooLarge);
    }
    detail::FormatProbe probe{};
    if (glz::read<kTolerantRead>(probe, text)) {
        return std::unexpected(LoadError::Malformed);
    }
    if (probe.format != kSettingsFormat) {
        return std::unexpected(LoadError::UnsupportedFormat);
    }
    detail::Envelope envelope{};
    if (glz::read<kTolerantRead>(envelope, text)) {
        return std::unexpected(LoadError::Malformed);
    }
    const std::optional<std::uint32_t> crc = ParseCrc(envelope.crc32);
    if (!crc) {
        return std::unexpected(LoadError::Malformed);
    }
    if (*crc != ComputeCrc32(envelope.payload.str)) {
        return std::unexpected(LoadError::BadChecksum);
    }
    SettingsDocument document{.generation = envelope.generation, .payload = {}};
    if (glz::read<kTolerantRead>(document.payload, envelope.payload.str)) {
        return std::unexpected(LoadError::BadPayload);
    }
    return document;
}

std::optional<SettingsLocation> SelectSettingsDocument(const LoadResult& first,
                                                       const LoadResult& second) {
    if (!first && !second) {
        return std::nullopt;
    }
    if (first && (!second || first->generation >= second->generation)) {
        return SettingsLocation{.file = SettingsFile::First, .generation = first->generation};
    }
    return SettingsLocation{.file = SettingsFile::Second, .generation = second->generation};
}

SettingsLocation PlanSettingsSave(std::optional<SettingsLocation> newest) {
    if (!newest) {
        return SettingsLocation{.file = SettingsFile::First, .generation = 1};
    }
    // 64-bit generation: at one save per 2 s it does not wrap.
    return SettingsLocation{
        .file = newest->file == SettingsFile::First ? SettingsFile::Second : SettingsFile::First,
        .generation = newest->generation + 1};
}

const char* LoadErrorName(LoadError error) noexcept {
    switch (error) {
        case LoadError::TooLarge:
            return "too large";
        case LoadError::Malformed:
            return "malformed";
        case LoadError::UnsupportedFormat:
            return "unsupported format";
        case LoadError::BadChecksum:
            return "bad checksum";
        case LoadError::BadPayload:
            return "bad payload";
    }
    return "?";  // not reached: every enumerator is handled above
}

const char* SaveErrorName(SaveError error) noexcept {
    switch (error) {
        case SaveError::TooManyPresets:
            return "too many presets";
        case SaveError::DocumentTooLarge:
            return "document too large";
        case SaveError::Serialization:
            return "serialization failed";
    }
    return "?";  // not reached: every enumerator is handled above
}

}  // namespace pedal
