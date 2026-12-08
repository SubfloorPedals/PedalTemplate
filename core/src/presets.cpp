/*
 *  presets.cpp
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

#include <pedal/control_settings.h>
#include <pedal/limits.h>
#include <pedal/presets.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace pedal {

namespace {

// The size check assumes the longest generation counter, so a document that
// passes now still fits after any number of saves.
constexpr std::uint64_t kWorstCaseGeneration = std::numeric_limits<std::uint64_t>::max();

[[nodiscard]] bool LiveStateEquals(const SettingsPayload& payload, const Preset& preset) {
    return payload.framework.controls == preset.controls && payload.effect.str == preset.effect.str;
}

[[nodiscard]] PresetError FromSaveError(SaveError error) noexcept {
    switch (error) {
        case SaveError::TooManyPresets:
            return PresetError::TooManyPresets;
        case SaveError::DocumentTooLarge:
            return PresetError::DocumentTooLarge;
        case SaveError::Serialization:
            break;
    }
    return PresetError::Serialization;
}

}  // namespace

const char* PresetErrorName(PresetError error) noexcept {
    switch (error) {
        case PresetError::NotFound:
            return "no preset with this id";
        case PresetError::BadName:
            return "a preset name has 1 to 64 bytes";
        case PresetError::TooManyPresets:
            return "too many presets";
        case PresetError::DocumentTooLarge:
            return "the settings document would exceed 64 KiB";
        case PresetError::Serialization:
            return "the settings could not be written";
    }
    return "preset error";
}

std::vector<PresetSummary> ListPresets(const SettingsPayload& payload) {
    std::vector<PresetSummary> list;
    list.reserve(payload.presets.size());
    for (const Preset& preset : payload.presets) {
        const bool active = payload.framework.activePreset == preset.id;
        list.push_back(PresetSummary{.id = preset.id,
                                     .name = preset.name,
                                     .active = active,
                                     .modified = active && payload.framework.modified});
    }
    return list;
}

const Preset* FindPreset(const SettingsPayload& payload, std::uint32_t id) noexcept {
    const auto found = std::ranges::find(payload.presets, id, &Preset::id);
    return found == payload.presets.end() ? nullptr : &*found;
}

std::expected<PresetSelection, PresetError> PreparePresetSelection(const SettingsPayload& payload,
                                                                   std::uint32_t id,
                                                                   const ControlList& controls) {
    const Preset* preset = FindPreset(payload, id);
    if (preset == nullptr) {
        return std::unexpected(PresetError::NotFound);
    }
    PresetSelection selection{
        .id = id, .controls = preset->controls, .values = {}, .effect = preset->effect.str};
    // The declarations may have changed since the preset was saved.
    selection.values = PrepareStoredControls(controls, selection.controls).values;
    return selection;
}

void CommitPresetSelection(SettingsPayload& payload, const PresetSelection& selection) {
    payload.framework.controls = selection.controls;
    payload.effect = glz::raw_json{selection.effect};
    payload.framework.activePreset = selection.id;
    payload.framework.modified = false;
}

Preset PresetFromLiveState(const SettingsPayload& payload, std::uint32_t id, std::string name) {
    return Preset{.id = id,
                  .name = std::move(name),
                  .controls = payload.framework.controls,
                  .effect = payload.effect};
}

std::expected<void, PresetError> StorePreset(SettingsPayload& payload, Preset preset,
                                             const SettingsLimits& limits) {
    if (preset.name.empty() || preset.name.size() > kMaxPresetNameLength) {
        return std::unexpected(PresetError::BadName);
    }
    SettingsPayload candidate = payload;
    if (candidate.framework.activePreset == preset.id) {
        candidate.framework.modified = !LiveStateEquals(candidate, preset);
    }
    if (const auto document =
            SavePreset(candidate, std::move(preset), kWorstCaseGeneration, limits);
        !document) {
        return std::unexpected(FromSaveError(document.error()));
    }
    payload = std::move(candidate);
    return {};
}

std::expected<void, PresetError> DeletePreset(SettingsPayload& payload, std::uint32_t id) {
    const auto found = std::ranges::find(payload.presets, id, &Preset::id);
    if (found == payload.presets.end()) {
        return std::unexpected(PresetError::NotFound);
    }
    payload.presets.erase(found);
    if (payload.framework.activePreset == id) {
        payload.framework.activePreset.reset();
        payload.framework.modified = false;
    }
    return {};
}

}  // namespace pedal
