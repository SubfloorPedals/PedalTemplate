/*
 *  footswitch.h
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

// The bypass footswitch (design D12, task 17.2), owned by the framework and
// never declared as a control. Sampled from the 1 kHz timer interrupt on core
// 0 and debounced at 20 ms; a press counts when the closed contact is
// accepted, so the pedal switches on the way down, not on release. The main
// loop takes the presses.
//
// Sample: timer interrupt. TakePresses: main loop. No allocation, no locks.

#pragma once

#include <pedal/debounce.h>

#include <atomic>
#include <chrono>
#include <cstdint>

namespace pedal {

class Footswitch {
public:
    // closed: the contact at startup. Held down at power-on, it counts only
    // after a release and a new press.
    explicit Footswitch(bool closed = false) noexcept : m_debouncer(closed) {}

    // Before the sampling starts: the contact as it is now, no presses.
    void Start(bool closed) noexcept {
        m_debouncer = Debouncer(closed);
        m_presses.store(0, std::memory_order_relaxed);
    }

    void Sample(bool closed, std::chrono::milliseconds now) noexcept;

    // Presses since the last call.
    [[nodiscard]] std::uint32_t TakePresses() noexcept {
        return m_presses.exchange(0, std::memory_order_relaxed);
    }

private:
    Debouncer m_debouncer;
    std::atomic<std::uint32_t> m_presses{0};

    static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
                  "the interrupt counts, the main loop takes");
};

}  // namespace pedal
