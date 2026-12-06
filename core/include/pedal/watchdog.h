/*
 *  watchdog.h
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

// Watchdog servicing rule (framework-startup spec, design D6, D12). Core 0's
// main loop asks the gate before it re-arms the hardware watchdog. The main
// loop is alive by the fact that it asks; the audio loop on core 1, once it
// runs, must have completed blocks since the last re-arm. If either stops,
// nobody re-arms and the watchdog resets the pedal, which drops the relay to
// bypass.
//
// No allocation; core 0.

#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace pedal {

// Timeout while the pedal runs (true-bypass spec: default 2 s).
inline constexpr unsigned kWatchdogSeconds = 2;

// Timeout during startup: the watchdog may still run from the bootloader's
// trial (15 s), and single startup steps such as the SD card init take a
// noticeable part of 2 s. The startup sequence re-arms it after every step;
// the BCM2835 watchdog allows at most 15 s.
inline constexpr unsigned kStartupWatchdogSeconds = 15;

// How often the main loop re-arms the watchdog when the gate allows it: often
// enough to stay far from the timeout, rare enough that a few audio blocks
// (1.3 ms each) always complete in between.
inline constexpr std::chrono::milliseconds kWatchdogServiceInterval{250};

static_assert(kWatchdogServiceInterval < std::chrono::seconds{kWatchdogSeconds} / 2,
              "the watchdog must be re-armed well within its timeout");

class WatchdogGate {
public:
    // now: monotonic time. audioBlocks: core 1's count of completed blocks.
    // audioRunning: the audio loop has been started (not in the degraded
    // path). Returns true when the caller shall re-arm the watchdog now.
    [[nodiscard]] bool Poll(std::chrono::milliseconds now, std::uint64_t audioBlocks,
                            bool audioRunning) noexcept;

private:
    std::optional<std::chrono::milliseconds> m_lastService;
    std::uint64_t m_lastBlocks = 0;
};

}  // namespace pedal
