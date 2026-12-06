/*
 *  settings.h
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

// Payload of a settings document (design D10, D14): the framework section, the
// live effect section and the presets. Glaze reflects these structs; the JSON
// keys are the member names.
//
// Effect sections stay raw JSON text here. The framework parses them with the
// effect's settings type only after the payload CRC has been checked and every
// older section has been migrated, so a changed effect type can never make the
// framework section or the presets unreadable.
//
// Core 0 only: these types allocate. Nothing here runs on the audio core.

#pragma once

#include <glaze/core/common.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pedal {

// Bypass state after power-on.
enum class BypassPowerOn : std::uint8_t {
    Last,      // the state saved last
    Bypassed,  // always bypassed
    Engaged,   // always engaged
};

struct BypassSettings {
    BypassPowerOn powerOn = BypassPowerOn::Last;
    bool engaged = false;  // state at the last save
};

// Control id (from the effect's declaration) to value.
using ControlValueMap = std::map<std::string, float, std::less<>>;

inline constexpr std::string_view kEmptyEffectSection = "{}";
inline constexpr std::string_view kEffectSchemaKey = "schema";

struct FrameworkSettings {
    BypassSettings bypass;
    ControlValueMap controls;                   // live values
    std::optional<std::uint32_t> activePreset;  // omitted from the JSON when none
    bool modified = false;                      // live state changed since the preset was selected
};

struct Preset {
    std::uint32_t id = 0;  // stable, chosen by the companion app
    std::string name;
    ControlValueMap controls;
    glz::raw_json effect{std::string{kEmptyEffectSection}};  // carries its own "schema"
};

struct SettingsPayload {
    FrameworkSettings framework;
    glz::raw_json effect{std::string{kEmptyEffectSection}};  // live section, with "schema"
    std::vector<Preset> presets;
};

// --- Control values ----------------------------------------------------------

// Range of one declared control (from the effect's hardware declaration).
struct ControlRange {
    std::string_view id;
    float minimum = 0.0F;
    float maximum = 0.0F;
    float defaultValue = 0.0F;
};

struct ClampedControl {
    std::string id;
    float stored = 0.0F;   // value found in the document
    float applied = 0.0F;  // value after clamping
};

// Clamps every declared control to its range and returns the ones that were
// out of range, for the log. A declared control missing from the map gets its
// default (not reported); a value that is not a number gets its default too
// (reported). Values of controls that are not declared are left alone.
[[nodiscard]] std::vector<ClampedControl> ClampControlValues(
    ControlValueMap& values, std::span<const ControlRange> declarations);

// --- Effect schema -------------------------------------------------------------

// Schema version written into an effect section. A section without the key is
// schema 0. Nothing if the section is not a JSON object or the schema is not
// an unsigned number.
[[nodiscard]] std::optional<unsigned> ReadEffectSchema(std::string_view effectJson);

// Returns the section with its "schema" key set; the other members keep their
// text (keys come out sorted). Nothing if the section is not a JSON object.
[[nodiscard]] std::optional<std::string> StampEffectSchema(std::string_view effectJson,
                                                           unsigned schema);

// Implemented by the framework around the effect's Migrate hook (design D8).
class EffectSettingsMigrator {
public:
    EffectSettingsMigrator() = default;
    EffectSettingsMigrator(const EffectSettingsMigrator&) = delete;
    EffectSettingsMigrator(EffectSettingsMigrator&&) = delete;
    EffectSettingsMigrator& operator=(const EffectSettingsMigrator&) = delete;
    EffectSettingsMigrator& operator=(EffectSettingsMigrator&&) = delete;
    virtual ~EffectSettingsMigrator() = default;

    // Rewrites effectJson, written with schema fromSchema, to the current
    // schema in place. False if it cannot; effectJson may then be anything.
    virtual bool Migrate(unsigned fromSchema, std::string& effectJson) = 0;
};

struct MigrationOutcome {
    std::optional<std::uint32_t> presetId;  // nothing: the live effect section
    unsigned fromSchema = 0;
    bool migrated = false;  // false: the section was left as it was
};

// Runs every effect section (the live one, then each preset's) with a schema
// older than currentSchema through the migrator and stamps the current schema
// on success. A section the migrator rejects, or whose schema cannot be read,
// stays unchanged and is reported as not migrated; tolerant parsing then loads
// what still fits. Sections already at or above currentSchema are not touched
// or reported.
[[nodiscard]] std::vector<MigrationOutcome> MigrateEffectSections(SettingsPayload& payload,
                                                                  unsigned currentSchema,
                                                                  EffectSettingsMigrator& migrator);

}  // namespace pedal

template <>
struct glz::meta<pedal::BypassPowerOn> {
    using enum pedal::BypassPowerOn;
    static constexpr std::array keys{std::string_view{"last"}, std::string_view{"bypassed"},
                                     std::string_view{"engaged"}};
    static constexpr std::array value{Last, Bypassed, Engaged};
};
