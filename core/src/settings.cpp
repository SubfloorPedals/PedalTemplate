/*
 *  settings.cpp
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

#include <pedal/settings.h>

#include <pedal/json_options.h>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pedal {

// Reflected by Glaze, which needs types with linkage: not in an anonymous namespace.
namespace detail {

struct SchemaProbe {
    unsigned schema = 0;
};

}  // namespace detail

namespace {

// Members of an effect section with their values as raw text.
using RawMembers = std::map<std::string, glz::raw_json, std::less<>>;

// Migrates one section in place; nothing if it needs no migration.
std::optional<MigrationOutcome> MigrateSection(glz::raw_json& section,
                                               std::optional<std::uint32_t> presetId,
                                               unsigned currentSchema,
                                               EffectSettingsMigrator& migrator) {
    const std::optional<unsigned> schema = ReadEffectSchema(section.str);
    if (schema && *schema >= currentSchema) {
        return std::nullopt;
    }
    MigrationOutcome outcome{.presetId = presetId, .fromSchema = schema.value_or(0)};
    if (!schema) {
        return outcome;
    }
    std::string json = section.str;
    if (!migrator.Migrate(*schema, json)) {
        return outcome;
    }
    std::optional<std::string> stamped = StampEffectSchema(json, currentSchema);
    if (!stamped) {
        return outcome;
    }
    section.str = std::move(*stamped);
    outcome.migrated = true;
    return outcome;
}

}  // namespace

std::vector<ClampedControl> ClampControlValues(ControlValueMap& values,
                                               std::span<const ControlRange> declarations) {
    std::vector<ClampedControl> clamped;
    for (const ControlRange& control : declarations) {
        const auto found = values.find(control.id);
        if (found == values.end()) {
            values.emplace(control.id, control.defaultValue);
            continue;
        }
        const float stored = found->second;
        if (std::isnan(stored)) {
            found->second = control.defaultValue;
        } else if (stored < control.minimum || stored > control.maximum) {
            found->second = std::clamp(stored, control.minimum, control.maximum);
        } else {
            continue;
        }
        clamped.push_back(
            ClampedControl{.id = found->first, .stored = stored, .applied = found->second});
    }
    return clamped;
}

std::optional<unsigned> ReadEffectSchema(std::string_view effectJson) {
    detail::SchemaProbe probe{};
    if (glz::read<kTolerantRead>(probe, effectJson)) {
        return std::nullopt;
    }
    return probe.schema;
}

std::optional<std::string> StampEffectSchema(std::string_view effectJson, unsigned schema) {
    RawMembers members;
    if (glz::read<kTolerantRead>(members, effectJson)) {
        return std::nullopt;
    }
    members.insert_or_assign(std::string{kEffectSchemaKey}, glz::raw_json{std::to_string(schema)});
    std::string json;
    if (glz::write_json(members, json)) {
        return std::nullopt;
    }
    return json;
}

std::vector<MigrationOutcome> MigrateEffectSections(SettingsPayload& payload,
                                                    unsigned currentSchema,
                                                    EffectSettingsMigrator& migrator) {
    std::vector<MigrationOutcome> outcomes;
    if (auto outcome = MigrateSection(payload.effect, std::nullopt, currentSchema, migrator)) {
        outcomes.push_back(*outcome);
    }
    for (Preset& preset : payload.presets) {
        if (auto outcome = MigrateSection(preset.effect, preset.id, currentSchema, migrator)) {
            outcomes.push_back(*outcome);
        }
    }
    return outcomes;
}

}  // namespace pedal
