/*
 *  presets.h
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

// Preset service (design D14, task group 19): operations on the presets of
// the live settings document. A preset is a named snapshot of the effect
// section and the control values; it lives in the settings document, so the
// settings writer saves it with the same crash safety.
//
//   - Select: copies a preset into the live state (effect section, control
//     values), records activePreset and clears modified. In two steps, so
//     the framework can hand the effect section to the effect first and
//     change nothing if the effect refuses it.
//   - Save: adds a preset or replaces the one with the same id, checked
//     against the preset count and the document size first. Saving the
//     active preset recomputes modified (live state equal to the preset?).
//   - Delete: removes a preset; deleting the active one keeps the live state
//     and clears activePreset and modified.
//
// Later live changes set modified (RecordControlChanges, settings.put).
//
// Core 0 only: these functions allocate.

#pragma once

#include <pedal/control_inputs.h>
#include <pedal/hardware.h>
#include <pedal/settings.h>
#include <pedal/settings_envelope.h>

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace pedal {

enum class PresetError : std::uint8_t {
    NotFound,          // no preset with this id
    BadName,           // empty or longer than kMaxPresetNameLength
    TooManyPresets,    // a new id beyond kMaxPresets
    DocumentTooLarge,  // the document would exceed kMaxSettingsDocumentSize
    Serialization,     // the document could not be written
};

[[nodiscard]] const char* PresetErrorName(PresetError error) noexcept;

struct PresetSummary {
    std::uint32_t id = 0;
    std::string_view name;  // points into the payload
    bool active = false;
    bool modified = false;  // active and changed since the selection
};

[[nodiscard]] std::vector<PresetSummary> ListPresets(const SettingsPayload& payload);

// The preset with this id, or nothing.
[[nodiscard]] const Preset* FindPreset(const SettingsPayload& payload, std::uint32_t id) noexcept;

// What a selection puts live, prepared without changing the payload.
struct PresetSelection {
    std::uint32_t id = 0;
    ControlValueMap controls;      // clamped to the declarations, defaults added
    StoredControlValues values{};  // the same, per control index (ControlInputs::Restore)
    std::string effect;            // the preset's effect section, with "schema"
};

[[nodiscard]] std::expected<PresetSelection, PresetError> PreparePresetSelection(
    const SettingsPayload& payload, std::uint32_t id, const ControlList& controls);

// After the effect took selection.effect: the live state becomes the preset.
void CommitPresetSelection(SettingsPayload& payload, const PresetSelection& selection);

// The live state as a preset (presets.save without a payload).
[[nodiscard]] Preset PresetFromLiveState(const SettingsPayload& payload, std::uint32_t id,
                                         std::string name);

// Adds or replaces the preset. On rejection the payload is unchanged.
[[nodiscard]] std::expected<void, PresetError> StorePreset(SettingsPayload& payload, Preset preset,
                                                           const SettingsLimits& limits = {});

// Removes the preset. On NotFound the payload is unchanged.
[[nodiscard]] std::expected<void, PresetError> DeletePreset(SettingsPayload& payload,
                                                            std::uint32_t id);

}  // namespace pedal
