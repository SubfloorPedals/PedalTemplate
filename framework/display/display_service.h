/*
 *  display_service.h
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

// The optional display service (design D13, display-support spec; tasks
// 21.3 to 21.7). The kernel sees only this interface. The implementation
// (display_service.cpp, with Circle's display driver) lives in the display
// library, which the app links only when the effect declares a display:
// pedal::kRegisteredEffect.createDisplay is set only then (task 21.7), and
// every later call goes through the interface's virtual functions, so the
// kernel itself refers to no symbol of the library.
//
// Core 0 starts the service and tells it what to show; core 2 renders and
// pushes frames.

#pragma once

#include <pedal/display_status.h>
#include <pedal/effect.h>
#include <pedal/hardware.h>

#include "cores.h"
#include "io/i2c_bus.h"

struct TDisplayEnvironment {
    CI2CBus* pI2CBus = nullptr;  // initialized; shared with the DA7212
    CPedalCores* pCores = nullptr;
    const pedal::DisplayConfig* pConfig = nullptr;
};

class IDisplayService {
public:
    IDisplayService() = default;
    IDisplayService(const IDisplayService&) = delete;
    IDisplayService& operator=(const IDisplayService&) = delete;
    IDisplayService(IDisplayService&&) = delete;
    IDisplayService& operator=(IDisplayService&&) = delete;

    // Core 0, at the display startup step (before the effect's Init): brings
    // the display up blank and starts the render loop on core 2. False when
    // the display does not respond; nothing runs then.
    [[nodiscard]] virtual bool Start(const TDisplayEnvironment& environment) = 0;

    // Core 0, once the effect's Init succeeded: the effect's frames from now on.
    virtual void ShowEffect(pedal::EffectBase& effect) = 0;

    // Core 0, every main loop pass: what the display shows. A status screen
    // replaces the effect's frame; an unchanged status costs nothing.
    virtual void ShowStatus(const pedal::DisplayStatus& status) = 0;

protected:
    ~IDisplayService() = default;
};
