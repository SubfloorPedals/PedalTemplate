/*
 *  sound_device.h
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

// The I2S stream to the Codec Zero (design D6, D7; tasks 14.3 and 14.4):
// Circle's I2S device at the build-time rate, input and output, one DMA
// chunk per audio block, created without Circle's controller probe (no I2C
// master), with the DA7212 controller attached instead. The read and write
// queues hold kQueueBlocks blocks of signed 24-bit samples in 32-bit words.
//
// The Pi's PCM block is clock slave when the codec is clock master
// (pedal::kCodecClockMode), and master otherwise.
//
// Created on core 0 at the audio-stream startup step; after Start(), only the
// DMA interrupt and the audio loop on core 1 use its queues.

#pragma once

#include <circle/interrupt.h>
#include <circle/sound/i2ssoundbasedevice.h>
#include <circle/sound/soundcontroller.h>

class CPedalSoundDevice final : public CI2SSoundBaseDevice {
public:
    CPedalSoundDevice(CInterruptSystem* pInterrupt, CSoundController* pController);

    // Allocates the read and write queues and sets their sample format.
    bool AllocateQueues();

    // The attached DA7212 controller, in place of a probed one.
    CSoundController* GetController() override { return m_pController; }

private:
    CSoundController* m_pController;
};
