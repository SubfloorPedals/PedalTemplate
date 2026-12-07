/*
 *  audio_engine.cpp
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

#include "audio/audio_engine.h"

#include <circle/timer.h>

#include <cstddef>

namespace {

constexpr unsigned kBlockFrames = pedal::kBlockFrames;
constexpr unsigned kQueueFrames = pedal::kQueueBlocks * pedal::kBlockFrames;
constexpr int kBlockBytes = static_cast<int>(pedal::kBlockSamples * sizeof(std::int32_t));

// Polling interval while waiting for input: a small fraction of a block
// (about 1.3 ms at 64 frames and 48 kHz), so the wait adds little latency
// and the queue's spin lock stays mostly free for the DMA interrupt.
constexpr unsigned kPollIntervalUs = 20;

}  // namespace

void CAudioEngine::Prepare(CSoundBaseDevice& sound, pedal::IAudioProcessor& processor) {
    m_pSound = &sound;
    m_pProcessor = &processor;
    // The read queue filled up while the remaining startup steps ran; core 1
    // would stay a block behind (and count false dropouts) without this.
    // Only the queues: the I2S device's own Flush() also clears the PCM
    // FIFOs of the running stream, which can swap the channels.
    m_pSound->CSoundBaseDevice::Flush();
    m_Out.fill(0);
    static_cast<void>(m_pSound->Write(m_Out.data(), kBlockBytes));
}

void CAudioEngine::ProcessBlock() noexcept {
    unsigned available = 0;
    while ((available = m_pSound->GetReadQueueFramesAvail()) < kBlockFrames) {
        CTimer::SimpleusDelay(kPollIntervalUs);
    }
    if (available >= kQueueFrames) {
        m_Dropouts.fetch_add(1, std::memory_order_relaxed);
    }
    if (m_pSound->Read(m_In.data(), kBlockBytes) != kBlockBytes) {
        m_In.fill(0);  // not reached: a whole block was available
    }

    m_Buffers.Process(m_In, m_Out, *m_pProcessor);

    if (m_pSound->Write(m_Out.data(), kBlockBytes) != kBlockBytes) {
        m_Dropouts.fetch_add(1, std::memory_order_relaxed);
    }
}

std::uint64_t CAudioEngine::Dropouts() const {
    return m_Dropouts.load(std::memory_order_relaxed);
}
