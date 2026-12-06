/*
 *  boot_state_store.h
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

// The app's access to the two boot-state copies on partition 1 (design D3,
// D5), for the update session and the trial confirmation (task group 20).
// Writes go through CSdCard, so they succeed only in the update and trial
// write modes, and only to the boot-state sectors themselves. A write counts
// only when its sector reads back as the same record, as in the bootloader.
//
// Core 0 only.

#pragma once

#include <circle/types.h>
#include <pedal/boot_state.h>
#include <pedal/limits.h>
#include <pedal/update_session.h>

#include <array>
#include <optional>

#include "storage/sd_card.h"

class CBootStateStore final : public pedal::IBootStateStore {
public:
    explicit CBootStateStore(CSdCard& card);

    // Reads and decodes both copies and selects the newest valid one.
    std::optional<pedal::SelectedBootState> Load() override;

    // Writes the planned record to its copy and verifies it.
    pedal::StorageResult Write(const pedal::BootStateWrite& write) override;

private:
    pedal::DecodeResult ReadCopy(pedal::BootStateCopy copy);

    CSdCard* m_pCard;
    alignas(8) std::array<u8, pedal::kSectorSize> m_Sector{};
};
