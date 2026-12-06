/*
 *  test_settings.cpp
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
#include <pedal/settings.h>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using pedal::BypassPowerOn;
using pedal::ControlRange;
using pedal::ControlValueMap;
using pedal::Preset;
using pedal::SettingsPayload;

namespace {

constexpr glz::opts kTolerant{.error_on_unknown_keys = false};

constexpr float kGainMax = 100.0F;
constexpr float kGainDefault = 50.0F;
constexpr float kGainHigh = 70.0F;
constexpr float kToneMin = -12.0F;
constexpr float kToneMax = 12.0F;
constexpr float kTooHigh = 150.0F;
constexpr float kTooLow = -20.0F;
constexpr float kForeign = 999.0F;
constexpr std::uint32_t kPresetSongA = 2;
constexpr std::uint32_t kPresetSongB = 5;
constexpr unsigned kCurrentSchema = 3;
constexpr unsigned kNewerSchema = 4;

constexpr std::array kControls{
    ControlRange{.id = "gain", .minimum = 0.0F, .maximum = kGainMax, .defaultValue = kGainDefault},
    ControlRange{.id = "tone", .minimum = kToneMin, .maximum = kToneMax, .defaultValue = 0.0F},
    ControlRange{.id = "boost", .minimum = 0.0F, .maximum = 1.0F, .defaultValue = 0.0F},
};

std::string Write(const auto& value) {
    std::string json;
    REQUIRE_FALSE(glz::write_json(value, json));
    return json;
}

template <typename T>
T Read(std::string_view json) {
    T value{};
    REQUIRE_FALSE(glz::read<kTolerant>(value, json));
    return value;
}

// Records the calls and appends a marker key, or refuses.
class FakeMigrator final : public pedal::EffectSettingsMigrator {
public:
    bool succeed = true;
    std::vector<unsigned> calls;

    bool Migrate(unsigned fromSchema, std::string& effectJson) override {
        calls.push_back(fromSchema);
        if (!succeed) {
            effectJson = "garbage";
            return false;
        }
        effectJson = R"({"migratedFrom":)" + std::to_string(fromSchema) + "}";
        return true;
    }
};

Preset MakePreset(std::uint32_t id, std::string effect) {
    return Preset{.id = id, .name = "p", .controls = {}, .effect = std::move(effect)};
}

}  // namespace

// --- framework section (tasks 7.3, 7.12) ----------------------------------------

TEST_CASE("default payload serializes to the documented sections") {
    CHECK(Write(SettingsPayload{}) ==
          R"({"framework":{"bypass":{"powerOn":"last","engaged":false},"controls":{},)"
          R"("modified":false},"effect":{},"presets":[]})");
}

TEST_CASE("framework section reads the design example") {
    const auto payload = Read<SettingsPayload>(
        R"({"framework":{"bypass":{"powerOn":"engaged","engaged":true},"controls":{"gain":70},)"
        R"("activePreset":2,"modified":true},"effect":{"schema":1,"level":1.0},)"
        R"("presets":[{"id":2,"name":"Song A","controls":{"gain":50},)"
        R"("effect":{"schema":1,"level":0.8}}]})");
    const auto& framework = payload.framework;
    CHECK(framework.bypass.powerOn == BypassPowerOn::Engaged);
    CHECK(framework.bypass.engaged);
    CHECK(framework.controls.at("gain") == kGainHigh);
    CHECK(framework.activePreset == kPresetSongA);
    CHECK(framework.modified);
    CHECK(payload.effect.str == R"({"schema":1,"level":1.0})");
    REQUIRE(payload.presets.size() == 1);
    CHECK(payload.presets.front().id == kPresetSongA);
    CHECK(payload.presets.front().name == "Song A");
    CHECK(payload.presets.front().controls.at("gain") == kGainDefault);
    CHECK(payload.presets.front().effect.str == R"({"schema":1,"level":0.8})");
}

TEST_CASE("bypass power-on modes use lower-case names") {
    CHECK(Read<pedal::BypassSettings>(R"({"powerOn":"bypassed"})").powerOn ==
          BypassPowerOn::Bypassed);
    CHECK(Read<pedal::BypassSettings>(R"({"powerOn":"last"})").powerOn == BypassPowerOn::Last);
    pedal::BypassSettings unknown{};
    CHECK(glz::read<kTolerant>(unknown, std::string_view{R"({"powerOn":"sometimes"})"}));
}

TEST_CASE("framework section without an active preset omits the key") {
    pedal::FrameworkSettings framework{};
    framework.controls["gain"] = kGainHigh;
    const std::string json = Write(framework);
    CHECK(json.find("activePreset") == std::string::npos);
    CHECK_FALSE(Read<pedal::FrameworkSettings>(json).activePreset.has_value());
}

TEST_CASE("payload missing sections keeps defaults") {
    const auto payload = Read<SettingsPayload>(R"({"framework":{"modified":true}})");
    CHECK(payload.framework.modified);
    CHECK(payload.framework.bypass.powerOn == BypassPowerOn::Last);
    CHECK(payload.effect.str == pedal::kEmptyEffectSection);
    CHECK(payload.presets.empty());
}

// --- clamping (task 7.10) -------------------------------------------------------

TEST_CASE("control values inside their range are left alone and not reported") {
    ControlValueMap values{{"gain", kGainHigh}, {"tone", kToneMin}, {"boost", 1.0F}};
    const ControlValueMap before = values;
    CHECK(pedal::ClampControlValues(values, kControls).empty());
    CHECK(values == before);
}

TEST_CASE("out-of-range control values are clamped to the nearest bound and reported") {
    ControlValueMap values{{"gain", kTooHigh}, {"tone", kTooLow}, {"boost", 1.0F}};
    const auto clamped = pedal::ClampControlValues(values, kControls);
    CHECK(values.at("gain") == kGainMax);
    CHECK(values.at("tone") == kToneMin);
    REQUIRE(clamped.size() == 2);
    CHECK(clamped.at(0).id == "gain");
    CHECK(clamped.at(0).stored == kTooHigh);
    CHECK(clamped.at(0).applied == kGainMax);
    CHECK(clamped.at(1).id == "tone");
    CHECK(clamped.at(1).stored == kTooLow);
    CHECK(clamped.at(1).applied == kToneMin);
}

TEST_CASE("missing controls get their default without a report") {
    ControlValueMap values{{"gain", kGainHigh}};
    CHECK(pedal::ClampControlValues(values, kControls).empty());
    CHECK(values.at("tone") == 0.0F);
    CHECK(values.at("boost") == 0.0F);
    CHECK(values.at("gain") == kGainHigh);
}

TEST_CASE("a value that is not a number gets the default and is reported") {
    ControlValueMap values{{"gain", std::numeric_limits<float>::quiet_NaN()}};
    const auto clamped = pedal::ClampControlValues(values, kControls);
    CHECK(values.at("gain") == kGainDefault);
    REQUIRE(clamped.size() == 1);
    CHECK(clamped.front().applied == kGainDefault);
}

TEST_CASE("values of undeclared controls are kept") {
    ControlValueMap values{{"legacy", kForeign}};
    CHECK(pedal::ClampControlValues(values, kControls).empty());
    CHECK(values.at("legacy") == kForeign);
}

// --- effect schema --------------------------------------------------------------

TEST_CASE("effect schema is read from the section") {
    CHECK(pedal::ReadEffectSchema(R"({"level":1,"schema":3})") == kCurrentSchema);
    CHECK(pedal::ReadEffectSchema(R"({"level":1})") == 0U);
    CHECK(pedal::ReadEffectSchema("{}") == 0U);
    CHECK_FALSE(pedal::ReadEffectSchema("[1,2]").has_value());
    CHECK_FALSE(pedal::ReadEffectSchema(R"({"schema":"3"})").has_value());
    CHECK_FALSE(pedal::ReadEffectSchema(R"({"schema":-1})").has_value());
}

TEST_CASE("stamping a schema sets the key and keeps the other members") {
    CHECK(pedal::StampEffectSchema(R"({"level":0.8,"nested":{"a":[1, 2]}})", kCurrentSchema) ==
          R"({"level":0.8,"nested":{"a":[1, 2]},"schema":3})");
    CHECK(pedal::StampEffectSchema(R"({"schema":1,"level":2})", kCurrentSchema) ==
          R"({"level":2,"schema":3})");
    CHECK(pedal::StampEffectSchema("{}", 1) == R"({"schema":1})");
    CHECK_FALSE(pedal::StampEffectSchema("7", 1).has_value());
}

// --- migration (task 7.16) ------------------------------------------------------

TEST_CASE("every preset with an older schema runs through the migration hook") {
    SettingsPayload payload{};
    payload.effect = std::string{R"({"schema":3,"level":1})"};
    payload.presets = {MakePreset(kPresetSongA, R"({"schema":1,"level":0.8})"),
                       MakePreset(kPresetSongB, R"({"level":0.5})"),
                       MakePreset(1, R"({"schema":3,"level":0.2})")};
    FakeMigrator migrator;
    const auto outcomes = pedal::MigrateEffectSections(payload, kCurrentSchema, migrator);

    CHECK(migrator.calls == std::vector<unsigned>{1, 0});
    REQUIRE(outcomes.size() == 2);
    CHECK(outcomes.at(0).presetId == kPresetSongA);
    CHECK(outcomes.at(0).fromSchema == 1);
    CHECK(outcomes.at(0).migrated);
    CHECK(outcomes.at(1).presetId == kPresetSongB);
    CHECK(outcomes.at(1).fromSchema == 0);
    CHECK(payload.presets.at(0).effect.str == R"({"migratedFrom":1,"schema":3})");
    CHECK(payload.presets.at(1).effect.str == R"({"migratedFrom":0,"schema":3})");
    CHECK(payload.presets.at(2).effect.str == R"({"schema":3,"level":0.2})");
    CHECK(payload.effect.str == R"({"schema":3,"level":1})");
}

TEST_CASE("the live effect section is migrated first") {
    SettingsPayload payload{};
    payload.effect = std::string{R"({"schema":2})"};
    payload.presets = {MakePreset(kPresetSongA, R"({"schema":1})")};
    FakeMigrator migrator;
    const auto outcomes = pedal::MigrateEffectSections(payload, kCurrentSchema, migrator);
    REQUIRE(outcomes.size() == 2);
    CHECK_FALSE(outcomes.at(0).presetId.has_value());
    CHECK(outcomes.at(0).fromSchema == 2);
    CHECK(payload.effect.str == R"({"migratedFrom":2,"schema":3})");
}

TEST_CASE("a rejected migration leaves the section unchanged and is reported") {
    SettingsPayload payload{};
    payload.presets = {MakePreset(kPresetSongA, R"({"schema":1,"level":0.8})")};
    payload.effect = std::string{R"({"schema":3})"};
    FakeMigrator migrator;
    migrator.succeed = false;
    const auto outcomes = pedal::MigrateEffectSections(payload, kCurrentSchema, migrator);
    REQUIRE(outcomes.size() == 1);
    CHECK_FALSE(outcomes.front().migrated);
    CHECK(payload.presets.front().effect.str == R"({"schema":1,"level":0.8})");
}

TEST_CASE("a section with an unreadable schema is reported without calling the hook") {
    SettingsPayload payload{};
    payload.effect = std::string{R"({"schema":"one"})"};
    FakeMigrator migrator;
    const auto outcomes = pedal::MigrateEffectSections(payload, kCurrentSchema, migrator);
    CHECK(migrator.calls.empty());
    REQUIRE(outcomes.size() == 1);
    CHECK_FALSE(outcomes.front().migrated);
    CHECK(payload.effect.str == R"({"schema":"one"})");
}

TEST_CASE("a migration result that is not an object counts as failed") {
    class ArrayMigrator final : public pedal::EffectSettingsMigrator {
    public:
        bool Migrate(unsigned /*fromSchema*/, std::string& effectJson) override {
            effectJson = "[]";
            return true;
        }
    };
    SettingsPayload payload{};
    payload.effect = std::string{R"({"schema":1})"};
    ArrayMigrator migrator;
    const auto outcomes = pedal::MigrateEffectSections(payload, kCurrentSchema, migrator);
    REQUIRE(outcomes.size() == 1);
    CHECK_FALSE(outcomes.front().migrated);
    CHECK(payload.effect.str == R"({"schema":1})");
}

TEST_CASE("sections from a newer schema are left for tolerant parsing") {
    SettingsPayload payload{};
    payload.effect = std::string{R"({"schema":4,"extra":true})"};
    FakeMigrator migrator;
    CHECK(pedal::MigrateEffectSections(payload, kCurrentSchema, migrator).empty());
    CHECK(migrator.calls.empty());
    CHECK(pedal::ReadEffectSchema(payload.effect.str) == kNewerSchema);
}
