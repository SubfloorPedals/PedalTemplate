/*
 *  test_presets.cpp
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
#include <pedal/presets.h>

#include <doctest/doctest.h>
#include <pedal/control_settings.h>
#include <pedal/limits.h>
#include <pedal/settings_envelope.h>

#include <cstdint>
#include <string>
#include <utility>

namespace {

using pedal::Gpio;
using pedal::Preset;
using pedal::PresetError;
using pedal::SettingsPayload;

constexpr std::uint32_t kSongA = 2;
constexpr std::uint32_t kSongB = 5;
constexpr std::uint32_t kSongC = 8;
constexpr std::uint32_t kMissing = 77;
constexpr std::size_t kLevelIndex = 0;
constexpr pedal::ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 1.0F};
constexpr float kLevelDefault = 50.0F;
constexpr float kLevelA = 20.0F;
constexpr float kLevelLive = 65.0F;
constexpr float kOutOfRange = 250.0F;
constexpr std::size_t kTinyDocument = 200;

constexpr pedal::ControlList kControls{
    pedal::PotentiometerControl("level", "Level", 0, kPercent, kLevelDefault)};

Preset MakePreset(std::uint32_t id, std::string name, float level, std::string effect) {
    Preset preset;
    preset.id = id;
    preset.name = std::move(name);
    preset.controls = {{"level", level}};
    preset.effect = glz::raw_json{std::move(effect)};
    return preset;
}

SettingsPayload MakePayload() {
    SettingsPayload payload;
    payload.framework.controls = {{"level", kLevelLive}};
    payload.effect = glz::raw_json{std::string{R"({"schema":1,"gain":3})"}};
    payload.presets.push_back(MakePreset(kSongA, "Song A", kLevelA, R"({"schema":1,"gain":1})"));
    payload.presets.push_back(
        MakePreset(kSongB, "Song B", kOutOfRange, R"({"schema":1,"gain":2})"));
    return payload;
}

}  // namespace

TEST_CASE("the list marks only the active preset modified") {
    SettingsPayload payload = MakePayload();
    payload.framework.activePreset = kSongB;
    payload.framework.modified = true;
    const auto list = pedal::ListPresets(payload);
    REQUIRE(list.size() == 2);
    CHECK(list.at(0).id == kSongA);
    CHECK(list.at(0).name == "Song A");
    CHECK_FALSE(list.at(0).active);
    CHECK_FALSE(list.at(0).modified);
    CHECK(list.at(1).active);
    CHECK(list.at(1).modified);
    CHECK(pedal::FindPreset(payload, kSongB) == &payload.presets.at(1));
    CHECK(pedal::FindPreset(payload, kMissing) == nullptr);
}

TEST_CASE("selecting a preset prepares first and commits after") {
    SettingsPayload payload = MakePayload();
    payload.framework.modified = true;
    const auto selection = pedal::PreparePresetSelection(payload, kSongB, kControls);
    REQUIRE(selection.has_value());
    // Prepared only: nothing changed yet.
    CHECK(payload.framework.controls.at("level") == kLevelLive);
    CHECK_FALSE(payload.framework.activePreset.has_value());
    // Clamped to the declaration that changed since the save.
    CHECK(selection->controls.at("level") == kPercent.maximum);
    CHECK(selection->values.at(kLevelIndex) == kPercent.maximum);
    CHECK(selection->effect == R"({"schema":1,"gain":2})");

    pedal::CommitPresetSelection(payload, *selection);
    CHECK(payload.framework.activePreset == kSongB);
    CHECK_FALSE(payload.framework.modified);
    CHECK(payload.framework.controls.at("level") == kPercent.maximum);
    CHECK(payload.effect.str == R"({"schema":1,"gain":2})");
    // The stored preset itself is unchanged.
    CHECK(pedal::FindPreset(payload, kSongB)->controls.at("level") == kOutOfRange);

    // A later control change marks the live state modified (D14).
    pedal::ControlValues values;
    values.Set(kLevelIndex, kLevelA);
    pedal::RecordControlChanges(payload, kControls, values, 1U);
    CHECK(payload.framework.modified);

    CHECK(pedal::PreparePresetSelection(payload, kMissing, kControls).error() ==
          PresetError::NotFound);
}

TEST_CASE("storing a preset checks the name and the limits") {
    SettingsPayload payload = MakePayload();

    SUBCASE("a new preset is added, an existing one replaced") {
        REQUIRE(pedal::StorePreset(payload, pedal::PresetFromLiveState(payload, kSongC, "Live")));
        REQUIRE(payload.presets.size() == 3);
        const Preset* live = pedal::FindPreset(payload, kSongC);
        REQUIRE(live != nullptr);
        CHECK(live->controls.at("level") == kLevelLive);
        CHECK(live->effect.str == R"({"schema":1,"gain":3})");

        REQUIRE(pedal::StorePreset(payload, MakePreset(kSongA, "Renamed", kLevelA, "{}")));
        CHECK(payload.presets.size() == 3);
        CHECK(pedal::FindPreset(payload, kSongA)->name == "Renamed");
    }

    SUBCASE("names have 1 to 64 bytes") {
        CHECK(pedal::StorePreset(payload, MakePreset(kSongC, "", 0.0F, "{}")).error() ==
              PresetError::BadName);
        const std::string longest(pedal::kMaxPresetNameLength, 'n');
        CHECK(pedal::StorePreset(payload, MakePreset(kSongC, longest + "n", 0.0F, "{}")).error() ==
              PresetError::BadName);
        CHECK(pedal::StorePreset(payload, MakePreset(kSongC, longest, 0.0F, "{}")).has_value());
    }

    SUBCASE("limits reject without a change") {
        const SettingsPayload before = MakePayload();
        const pedal::SettingsLimits twoPresets{.maxPresets = 2};
        CHECK(
            pedal::StorePreset(payload, MakePreset(kSongC, "C", 0.0F, "{}"), twoPresets).error() ==
            PresetError::TooManyPresets);
        CHECK(payload.presets.size() == before.presets.size());
        CHECK(pedal::StorePreset(payload, MakePreset(kSongA, "A", 0.0F, "{}"), twoPresets));

        const pedal::SettingsLimits tiny{.maxDocumentSize = kTinyDocument};
        CHECK(pedal::StorePreset(payload, MakePreset(kSongC, "C", 0.0F, "{}"), tiny).error() ==
              PresetError::DocumentTooLarge);
        CHECK(payload.presets.size() == before.presets.size());
    }

    SUBCASE("saving the active preset recomputes modified") {
        payload.framework.activePreset = kSongA;
        payload.framework.modified = true;
        REQUIRE(pedal::StorePreset(payload, pedal::PresetFromLiveState(payload, kSongA, "A")));
        CHECK_FALSE(payload.framework.modified);  // the preset now equals the live state
        REQUIRE(pedal::StorePreset(payload, MakePreset(kSongA, "A", kLevelA, "{}")));
        CHECK(payload.framework.modified);
        // Another preset leaves the flag alone.
        REQUIRE(pedal::StorePreset(payload, pedal::PresetFromLiveState(payload, kSongB, "B")));
        CHECK(payload.framework.modified);
    }
}

TEST_CASE("deleting a preset") {
    SettingsPayload payload = MakePayload();
    payload.framework.activePreset = kSongA;
    payload.framework.modified = true;

    REQUIRE(pedal::DeletePreset(payload, kSongB));
    CHECK(payload.framework.activePreset == kSongA);  // another preset: active stays
    CHECK(payload.framework.modified);

    REQUIRE(pedal::DeletePreset(payload, kSongA));
    CHECK(payload.presets.empty());
    CHECK_FALSE(payload.framework.activePreset.has_value());
    CHECK_FALSE(payload.framework.modified);
    CHECK(payload.framework.controls.at("level") == kLevelLive);  // live state kept

    CHECK(pedal::DeletePreset(payload, kSongA).error() == PresetError::NotFound);
}

TEST_CASE("preset errors have names") {
    for (const PresetError error :
         {PresetError::NotFound, PresetError::BadName, PresetError::TooManyPresets,
          PresetError::DocumentTooLarge, PresetError::Serialization}) {
        CHECK(std::string{pedal::PresetErrorName(error)}.size() > 1);
    }
}
