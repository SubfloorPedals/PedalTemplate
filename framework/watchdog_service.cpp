/*
 *  watchdog_service.cpp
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

#include "watchdog_service.h"

void CWatchdogService::StartForStartup() {
    m_Watchdog.Start(pedal::kStartupWatchdogSeconds);
    m_Started = true;
}

void CWatchdogService::ServiceStartup() {
    if (m_Started) {
        m_Watchdog.Start(pedal::kStartupWatchdogSeconds);
    }
}

void CWatchdogService::Service(std::chrono::milliseconds now, std::uint64_t audioBlocks,
                               bool audioRunning) {
    if (m_Started && m_Gate.Poll(now, audioBlocks, audioRunning)) {
        m_Watchdog.Start(pedal::kWatchdogSeconds);
    }
}
