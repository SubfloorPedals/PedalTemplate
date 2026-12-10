/*
 *  effect_settings.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-07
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

// Handing the stored settings to the effect at startup (design D6, D8;
// effect-api spec "Older settings file"): after the settings document is
// loaded and before the effect's Init.
//
//   1. Every effect section with an older schema, the live one and each
//      preset's, runs through the effect's Migrate hook (MigrateEffectSections).
//   2. The live section's schema is checked: a newer one than the effect's
//      (firmware downgrade) is reported and read tolerantly, as is.
//   3. The live section is applied; one that does not parse gives the effect
//      its defaults, and the stored text stays as it is.
//
// Core 0 only.

#pragma once

#include <pedal/effect.h>
#include <pedal/settings.h>
#include <pedal/settings_codec.h>

#include <optional>
#include <vector>

namespace pedal {

struct EffectSettingsReport {
    std::vector<MigrationOutcome> migrations;     // the sections that had an older schema
    std::optional<unsigned> storedSchema;         // the live section's; nothing: unreadable
    std::optional<SettingsCodecError> liveError;  // the live section did not apply: defaults

    // The live section was written by a newer version of the effect.
    [[nodiscard]] bool NewerSchema(unsigned effectSchema) const noexcept {
        return storedSchema.has_value() && *storedSchema > effectSchema;
    }

    // A section was migrated: the payload should be saved.
    [[nodiscard]] bool PayloadChanged() const noexcept;

    // A section was written with an older schema than the effect's: saving
    // would put the newer schema on the card. Firmware on trial holds its
    // saves back then, so a rollback still finds settings the previous
    // firmware can read (design D5, task 20.8).
    [[nodiscard]] bool OlderSchemaLoaded() const noexcept { return !migrations.empty(); }
};

[[nodiscard]] EffectSettingsReport HandOverEffectSettings(EffectBase& effect,
                                                          SettingsPayload& payload);

}  // namespace pedal
