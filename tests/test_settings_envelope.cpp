/*
 *  test_settings_envelope.cpp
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
#include <pedal/settings_envelope.h>

#include <pedal/crc32.h>

#include <glaze/json/read.hpp>

#include <doctest/doctest.h>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

using pedal::LoadError;
using pedal::LoadResult;
using pedal::Preset;
using pedal::SaveError;
using pedal::SettingsDocument;
using pedal::SettingsFile;
using pedal::SettingsLimits;
using pedal::SettingsLocation;
using pedal::SettingsPayload;

// Reflected by Glaze, which needs types with linkage: not in the anonymous namespace.
namespace settings_envelope_test {

struct EnvelopeFields {
    std::uint32_t format = 0;
    std::uint64_t generation = 0;
    std::string crc32;
    glz::raw_json payload;
};

}  // namespace settings_envelope_test

using settings_envelope_test::EnvelopeFields;

namespace {

constexpr std::uint64_t kGeneration = 42;
constexpr std::uint64_t kOlderGeneration = 41;
constexpr float kGain = 70.0F;
constexpr float kPresetGain = 30.0F;
constexpr std::uint32_t kSongA = 2;
constexpr std::uint32_t kSongB = 7;
constexpr std::size_t kCrcHexDigits = 8;
constexpr std::size_t kSmallPresetLimit = 3;
constexpr std::size_t kLongNameLength = 600;
constexpr std::size_t kSmallDocumentLimit = 1024;

EnvelopeFields Fields(std::string_view document) {
    EnvelopeFields fields{};
    REQUIRE_FALSE(glz::read<glz::opts{.error_on_unknown_keys = false}>(fields, document));
    return fields;
}

std::string Hex(std::uint32_t value) {
    return std::format("{:08x}", value);
}

std::string Document(std::string_view payload, std::string_view crc,
                     std::string_view format = "1") {
    return std::string{R"({"format":)"} + std::string{format} + R"(,"generation":42,"crc32":")" +
           std::string{crc} + R"(","payload":)" + std::string{payload} + "}";
}

SettingsPayload Example() {
    SettingsPayload payload{};
    payload.framework.bypass.engaged = true;
    payload.framework.controls["gain"] = kGain;
    payload.framework.activePreset = kSongA;
    payload.framework.modified = true;
    payload.effect = std::string{R"({"schema":1,"level":1.0})"};
    payload.presets.push_back(Preset{.id = kSongA,
                                     .name = "Song A",
                                     .controls = {{"gain", kPresetGain}},
                                     .effect = std::string{R"({"schema":1,"level":0.8})"}});
    return payload;
}

std::string Written(const SettingsPayload& payload, std::uint64_t generation = kGeneration) {
    const auto document = pedal::WriteSettingsDocument(payload, generation);
    REQUIRE(document.has_value());
    return *document;
}

Preset Named(std::uint32_t id, std::string name) {
    return Preset{.id = id, .name = std::move(name), .controls = {}, .effect = std::string{"{}"}};
}

LoadResult Valid(std::uint64_t generation) {
    return SettingsDocument{.generation = generation, .payload = {}};
}

LoadResult Invalid() {
    return std::unexpected(LoadError::BadChecksum);
}

}  // namespace

// --- writer (task 7.4) ----------------------------------------------------------

TEST_CASE("envelope carries format, generation, CRC and payload") {
    const std::string document = Written(Example());
    const EnvelopeFields fields = Fields(document);
    CHECK(fields.format == pedal::kSettingsFormat);
    CHECK(fields.generation == kGeneration);
    CHECK(fields.crc32 == Hex(pedal::ComputeCrc32(fields.payload.str)));
    CHECK(fields.payload.str.starts_with(R"({"framework":)"));
    CHECK(document.starts_with(R"({"format":1,"generation":42,"crc32":")"));
}

TEST_CASE("CRC is written as eight lower-case hex digits") {
    const EnvelopeFields fields = Fields(Written(SettingsPayload{}));
    REQUIRE(fields.crc32.size() == kCrcHexDigits);
    CHECK(fields.crc32.find_first_not_of("0123456789abcdef") == std::string::npos);
}

// --- reader (task 7.6) ----------------------------------------------------------

TEST_CASE("written document reads back unchanged") {
    const auto loaded = pedal::ReadSettingsDocument(Written(Example()));
    REQUIRE(loaded.has_value());
    CHECK(loaded->generation == kGeneration);
    const SettingsPayload& payload = loaded->payload;
    CHECK(payload.framework.bypass.engaged);
    CHECK(payload.framework.controls.at("gain") == kGain);
    CHECK(payload.framework.activePreset == kSongA);
    CHECK(payload.framework.modified);
    CHECK(payload.effect.str == R"({"schema":1,"level":1.0})");
}

TEST_CASE("reader accepts payload text as the app wrote it") {
    constexpr std::string_view kPayload = R"({ "framework" : { "modified" : true } })";
    const auto loaded =
        pedal::ReadSettingsDocument(Document(kPayload, Hex(pedal::ComputeCrc32(kPayload))));
    REQUIRE(loaded.has_value());
    CHECK(loaded->payload.framework.modified);
}

TEST_CASE("reader ignores unknown keys at every level") {
    constexpr std::string_view kPayload =
        R"({"framework":{"future":1,"modified":true},"later":[],"effect":{}})";
    const std::string document = R"({"format":1,"note":"x","generation":3,"crc32":")" +
                                 Hex(pedal::ComputeCrc32(kPayload)) + R"(","payload":)" +
                                 std::string{kPayload} + "}";
    const auto loaded = pedal::ReadSettingsDocument(document);
    REQUIRE(loaded.has_value());
    CHECK(loaded->payload.framework.modified);
}

TEST_CASE("reader rejects a CRC mismatch") {
    std::string document = Written(Example());
    const auto at = document.find("Song A");
    REQUIRE(at != std::string::npos);
    document.at(at) = 's';  // still valid JSON, different payload text
    CHECK(pedal::ReadSettingsDocument(document).error() == LoadError::BadChecksum);
}

TEST_CASE("reader rejects a CRC field that is not eight hex digits") {
    constexpr std::string_view kPayload = "{}";
    CHECK(pedal::ReadSettingsDocument(Document(kPayload, "1234")).error() == LoadError::Malformed);
    CHECK(pedal::ReadSettingsDocument(Document(kPayload, "xyzxyzxy")).error() ==
          LoadError::Malformed);
}

TEST_CASE("reader accepts an upper-case CRC") {
    constexpr std::string_view kPayload = "{}";
    std::string crc = Hex(pedal::ComputeCrc32(kPayload));
    for (char& c : crc) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    CHECK(pedal::ReadSettingsDocument(Document(kPayload, crc)).has_value());
}

TEST_CASE("reader rejects an unsupported or missing format") {
    constexpr std::string_view kPayload = "{}";
    const std::string crc = Hex(pedal::ComputeCrc32(kPayload));
    CHECK(pedal::ReadSettingsDocument(Document(kPayload, crc, "2")).error() ==
          LoadError::UnsupportedFormat);
    CHECK(pedal::ReadSettingsDocument(R"({"generation":1,"payload":{}})").error() ==
          LoadError::UnsupportedFormat);
    // A later format may change the envelope itself; the format is checked first.
    CHECK(pedal::ReadSettingsDocument(R"({"format":2,"crc32":7,"payload":[]})").error() ==
          LoadError::UnsupportedFormat);
}

TEST_CASE("reader rejects a truncated file") {
    const std::string document = Written(Example());
    for (const std::size_t length :
         {std::size_t{0}, std::size_t{1}, document.size() / 2, document.size() - 1}) {
        CAPTURE(length);
        CHECK(pedal::ReadSettingsDocument(std::string_view{document}.substr(0, length)).error() ==
              LoadError::Malformed);
    }
}

TEST_CASE("reader rejects an envelope with wrong types") {
    CHECK(pedal::ReadSettingsDocument(R"({"format":1,"generation":"x","crc32":"0","payload":{}})")
              .error() == LoadError::Malformed);
    CHECK(pedal::ReadSettingsDocument("[1]").error() == LoadError::Malformed);
}

TEST_CASE("reader rejects a payload that does not fit the structs") {
    constexpr std::string_view kPayload = R"({"framework":{"bypass":{"powerOn":"sometimes"}}})";
    CHECK(pedal::ReadSettingsDocument(Document(kPayload, Hex(pedal::ComputeCrc32(kPayload))))
              .error() == LoadError::BadPayload);
}

TEST_CASE("reader refuses documents above the size cap without parsing") {
    std::string document = Written(SettingsPayload{});
    document.append(pedal::kMaxSettingsDocumentSize, ' ');  // trailing spaces are valid JSON
    CHECK(pedal::ReadSettingsDocument(document).error() == LoadError::TooLarge);
}

// --- two files (task 7.8) -------------------------------------------------------

TEST_CASE("selection takes the valid document with the higher generation") {
    CHECK(pedal::SelectSettingsDocument(Valid(kOlderGeneration), Valid(kGeneration)) ==
          SettingsLocation{.file = SettingsFile::Second, .generation = kGeneration});
    CHECK(pedal::SelectSettingsDocument(Valid(kGeneration), Valid(kOlderGeneration)) ==
          SettingsLocation{.file = SettingsFile::First, .generation = kGeneration});
}

TEST_CASE("selection skips an invalid document whatever its generation") {
    CHECK(pedal::SelectSettingsDocument(Invalid(), Valid(kOlderGeneration)) ==
          SettingsLocation{.file = SettingsFile::Second, .generation = kOlderGeneration});
    CHECK(pedal::SelectSettingsDocument(Valid(kOlderGeneration), Invalid()) ==
          SettingsLocation{.file = SettingsFile::First, .generation = kOlderGeneration});
}

TEST_CASE("selection without a valid document means defaults") {
    CHECK_FALSE(pedal::SelectSettingsDocument(Invalid(), Invalid()).has_value());
}

TEST_CASE("selection prefers the first file on equal generations") {
    CHECK(pedal::SelectSettingsDocument(Valid(kGeneration), Valid(kGeneration))->file ==
          SettingsFile::First);
}

// --- next save (task 7.9) -------------------------------------------------------

TEST_CASE("next save goes to the other file with the next generation") {
    CHECK(pedal::PlanSettingsSave(
              SettingsLocation{.file = SettingsFile::Second, .generation = kGeneration}) ==
          SettingsLocation{.file = SettingsFile::First, .generation = kGeneration + 1});
    CHECK(pedal::PlanSettingsSave(
              SettingsLocation{.file = SettingsFile::First, .generation = kGeneration}) ==
          SettingsLocation{.file = SettingsFile::Second, .generation = kGeneration + 1});
}

TEST_CASE("first save without a valid document writes generation 1 to the first file") {
    CHECK(pedal::PlanSettingsSave(std::nullopt) ==
          SettingsLocation{.file = SettingsFile::First, .generation = 1});
}

TEST_CASE("save sequence alternates files and survives a torn write") {
    // Both files hold valid documents; a save tears the older one.
    std::optional<SettingsLocation> newest =
        pedal::SelectSettingsDocument(Valid(kOlderGeneration), Valid(kGeneration));
    const SettingsLocation target = pedal::PlanSettingsSave(newest);
    CHECK(target.file == SettingsFile::First);
    // Power loss: the first file is now garbage, the second still holds generation 42.
    newest = pedal::SelectSettingsDocument(Invalid(), Valid(kGeneration));
    CHECK(newest == SettingsLocation{.file = SettingsFile::Second, .generation = kGeneration});
}

TEST_CASE("settings file names") {
    CHECK(pedal::SettingsFileName(SettingsFile::First) == "settings.0.json");
    CHECK(pedal::SettingsFileName(SettingsFile::Second) == "settings.1.json");
}

// --- presets (tasks 7.13, 7.14) -------------------------------------------------

TEST_CASE("presets round-trip inside the envelope") {
    SettingsPayload payload = Example();
    payload.presets.push_back(Preset{.id = kSongB,
                                     .name = "Ballad \"slow\" ü",
                                     .controls = {{"gain", kGain}, {"tone", 0.0F}},
                                     .effect = std::string{R"({"schema":1,"level":0.25})"}});
    const auto loaded = pedal::ReadSettingsDocument(Written(payload));
    REQUIRE(loaded.has_value());
    const auto& presets = loaded->payload.presets;
    REQUIRE(presets.size() == 2);
    for (std::size_t i = 0; i < presets.size(); ++i) {
        CAPTURE(i);
        CHECK(presets.at(i).id == payload.presets.at(i).id);
        CHECK(presets.at(i).name == payload.presets.at(i).name);
        CHECK(presets.at(i).controls == payload.presets.at(i).controls);
        CHECK(presets.at(i).effect.str == payload.presets.at(i).effect.str);
    }
}

TEST_CASE("saving a preset adds it or replaces the one with the same id") {
    SettingsPayload payload = Example();
    REQUIRE(pedal::SavePreset(payload, Named(kSongB, "Song B"), kGeneration).has_value());
    REQUIRE(payload.presets.size() == 2);
    CHECK(payload.presets.at(1).name == "Song B");

    const auto document = pedal::SavePreset(payload, Named(kSongA, "Song A, live"), kGeneration);
    REQUIRE(document.has_value());
    REQUIRE(payload.presets.size() == 2);
    CHECK(payload.presets.at(0).name == "Song A, live");
    const auto loaded = pedal::ReadSettingsDocument(*document);
    REQUIRE(loaded.has_value());
    CHECK(loaded->payload.presets.at(0).name == "Song A, live");
}

TEST_CASE("default limits are 32 presets and 64 KiB") {
    const SettingsLimits limits{};
    CHECK(limits.maxPresets == pedal::kMaxPresets);
    CHECK(limits.maxDocumentSize == pedal::kMaxSettingsDocumentSize);
    CHECK(pedal::kMaxPresets == 32);
    CHECK(pedal::kMaxSettingsDocumentSize == 64 * 1024);
}

TEST_CASE("a new preset beyond the limit is rejected and the document stays unchanged") {
    SettingsPayload payload{};
    for (std::uint32_t id = 0; id < pedal::kMaxPresets; ++id) {
        REQUIRE(pedal::SavePreset(payload, Named(id, "p"), kGeneration).has_value());
    }
    const std::string before = Written(payload);
    CHECK(pedal::SavePreset(payload, Named(pedal::kMaxPresets, "one too many"), kGeneration)
              .error() == SaveError::TooManyPresets);
    CHECK(Written(payload) == before);
    // Replacing an existing preset is still allowed at the limit.
    CHECK(pedal::SavePreset(payload, Named(0, "renamed"), kGeneration).has_value());
}

TEST_CASE("a save beyond the document cap is rejected and the document stays unchanged") {
    const SettingsLimits limits{.maxPresets = pedal::kMaxPresets,
                                .maxDocumentSize = kSmallDocumentLimit};
    SettingsPayload payload{};
    REQUIRE(pedal::SavePreset(payload, Named(1, "short"), kGeneration, limits).has_value());
    const std::string before = Written(payload);
    CHECK(
        pedal::SavePreset(payload, Named(2, std::string(kLongNameLength, 'x')), kGeneration, limits)
            .has_value());
    CHECK(
        pedal::SavePreset(payload, Named(3, std::string(kLongNameLength, 'y')), kGeneration, limits)
            .error() == SaveError::DocumentTooLarge);
    REQUIRE(payload.presets.size() == 2);
    CHECK(payload.presets.at(1).id == 2);
    CHECK(Written(payload) != before);  // the accepted save is kept
}

TEST_CASE("the writer checks the limits too") {
    SettingsPayload payload{};
    for (std::uint32_t id = 0; id <= kSmallPresetLimit; ++id) {
        payload.presets.push_back(Named(id, "p"));
    }
    const SettingsLimits limits{.maxPresets = kSmallPresetLimit,
                                .maxDocumentSize = pedal::kMaxSettingsDocumentSize};
    CHECK(pedal::WriteSettingsDocument(payload, 1, limits).error() == SaveError::TooManyPresets);
    const SettingsLimits tiny{.maxPresets = pedal::kMaxPresets, .maxDocumentSize = 1};
    CHECK(pedal::WriteSettingsDocument(SettingsPayload{}, 1, tiny).error() ==
          SaveError::DocumentTooLarge);
}

TEST_CASE("a full default document fits the cap") {
    SettingsPayload payload{};
    for (std::uint32_t id = 0; id < pedal::kMaxPresets; ++id) {
        payload.presets.push_back(Preset{.id = id,
                                         .name = "A song with a fairly long name",
                                         .controls = {{"gain", kGain}, {"tone", kPresetGain}},
                                         .effect = std::string{R"({"schema":1,"level":0.5})"}});
    }
    CHECK(pedal::WriteSettingsDocument(payload, kGeneration).has_value());
}

TEST_CASE("load and save errors have names for the log") {
    using pedal::LoadError;
    using pedal::SaveError;
    for (const LoadError error :
         {LoadError::TooLarge, LoadError::Malformed, LoadError::UnsupportedFormat,
          LoadError::BadChecksum, LoadError::BadPayload}) {
        CHECK(std::string_view(pedal::LoadErrorName(error)) != "?");
    }
    for (const SaveError error :
         {SaveError::TooManyPresets, SaveError::DocumentTooLarge, SaveError::Serialization}) {
        CHECK(std::string_view(pedal::SaveErrorName(error)) != "?");
    }
}
