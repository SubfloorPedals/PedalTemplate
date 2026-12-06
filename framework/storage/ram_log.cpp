/*
 *  ram_log.cpp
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

#include "storage/ram_log.h"

#include <array>

namespace {

// In BSS rather than in the kernel object, which lives on core 0's stack.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the ring's storage
std::array<char, kRamLogSize> s_Storage{};

}  // namespace

CRamLogDevice::CRamLogDevice(CDevice* tee) : m_Lock(IRQ_LEVEL), m_Buffer(s_Storage), m_pTee(tee) {}

int CRamLogDevice::Write(const void* pBuffer, size_t nCount) {
    if (m_pTee != nullptr) {
        m_pTee->Write(pBuffer, nCount);
    }
    m_Lock.Acquire();
    m_Buffer.Write(std::span<const char>(static_cast<const char*>(pBuffer), nCount));
    m_Lock.Release();
    return static_cast<int>(nCount);
}

std::size_t CRamLogDevice::Drain(std::span<char> out) {
    m_Lock.Acquire();
    const std::size_t count = m_Buffer.Drain(out);
    m_Lock.Release();
    return count;
}

std::uint64_t CRamLogDevice::TakeLostBytes() {
    m_Lock.Acquire();
    const std::uint64_t lost = m_Buffer.TakeLostBytes();
    m_Lock.Release();
    return lost;
}

std::size_t CRamLogDevice::Pending() {
    m_Lock.Acquire();
    const std::size_t pending = m_Buffer.Pending();
    m_Lock.Release();
    return pending;
}
