/*
 *  da7212_controller.h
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

// Sound controller for the DA7212 on the Raspberry Pi Codec Zero (design D7,
// tasks 14.1 and 14.2). Configures the codec over I2C for the build-time
// stream (pedal/audio_config.h): power-up, PLL, I2S format, AUX IN -> ADC and
// DAC -> AUX OUT routing, output volume, and a ramped output mute used for
// click suppression.
//
// PROVISIONAL: the register sequence is the datasheet-derived one of the
// Codec Zero spike (docs/dev/codec-zero.md). The change `hardware-tests`
// verifies it on hardware; findings there update pedal/da7212.h and this
// controller.
//
// It is attached to the I2S device by CPedalSoundDevice instead of Circle's
// controller probe, which would try the WM8960 at the same I2C address.
//
// Core 0 only: I2C transfers and delays. Each register access holds the
// I2C bus lock (CI2CBus), which an I2C display on core 2 shares.

#pragma once

#include <circle/sound/soundcontroller.h>
#include <circle/timer.h>
#include <pedal/da7212.h>

#include <cstdint>
#include <optional>
#include <span>

#include "io/i2c_bus.h"

class CDA7212SoundController final : public CSoundController {
public:
    CDA7212SoundController(CI2CBus* pBus, CTimer* pTimer);

    // Wakes the codec, soft-resets it and identifies it by its reset
    // defaults (the DA7212 has no chip ID). False for any other device.
    boolean Probe() override;

    // After Probe: power, sample rate, I2S format, clocks and routing, with
    // the output muted. In codec-master mode it waits for PLL lock.
    bool Configure();

    // Pi-master mode only, once the Pi's I2S clocks run: switches the PLL to
    // sample-rate matching and waits for its lock.
    bool StartSampleRateMatching();

    // Ramped output mute (headphone amplifiers, which drive AUX OUT).
    bool SetMute(bool muted);

    // Output volume in dB, kHpGainMinDb to kHpGainMaxDb, ramped.
    bool SetVolume(int db);

    // CSoundController: one fixed route, so only the AUX jacks; mute and
    // volume on the output, both channels together.
    u32 GetOutputProperties() const override { return 0; }
    u32 GetInputProperties() const override { return 0; }
    boolean EnableJack(TJack jack) override;
    const TControlInfo GetControlInfo(TControl control, TJack jack,
                                      TChannel channel) const override;
    boolean SetControl(TControl control, TJack jack, TChannel channel, int nValue) override;

private:
    [[nodiscard]] bool Write(pedal::da7212::Reg reg, std::uint8_t value);
    [[nodiscard]] std::optional<std::uint8_t> Read(pedal::da7212::Reg reg);
    [[nodiscard]] bool WriteVerified(pedal::da7212::Reg reg, std::uint8_t value);
    [[nodiscard]] bool Update(pedal::da7212::Reg reg, std::uint8_t set);
    [[nodiscard]] bool ApplySteps(std::span<const pedal::da7212::RegValue> steps);
    [[nodiscard]] bool Wake();
    [[nodiscard]] bool ConfigureClocks();
    [[nodiscard]] bool WaitForPll(std::uint8_t lockMask, unsigned timeoutMs);

    CI2CBus* m_pBus;
    CTimer* m_pTimer;
    bool m_Muted = true;
    int m_VolumeDb = 0;
};
