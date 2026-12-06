/*
 *  kernel.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-05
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

// Codec Zero bring-up spike (OpenSpec change add-pedal-firmware-template,
// task group 2). Throwaway code: it answers which DA7212 register sequence and
// clock mode work, the framework's sound controller is written afterwards.

#pragma once

#include <circle/actled.h>
#include <circle/devicenameservice.h>
#include <circle/exceptionhandler.h>
#include <circle/gpiopin.h>
#include <circle/i2cmaster.h>
#include <circle/interrupt.h>
#include <circle/koptions.h>
#include <circle/logger.h>
#include <circle/screen.h>
#include <circle/serial.h>
#include <circle/sound/i2ssoundbasedevice.h>
#include <circle/timer.h>
#include <circle/types.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>

#include "codec_bus.h"

enum TShutdownMode { ShutdownNone, ShutdownHalt, ShutdownReboot };

// Selected with `clock=` in cmdline.txt.
enum class ClockMode {
    CodecMaster,  // DA7212 PLL from the onboard MCLK, codec drives BCLK/LRCLK (Pi reference)
    PiMaster,     // Pi drives BCLK/LRCLK, DA7212 PLL in sample-rate-matching mode
};

// Selected with `test=` in cmdline.txt.
enum class SpikeTest {
    Probe,          // reset, signature check and register dump, no audio
    CodecLoopback,  // AUX in -> ADC -> DAC -> AUX out inside the codec
    Tone,           // 1 kHz sine from the Pi over I2S
    PiLoopback,     // AUX in -> ADC -> I2S -> Pi -> I2S -> DAC -> AUX out
};

class CKernel {
public:
    CKernel();
    ~CKernel() = default;
    CKernel(const CKernel&) = delete;
    CKernel& operator=(const CKernel&) = delete;
    CKernel(CKernel&&) = delete;
    CKernel& operator=(CKernel&&) = delete;

    bool Initialize();
    TShutdownMode Run();

private:
    // Task 2.2: wake the chip, soft reset, compare reset defaults.
    bool Probe();
    // Task 2.3: references, interface level, sample rate and DAI format.
    bool PowerUp();
    // Task 2.4: PLL dividers and DAI clock role. In pi-master mode the PLL
    // is switched to sample-rate matching after the Pi's clocks run.
    bool ConfigureClocks();
    bool StartSampleRateMatching();
    bool WaitForPll(std::uint8_t lockMask, unsigned timeoutMs);
    // Task 2.5: analog and digital routing to AUX out.
    bool ConfigureRouting();
    // Writes each step and logs values that do not read back; fails only on
    // bus errors.
    bool ApplySteps(std::span<const pedal::da7212::RegValue> steps);
    // Task 2.6: Circle I2S device without controller probing.
    bool StartI2s();

    void FillToneQueue();
    void CopyInputToOutput();
    void LogPllStatus();
    void DumpRegisters();
    void SignalResult(bool ok);

    CActLED m_ActLED;
    CKernelOptions m_Options;
    CDeviceNameService m_DeviceNameService;
    CScreenDevice m_Screen;
    CSerialDevice m_Serial;
    CExceptionHandler m_ExceptionHandler;
    CInterruptSystem m_Interrupt;
    CTimer m_Timer;
    CLogger m_Logger;
    CI2CMaster m_I2CMaster;
    CodecBus m_Codec;
    CGPIOPin m_GreenLed;  // Codec Zero LED, on when the spike's setup succeeded
    CGPIOPin m_RedLed;    // Codec Zero LED, on when a step failed

    ClockMode m_ClockMode = ClockMode::CodecMaster;
    SpikeTest m_Test = SpikeTest::Tone;
    std::unique_ptr<CI2SSoundBaseDevice> m_Sound;

    // 1 kHz at 48 kHz is exactly 48 frames per period, so a block of whole
    // periods can be queued again and again without tracking the phase.
    static constexpr unsigned kTonePeriodFrames = 48;
    static constexpr unsigned kToneBlockFrames = 4 * kTonePeriodFrames;
    std::array<std::int32_t, 2 * kToneBlockFrames> m_ToneBlock{};  // interleaved L/R
    unsigned m_DroppedWrites = 0;
};
