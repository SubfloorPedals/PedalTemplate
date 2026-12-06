/*
 *  cores.h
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

// Multi-core split (design D6). Core 0 runs Circle, the startup sequence and
// the main loop (CKernel). Core 1 waits until the startup sequence starts the
// audio loop, then runs it block by block and counts the blocks for the
// watchdog. Core 2 is reserved for display rendering and core 3 for effects
// that need more DSP; both halt for now.

#pragma once

#include <circle/memory.h>
#include <circle/multicore.h>

#include <atomic>
#include <cstdint>

// The audio loop body, run on core 1 (real time: no heap, locks or logging).
class IAudioLoop {
public:
    IAudioLoop() = default;
    IAudioLoop(const IAudioLoop&) = delete;
    IAudioLoop& operator=(const IAudioLoop&) = delete;
    IAudioLoop(IAudioLoop&&) = delete;
    IAudioLoop& operator=(IAudioLoop&&) = delete;

    // Waits for the next input block, processes it and queues the output.
    virtual void ProcessBlock() noexcept = 0;

protected:
    ~IAudioLoop() = default;
};

class CPedalCores final : public CMultiCoreSupport {
public:
    explicit CPedalCores(CMemorySystem* pMemorySystem);

    // Entry of cores 1 to 3, called by Circle once Initialize() started them.
    void Run(unsigned nCore) override;

    // Core 0: lets core 1 run the given loop, once. The loop must outlive
    // the system.
    void StartAudio(IAudioLoop& loop);

    // Blocks completed by core 1 so far.
    [[nodiscard]] std::uint64_t AudioBlocks() const;

private:
    void RunAudioCore();

    std::atomic<IAudioLoop*> m_pAudioLoop{nullptr};
    std::atomic<std::uint64_t> m_AudioBlocks{0};

    static_assert(std::atomic<IAudioLoop*>::is_always_lock_free &&
                      std::atomic<std::uint64_t>::is_always_lock_free,
                  "core 0 and core 1 share these without locks");
};
