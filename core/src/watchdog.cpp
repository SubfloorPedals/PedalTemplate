/*
 *  watchdog.cpp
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

#include <pedal/watchdog.h>

namespace pedal {

bool WatchdogGate::Poll(std::chrono::milliseconds now, std::uint64_t audioBlocks,
                        bool audioRunning) noexcept {
    if (m_lastService.has_value() && now - *m_lastService < kWatchdogServiceInterval) {
        return false;
    }
    // A stalled audio loop keeps the count; the main loop then stops re-arming.
    if (audioRunning && audioBlocks == m_lastBlocks) {
        return false;
    }
    m_lastService = now;
    m_lastBlocks = audioBlocks;
    return true;
}

}  // namespace pedal
