/*
 *  debounce.cpp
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

#include <pedal/debounce.h>

namespace pedal {

std::optional<bool> Debouncer::Update(bool level, std::chrono::milliseconds now) noexcept {
    if (level != m_candidate) {
        // Every edge restarts the clock: bounce keeps the level from settling.
        m_candidate = level;
        m_since = now;
        return std::nullopt;
    }
    if (m_candidate == m_level || now - m_since < m_stableTime) {
        return std::nullopt;
    }
    m_level = m_candidate;
    return m_level;
}

}  // namespace pedal
