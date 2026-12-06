/*
 *  kernel.h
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

// Bootloader (design D4, ab-boot spec). Single core, no ARM_ALLOW_MULTI_CORE:
// Circle's chainboot requires it.
//
// Pins: the bootloader configures only the PL011 UART on GPIO 14/15 for its
// log (115200 baud). Relay, footswitch and LED pins belong to the effect and
// stay in their reset state, so the relay stays in bypass. There is no screen
// and no activity LED, and the EMMC driver touches no GPIO on the Zero 2 W.

#pragma once

#include <SDCard/emmc.h>
#include <circle/devicenameservice.h>
#include <circle/exceptionhandler.h>
#include <circle/interrupt.h>
#include <circle/koptions.h>
#include <circle/logger.h>
#include <circle/serial.h>
#include <circle/timer.h>
#include <circle/types.h>

#include <optional>

#include "boot_media.h"

enum TShutdownMode { ShutdownHalt, ShutdownChainBoot };

class CKernel {
public:
    CKernel();
    ~CKernel() = default;
    CKernel(const CKernel&) = delete;
    CKernel& operator=(const CKernel&) = delete;
    CKernel(CKernel&&) = delete;
    CKernel& operator=(CKernel&&) = delete;

    bool Initialize();

    // ShutdownChainBoot: the image is registered with EnableChainBoot; main()
    // returns EXIT_REBOOT and Circle jumps to it.
    TShutdownMode Run();

private:
    std::optional<pedal::SelectedBootState> ReadBootState();
    pedal::BootDecision ApplyRecordWrite(const std::optional<pedal::SelectedBootState>& current,
                                         const pedal::BootDecision& decision);
    bool TryBoot(pedal::Slot slot, const std::optional<pedal::SlotImage>& recorded,
                 bool startWatchdog);
    TShutdownMode Halt(const char* reason);

    // Order matters: each member may use the ones above it.
    CKernelOptions m_Options;
    CDeviceNameService m_DeviceNameService;
    CSerialDevice m_Serial;  // polled, no interrupts: usable from the first line
    CExceptionHandler m_ExceptionHandler;
    CInterruptSystem m_Interrupt;
    CTimer m_Timer;
    CLogger m_Logger;
    CEMMCDevice m_EMMC;  // no activity LED: it would be a GPIO
    BootMedia m_Media;
};
