/*
 *  display_status.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-10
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

// The framework's own screens (design D13, display-support spec "Framework
// status on display"; task 21.6). Core 0 selects what the display shows from
// the same state that drives the status LED: during a firmware update the
// update progress, on an audio fault a fault screen, otherwise the effect's
// frame. Core 2 draws the status screens in place of the effect's frame.
//
// Freestanding, no allocation.

#pragma once

#include <pedal/canvas.h>
#include <pedal/status_indication.h>
#include <pedal/update_session.h>

#include <cstdint>
#include <optional>

namespace pedal {

enum class DisplayScreen : std::uint8_t {
    Effect,  // the effect's frame
    Update,  // firmware update in progress
    Fault,   // audio fault: the pedal stays in bypass
};

struct DisplayStatus {
    DisplayScreen screen = DisplayScreen::Effect;
    std::uint32_t received = 0;  // update: bytes written so far
    std::uint32_t size = 0;      // update: image size; 0 while unknown

    friend constexpr bool operator==(const DisplayStatus&, const DisplayStatus&) = default;
};

// What the display shows for the status LED's indication and the update
// session's progress (none outside a receiving session).
[[nodiscard]] DisplayStatus SelectDisplayStatus(StatusIndication indication,
                                                std::optional<UpdateProgress> progress) noexcept;

// Progress of an update in percent, 0 to 100; 0 while the size is unknown.
[[nodiscard]] unsigned UpdatePercent(const DisplayStatus& status) noexcept;

// Draws the status screen for `status` over the whole canvas. Returns false,
// drawing nothing, for DisplayScreen::Effect.
bool DrawStatusScreen(Canvas& canvas, const DisplayStatus& status) noexcept;

}  // namespace pedal
