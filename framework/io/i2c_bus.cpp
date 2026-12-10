/*
 *  i2c_bus.cpp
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

#include "i2c_bus.h"

CI2CBus::CI2CBus(unsigned nDevice, bool bFastMode)
    : m_nDevice(nDevice), m_Master(nDevice, bFastMode ? TRUE : FALSE) {}

bool CI2CBus::Initialize() {
    if (!m_bInitialized) {
        m_bInitialized = true;
        m_bAvailable = m_Master.Initialize() != FALSE;
    }
    return m_bAvailable;
}

CI2CBus::CGuard::CGuard(CI2CBus& bus) : m_pLock(&bus.m_Lock) {
    m_pLock->Acquire();
}

CI2CBus::CGuard::~CGuard() {
    m_pLock->Release();
}
