/*
 *  settings_store.h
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

// Settings store (settings-storage spec, design D10): the live settings
// document in RAM, loaded at startup from settings.0.json and
// settings.1.json on partition 4, and saved by the coalescing writer on
// core 0's main loop to the file that does not hold the newest valid
// document.
//
// The effect-setup step migrates the effect sections and hands the live one
// to the effect (pedal::HandOverEffectSettings) after Load(); clamping the
// control values to their declarations follows with the controls (task
// group 16).
//
// Core 0 only.

#pragma once

#include <pedal/save_scheduler.h>
#include <pedal/settings.h>
#include <pedal/settings_envelope.h>

#include <chrono>
#include <optional>

#include "storage/settings_volume.h"

class CSettingsStore {
public:
    explicit CSettingsStore(CSettingsVolume& volume);

    // Startup: loads the newest valid document, or defaults when there is
    // none or the card is not usable (storageAvailable false). Logs which.
    void Load(bool storageAvailable);

    [[nodiscard]] const pedal::SettingsPayload& Payload() const { return m_Payload; }

    // The live settings for a change; the writer saves them later.
    [[nodiscard]] pedal::SettingsPayload& Change();

    // Main loop: saves a pending change when the scheduler allows it.
    void Poll(std::chrono::milliseconds now);

    // Before a reboot the framework requested: saves a pending change at
    // once. False if it could not be saved or saves are held.
    bool Flush(std::chrono::milliseconds now);

    // Firmware on trial that loaded settings of an older effect schema holds
    // its saves back until it confirms itself (design D5, task 20.8): a
    // rollback then still finds settings the previous firmware can read.
    // Changes stay pending and are saved once the hold ends.
    void HoldSaves(bool hold);
    [[nodiscard]] bool SavesHeld() const { return m_Held; }

private:
    void Save(std::chrono::milliseconds now);
    pedal::LoadResult LoadFile(pedal::SettingsFile file);

    CSettingsVolume* m_pVolume;
    bool m_Available = false;
    bool m_Held = false;
    pedal::SettingsPayload m_Payload;
    std::optional<pedal::SettingsLocation> m_Newest;  // nothing: no valid document on the card
    pedal::SaveScheduler m_Scheduler;
};
