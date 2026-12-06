/*
 *  ram_log.h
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

// RAM log (design D6): the target device of Circle's logger. It keeps the
// log text in a RAM ring (pedal::LogBuffer) until the log writer on core 0
// drains it to partition 4, and copies it to the UART as it arrives.
//
// Circle's logger calls Write() outside its own lock, from any core and from
// interrupt handlers, so the ring has its own IRQ-level spin lock. Core 1's
// audio loop must not log (no locks in real-time code).

#pragma once

#include <circle/device.h>
#include <circle/spinlock.h>
#include <circle/types.h>
#include <pedal/limits.h>
#include <pedal/log_buffer.h>

#include <cstddef>
#include <cstdint>
#include <span>

// Holds the log of a few minutes at normal verbosity, and the whole startup.
inline constexpr std::size_t kRamLogSize = 64 * pedal::kKiB;

class CRamLogDevice final : public CDevice {
public:
    // tee: device that receives a copy of every write (the UART), or nullptr.
    // Only one instance may exist: the ring's storage is static.
    explicit CRamLogDevice(CDevice* tee);

    // Called by Circle's logger.
    int Write(const void* pBuffer, size_t nCount) override;

    // Moves the oldest pending text into out; returns how many bytes.
    std::size_t Drain(std::span<char> out);

    // Bytes overwritten before they were drained since the last call.
    std::uint64_t TakeLostBytes();

    // Bytes waiting to be drained.
    std::size_t Pending();

    [[nodiscard]] static constexpr std::size_t Capacity() { return kRamLogSize; }

private:
    CSpinLock m_Lock;  // IRQ level: Write() may run in an interrupt handler
    pedal::LogBuffer m_Buffer;
    CDevice* m_pTee;
};
