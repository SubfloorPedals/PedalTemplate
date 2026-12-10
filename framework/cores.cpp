/*
 *  cores.cpp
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

#include "cores.h"

#include <circle/synchronize.h>

namespace {

constexpr unsigned kAudioCore = 1;
constexpr unsigned kRenderCore = 2;

}  // namespace

CPedalCores::CPedalCores(CMemorySystem* pMemorySystem) : CMultiCoreSupport(pMemorySystem) {}

void CPedalCores::Run(unsigned nCore) {
    if (nCore == kAudioCore) {
        RunAudioCore();
    } else if (nCore == kRenderCore) {
        RunRenderCore();
    }
    // Core 3 has nothing to do yet; returning halts it.
}

void CPedalCores::StartAudio(IAudioLoop& loop) {
    m_pAudioLoop.store(&loop, std::memory_order_release);
    DataSyncBarrier();
    SendEvent();
}

void CPedalCores::StartRender(IRenderLoop& loop) {
    m_pRenderLoop.store(&loop, std::memory_order_release);
    DataSyncBarrier();
    SendEvent();
}

std::uint64_t CPedalCores::AudioBlocks() const {
    return m_AudioBlocks.load(std::memory_order_relaxed);
}

void CPedalCores::RunAudioCore() {
    IAudioLoop* loop = nullptr;
    while ((loop = m_pAudioLoop.load(std::memory_order_acquire)) == nullptr) {
        WaitForEvent();
    }
    for (;;) {
        loop->ProcessBlock();
        m_AudioBlocks.fetch_add(1, std::memory_order_relaxed);
    }
}

void CPedalCores::RunRenderCore() {
    IRenderLoop* loop = nullptr;
    while ((loop = m_pRenderLoop.load(std::memory_order_acquire)) == nullptr) {
        WaitForEvent();
    }
    for (;;) {
        loop->RenderNext();
    }
}
