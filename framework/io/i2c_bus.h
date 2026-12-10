/*
 *  i2c_bus.h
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

// I2C1 (GPIO 2/3), shared by the DA7212 on core 0 and an I2C display on
// core 2 (design D13, task 21.4). CI2CMaster keeps single transfers apart;
// this bus lock keeps whole transactions apart (a register read is an
// address write plus a read, a display band a command write plus a data
// write), so the codec and the display never interleave inside one.
//
//   {
//       const CI2CBus::CGuard guard(bus);
//       bus.Master()->Write(...);
//       bus.Master()->Read(...);
//   }
//
// The lock is a spin lock at task level: cores 0 and 2 only, never core 1
// (audio) or an interrupt handler. A holder keeps it for one transaction:
// the display releases it after each band of 8 rows (about 3.5 ms at
// 400 kHz), so codec control waits at most that long.

#pragma once

#include <circle/i2cmaster.h>
#include <circle/spinlock.h>

class CI2CBus {
public:
    // Fast mode (400 kHz) when an I2C display shares the bus; the DA7212
    // takes up to 1 MHz.
    CI2CBus(unsigned nDevice, bool bFastMode);

    CI2CBus(const CI2CBus&) = delete;
    CI2CBus& operator=(const CI2CBus&) = delete;
    CI2CBus(CI2CBus&&) = delete;
    CI2CBus& operator=(CI2CBus&&) = delete;
    ~CI2CBus() = default;

    // Core 0: starts the controller. Later calls return the first result.
    bool Initialize();

    [[nodiscard]] unsigned Device() const { return m_nDevice; }

    // For transfers inside a CGuard.
    [[nodiscard]] CI2CMaster* Master() { return &m_Master; }

    // Holds the bus for its lifetime.
    class CGuard {
    public:
        explicit CGuard(CI2CBus& bus);
        ~CGuard();

        CGuard(const CGuard&) = delete;
        CGuard& operator=(const CGuard&) = delete;
        CGuard(CGuard&&) = delete;
        CGuard& operator=(CGuard&&) = delete;

    private:
        CSpinLock* m_pLock;
    };

private:
    unsigned m_nDevice;
    CI2CMaster m_Master;
    CSpinLock m_Lock{TASK_LEVEL};
    bool m_bInitialized = false;
    bool m_bAvailable = false;
};
