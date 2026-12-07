/*
 *  sound_device.cpp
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

#include "audio/sound_device.h"

#include <circle/logger.h>
#include <pedal/audio_config.h>

namespace {

constexpr const char* kFrom = "i2s";

// Circle's chunk size counts words: one per channel and frame.
constexpr unsigned kChunkWords = pedal::kBlockSamples;
constexpr unsigned kQueueFrames = pedal::kQueueBlocks * pedal::kBlockFrames;
constexpr bool kPiIsSlave = pedal::kCodecClockMode == pedal::CodecClockMode::CodecMaster;

}  // namespace

CPedalSoundDevice::CPedalSoundDevice(CInterruptSystem* pInterrupt, CSoundController* pController)
    // No I2C master: Circle must not probe for a controller. Its probe would
    // try the WM8960, which shares address 0x1A with the DA7212.
    : CI2SSoundBaseDevice(pInterrupt, pedal::kSampleRateHz, kChunkWords, kPiIsSlave, nullptr, 0,
                          DeviceModeTXRX),
      m_pController(pController) {}

bool CPedalSoundDevice::AllocateQueues() {
    if (!AllocateQueueFrames(kQueueFrames) || !AllocateReadQueueFrames(kQueueFrames)) {
        CLogger::Get()->Write(kFrom, LogError, "cannot allocate the sound queues");
        return false;
    }
    SetWriteFormat(SoundFormatSigned24_32, pedal::kAudioChannels);
    SetReadFormat(SoundFormatSigned24_32, pedal::kAudioChannels);
    return true;
}
