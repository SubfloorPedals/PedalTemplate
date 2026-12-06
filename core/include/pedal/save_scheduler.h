/*
 *  save_scheduler.h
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

// When the settings writer saves (settings-storage spec "Deferred, coalesced
// writes", design D10). A change is written at the next poll once
// kSettingsSaveInterval has passed since the previous write attempt, so a
// burst of changes costs at most one write per interval, and the last change
// of a burst is on the card at most one interval later. A single change after
// a quiet period (a footswitch press) is written at once.
//
// No allocation; core 0.

#pragma once

#include <chrono>
#include <optional>

namespace pedal {

inline constexpr std::chrono::milliseconds kSettingsSaveInterval{2000};

class SaveScheduler {
public:
    void MarkChanged() noexcept { m_pending = true; }

    [[nodiscard]] bool Pending() const noexcept { return m_pending; }

    // A pending change may be written now.
    [[nodiscard]] bool Due(std::chrono::milliseconds now) const noexcept;

    // The change was written, or cannot be written however often it is tried
    // (a document over the size limit): nothing is pending any more.
    void Done(std::chrono::milliseconds now) noexcept;

    // The write failed: the change stays pending for the next interval.
    void Retry(std::chrono::milliseconds now) noexcept;

private:
    bool m_pending = false;
    std::optional<std::chrono::milliseconds> m_lastAttempt;
};

}  // namespace pedal
