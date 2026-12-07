/*
 *  audio_engine.h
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

// The audio loop body on core 1 (design D6, tasks 14.5 and 14.6): waits for
// one input block in the I2S read queue, converts it to float, lets the
// processor (the effect) fill the output, converts it back and queues it.
// CPedalCores counts the completed blocks for the watchdog; this class
// counts dropouts for the log.
//
// A dropout is a block the stream lost because core 1 was late: the read
// queue was full when it came for the next block (input was discarded, and
// the output ran dry), or the write queue had no room left for a block.
//
// Real time: no heap, no logging. Circle's queue calls take a spin lock
// shared only with the I2S DMA interrupt, never with non-real-time code.

#pragma once

#include <circle/sound/soundbasedevice.h>
#include <pedal/audio_block.h>
#include <pedal/audio_config.h>
#include <pedal/audio_convert.h>

#include <array>
#include <atomic>
#include <cstdint>

#include "cores.h"

class CAudioEngine final : public IAudioLoop {
public:
    CAudioEngine() = default;

    // Core 0, before CPedalCores::StartAudio: binds the running stream and
    // the processor, empties both queues, and queues one block of silence,
    // so that the output always has a block in flight.
    void Prepare(CSoundBaseDevice& sound, pedal::IAudioProcessor& processor);

    // IAudioLoop, core 1.
    void ProcessBlock() noexcept override;

    // Any core: dropouts since the start.
    [[nodiscard]] std::uint64_t Dropouts() const;

private:
    CSoundBaseDevice* m_pSound = nullptr;
    pedal::IAudioProcessor* m_pProcessor = nullptr;
    pedal::CodecBlock m_In{};
    pedal::CodecBlock m_Out{};
    pedal::AudioBlockBuffers m_Buffers;
    std::atomic<std::uint64_t> m_Dropouts{0};

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
                  "core 1 counts, core 0 reads, without locks");
};
