/*
 *  effect_settings.cpp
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

#include <pedal/effect_settings.h>

#include <algorithm>

namespace pedal {

const char* SettingsCodecErrorName(SettingsCodecError error) noexcept {
    switch (error) {
        case SettingsCodecError::Malformed:
            return "malformed";
        case SettingsCodecError::Serialization:
            return "not serializable";
    }
    return "unknown";
}

bool EffectSettingsReport::PayloadChanged() const noexcept {
    return std::ranges::any_of(migrations,
                               [](const MigrationOutcome& outcome) { return outcome.migrated; });
}

EffectSettingsReport HandOverEffectSettings(EffectBase& effect, SettingsPayload& payload) {
    EffectSettingsReport report;
    report.migrations = MigrateEffectSections(payload, effect.SettingsSchema(), effect);
    report.storedSchema = ReadEffectSchema(payload.effect.str);
    if (auto applied = effect.ApplySettings(payload.effect.str); !applied) {
        report.liveError = applied.error();
        // An empty object always reads: every member at its default.
        static_cast<void>(effect.ApplySettings(kEmptyEffectSection));
    }
    return report;
}

}  // namespace pedal
