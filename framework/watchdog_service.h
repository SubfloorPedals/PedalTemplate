/*
 *  watchdog_service.h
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

// Hardware watchdog on core 0 (framework-startup spec, design D6). During
// startup it runs with kStartupWatchdogSeconds and is re-armed after every
// step; afterwards the main loop re-arms it with kWatchdogSeconds, but only
// when pedal::WatchdogGate sees the audio loop making progress.

#pragma once

#include <circle/bcmwatchdog.h>
#include <pedal/watchdog.h>

#include <chrono>
#include <cstdint>

class CWatchdogService {
public:
    // Arms the watchdog for startup; it may already run from the bootloader.
    void StartForStartup();

    // Re-arms the startup timeout, if StartForStartup() was called.
    void ServiceStartup();

    // Main loop: re-arms the steady-state timeout when the gate allows it.
    void Service(std::chrono::milliseconds now, std::uint64_t audioBlocks, bool audioRunning);

private:
    CBcmWatchdog m_Watchdog;
    pedal::WatchdogGate m_Gate;
    bool m_Started = false;
};
