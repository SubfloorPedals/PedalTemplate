/*
 *  da7212.h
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

// Register map and clock calculations for the Dialog/Renesas DA7212 codec on
// the Raspberry Pi Codec Zero. Source: DA7212 datasheet, revision 3.6
// (Nov 1, 2024), section 14 and sections 13.25 to 13.29. Circle-free.

#pragma once

#include <pedal/audio_config.h>

#include <array>
#include <cstdint>
#include <optional>

namespace pedal::da7212 {

// 7-bit I2C address (datasheet 13.31). Register access: 8-bit address, 8-bit data.
inline constexpr std::uint8_t kI2cAddress = 0x1A;

// Onboard MCLK oscillator of the Codec Zero (Raspberry Pi's Linux machine
// driver for the board sets this frequency). To be confirmed by the spike.
inline constexpr std::uint32_t kCodecZeroMclkHz = 11'289'600;

// Register addresses (datasheet 14.1). The DA7212 has no chip-ID registers.
enum class Reg : std::uint8_t {
    // Status
    PllStatus = 0x03,
    AuxLGainStatus = 0x04,
    // System initialisation
    CifCtrl = 0x1D,
    DigRoutingDai = 0x21,
    Sr = 0x22,
    References = 0x23,
    PllFracTop = 0x24,
    PllFracBot = 0x25,
    PllInteger = 0x26,
    PllCtrl = 0x27,
    DaiClkMode = 0x28,
    DaiCtrl = 0x29,
    DigRoutingDac = 0x2A,
    // Input gain / select
    AuxLGain = 0x30,
    AuxRGain = 0x31,
    MixinLSelect = 0x32,
    MixinRSelect = 0x33,
    MixinLGain = 0x34,
    MixinRGain = 0x35,
    AdcLGain = 0x36,
    AdcRGain = 0x37,
    AdcFilters1 = 0x38,
    // Output gain / select
    DacFilters5 = 0x40,
    DacFilters1 = 0x44,
    DacLGain = 0x45,
    DacRGain = 0x46,
    CpCtrl = 0x47,
    HpLGain = 0x48,
    HpRGain = 0x49,
    LineGain = 0x4A,
    MixoutLSelect = 0x4B,
    MixoutRSelect = 0x4C,
    // System controller (1)
    SystemModesInput = 0x50,
    SystemModesOutput = 0x51,
    // Control
    AuxLCtrl = 0x60,
    AuxRCtrl = 0x61,
    MixinLCtrl = 0x65,
    MixinRCtrl = 0x66,
    AdcLCtrl = 0x67,
    AdcRCtrl = 0x68,
    DacLCtrl = 0x69,
    DacRCtrl = 0x6A,
    HpLCtrl = 0x6B,
    HpRCtrl = 0x6C,
    LineCtrl = 0x6D,
    MixoutLCtrl = 0x6E,
    MixoutRCtrl = 0x6F,
    // Configuration
    LdoCtrl = 0x90,
    IoCtrl = 0x91,
    GainRampCtrl = 0x92,
    // System controller (2)
    SystemStatus = 0xE0,
    SystemActive = 0xFD,
};

// --- Bit fields --------------------------------------------------------------

// PLL_STATUS (0x03)
inline constexpr std::uint8_t kPllStatusBypassActive = 0x08;
inline constexpr std::uint8_t kPllStatusMclkPresent = 0x04;  // MCLK > 1 MHz
inline constexpr std::uint8_t kPllStatusSrmLock = 0x02;
inline constexpr std::uint8_t kPllStatusLock = 0x01;

// CIF_CTRL (0x1D)
inline constexpr std::uint8_t kCifCtrlSoftReset = 0x80;

// REFERENCES (0x23); bit 7 is reserved with reset value 1 and is kept set.
inline constexpr std::uint8_t kReferencesReserved = 0x80;
inline constexpr std::uint8_t kReferencesBiasEn = 0x08;

// DAI_CLK_MODE (0x28)
inline constexpr std::uint8_t kDaiClkModeMaster = 0x80;  // DAI_CLK_EN: BCLK/WCLK outputs
inline constexpr std::uint8_t kDaiClkModeBclks64 = 0x01;

// DAI_CTRL (0x29)
inline constexpr std::uint8_t kDaiCtrlEnable = 0x80;
inline constexpr std::uint8_t kDaiCtrlOutputEnable = 0x40;
inline constexpr std::uint8_t kDaiCtrlWordLength24 = 0x08;
inline constexpr std::uint8_t kDaiCtrlFormatI2s = 0x00;

// DIG_ROUTING_DAC (0x2A)
inline constexpr std::uint8_t kDigRoutingDacFromDai = 0x32;  // reset value: DAI left/right
inline constexpr std::uint8_t kDigRoutingDacFromAdc =
    0x10;  // DAC_R <- ADC right, DAC_L <- ADC left

// MIXIN_x_SELECT (0x32, 0x33)
inline constexpr std::uint8_t kMixinSelectAux = 0x01;

// MIXOUT_x_SELECT (0x4B, 0x4C)
inline constexpr std::uint8_t kMixoutSelectAux = 0x01;
inline constexpr std::uint8_t kMixoutSelectDac = 0x08;

// CP_CTRL (0x47)
inline constexpr std::uint8_t kCpCtrlEnable = 0x80;

// Common bits of the *_CTRL registers 0x60 to 0x6F (positions per register map).
inline constexpr std::uint8_t kCtrlAmpEnable = 0x80;     // *_AMP_EN, ADC_x_EN, DAC_x_EN
inline constexpr std::uint8_t kCtrlMute = 0x40;          // *_MUTE_EN
inline constexpr std::uint8_t kCtrlRamp = 0x20;          // *_RAMP_EN
inline constexpr std::uint8_t kCtrlMixEnable = 0x08;     // MIXIN_x_MIX_EN, MIXOUT_x_MIX_EN
inline constexpr std::uint8_t kCtrlOutputEnable = 0x08;  // HP_x_AMP_OE, LINE_AMP_OE

// IO_CTRL (0x91)
inline constexpr std::uint8_t kIoCtrl2V5To3V6 = 0x01;

// SYSTEM_ACTIVE (0xFD)
inline constexpr std::uint8_t kSystemActive = 0x01;

// Gains at 0 dB (register reset values).
inline constexpr std::uint8_t kAuxGain0dB = 0x35;
inline constexpr std::uint8_t kMixinGain0dB = 0x03;
inline constexpr std::uint8_t kAdcGain0dB = 0x6F;
inline constexpr std::uint8_t kDacGain0dB = 0x6F;
inline constexpr std::uint8_t kHpGain0dB = 0x39;

// SR (0x22) sample-rate codes.
enum class SampleRate : std::uint8_t {
    Hz44100 = 0x0A,
    Hz48000 = 0x0B,
    Hz96000 = 0x0F,
};

inline constexpr std::uint32_t kSysClk44k1Family = 11'289'600;  // 256 x 44.1 kHz
inline constexpr std::uint32_t kSysClk48kFamily = 12'288'000;   // 256 x 48 kHz

// SR code for a stream rate, nothing for a rate the controller does not support.
constexpr std::optional<SampleRate> SampleRateCode(std::uint32_t hz) {
    switch (hz) {
        case kRate44k1Hz:
            return SampleRate::Hz44100;
        case kRate48kHz:
            return SampleRate::Hz48000;
        case kRate96kHz:
            return SampleRate::Hz96000;
        default:
            return std::nullopt;
    }
}

// System clock the PLL must produce for a rate: the 44.1 kHz family runs from
// 11.2896 MHz, the 48 kHz family (48 and 96 kHz) from 12.288 MHz.
constexpr std::uint32_t SystemClockHz(SampleRate rate) {
    return rate == SampleRate::Hz44100 ? kSysClk44k1Family : kSysClk48kFamily;
}

// HP_x_GAIN (0x48, 0x49): 6 bits, 1 dB per step, 0x00 = -57 dB, 0x39 = 0 dB,
// 0x3F = +6 dB.
inline constexpr int kHpGainMinDb = -57;
inline constexpr int kHpGainMaxDb = 6;

constexpr std::optional<std::uint8_t> HpGainValue(int db) {
    if (db < kHpGainMinDb || db > kHpGainMaxDb) {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(db - kHpGainMinDb);
}

// --- PLL -----------------------------------------------------------------------

// PLL_INDIV (PLL_CTRL[3:2]): MCLK range and the input divider it selects (Table 35).
enum class PllInputDivider : std::uint8_t {
    Mclk2To10MHz = 0,   // divide by 2
    Mclk10To20MHz = 1,  // divide by 4
    Mclk20To40MHz = 2,  // divide by 8
    Mclk40To80MHz = 3,  // divide by 16
};

enum class PllMode : std::uint8_t {
    Bypass,              // system clock = MCLK (exactly 11.2896/12.288 MHz or multiples)
    Normal,              // PLL locked to MCLK; codec may be DAI master
    SampleRateMatching,  // SRM: PLL tracks WCLK from a DAI master, MCLK asynchronous
};

struct PllDivider {
    PllInputDivider inputDivider;
    std::uint8_t integer;  // PLL_INTEGER, 7 bits
    std::uint8_t fracTop;  // PLL_FRAC_TOP, 5 bits
    std::uint8_t fracBot;  // PLL_FRAC_BOT, 8 bits
};

inline constexpr std::uint32_t kMinMclkHz = 2'000'000;
inline constexpr std::uint32_t kMaxMclkHz = 50'000'000;

// Feedback divider for a system clock (12.288 or 11.2896 MHz) from an MCLK of
// 2 to 50 MHz. The VCO runs at 8 times the system clock; the divider has 7
// integer and 13 fractional bits and is truncated, which reproduces Table 36.
constexpr std::optional<PllDivider> ComputePll(std::uint32_t mclkHz, std::uint32_t sysClkHz) {
    constexpr std::uint32_t kVcoPerSysClk = 8;
    constexpr unsigned kFracBits = 13;
    constexpr unsigned kFracTopShift = 8;
    constexpr std::uint32_t kFracBotMask = 0xFF;
    constexpr std::uint32_t kFracMask = (1U << kFracBits) - 1U;
    constexpr std::uint32_t kMaxInteger = 0x7F;
    constexpr std::uint32_t kRange1Hz = 10'000'000;
    constexpr std::uint32_t kRange2Hz = 20'000'000;
    constexpr std::uint32_t kRange3Hz = 40'000'000;

    if (mclkHz < kMinMclkHz || mclkHz > kMaxMclkHz) {
        return std::nullopt;
    }

    PllInputDivider code = PllInputDivider::Mclk40To80MHz;
    if (mclkHz < kRange1Hz) {
        code = PllInputDivider::Mclk2To10MHz;
    } else if (mclkHz < kRange2Hz) {
        code = PllInputDivider::Mclk10To20MHz;
    } else if (mclkHz < kRange3Hz) {
        code = PllInputDivider::Mclk20To40MHz;
    }
    const std::uint64_t inputDivisor = 2ULL << static_cast<unsigned>(code);

    const std::uint64_t vcoHz = std::uint64_t{sysClkHz} * kVcoPerSysClk;
    const std::uint64_t divider = (vcoHz * inputDivisor << kFracBits) / mclkHz;
    const std::uint64_t integer = divider >> kFracBits;
    if (integer > kMaxInteger) {
        return std::nullopt;
    }
    const auto frac = static_cast<std::uint32_t>(divider & kFracMask);

    return PllDivider{
        .inputDivider = code,
        .integer = static_cast<std::uint8_t>(integer),
        .fracTop = static_cast<std::uint8_t>(frac >> kFracTopShift),
        .fracBot = static_cast<std::uint8_t>(frac & kFracBotMask),
    };
}

// Value of PLL_CTRL (0x27) for a mode and an input divider; squarer and
// 32 kHz mode stay off.
constexpr std::uint8_t PllCtrlValue(PllMode mode, PllInputDivider inputDivider) {
    constexpr std::uint8_t kPllEn = 0x80;
    constexpr std::uint8_t kPllSrmEn = 0x40;
    constexpr unsigned kIndivShift = 2;

    auto value = static_cast<std::uint8_t>(static_cast<unsigned>(inputDivider) << kIndivShift);
    if (mode == PllMode::Normal) {
        value |= kPllEn;
    } else if (mode == PllMode::SampleRateMatching) {
        value |= kPllEn | kPllSrmEn;
    }
    return value;
}

// --- Probe ---------------------------------------------------------------------

struct RegValue {
    Reg reg;
    std::uint8_t value;
};

// Documented reset values of read/write registers. After a soft reset a DA7212
// reads back exactly these; a WM8960 (also at 0x1A) cannot be read at all.
inline constexpr std::array<RegValue, 10> kResetSignature{{
    {.reg = Reg::DigRoutingDai, .value = 0x10},
    {.reg = Reg::Sr, .value = 0x0A},
    {.reg = Reg::References, .value = 0x80},
    {.reg = Reg::PllInteger, .value = 0x20},
    {.reg = Reg::PllCtrl, .value = 0x0C},
    {.reg = Reg::DaiClkMode, .value = 0x01},
    {.reg = Reg::DaiCtrl, .value = 0x08},
    {.reg = Reg::DigRoutingDac, .value = 0x32},
    {.reg = Reg::AuxLGain, .value = 0x35},
    {.reg = Reg::HpLGain, .value = 0x39},
}};

// --- Audio path ------------------------------------------------------------------
//
// The routing the Codec Zero spike writes (docs/dev/codec-zero.md, "Registers
// used"), with the DAC fed from the DAI. Provisional until the change
// `hardware-tests` confirms it on hardware.

inline constexpr std::uint8_t kCtrlAmpRamp = kCtrlAmpEnable | kCtrlRamp;
inline constexpr std::uint8_t kCtrlAmpMix = kCtrlAmpEnable | kCtrlMixEnable;

// DAI_CTRL: DAI on, DATOUT driven, 24-bit words, I2S format.
inline constexpr std::uint8_t kDaiCtrlI2s24 =
    kDaiCtrlEnable | kDaiCtrlOutputEnable | kDaiCtrlWordLength24 | kDaiCtrlFormatI2s;

// AUX in -> input mixer -> ADC; the DAC takes the DAI.
inline constexpr std::array<RegValue, 15> kInputPath{{
    {.reg = Reg::AuxLGain, .value = kAuxGain0dB},
    {.reg = Reg::AuxRGain, .value = kAuxGain0dB},
    {.reg = Reg::AuxLCtrl, .value = kCtrlAmpRamp},
    {.reg = Reg::AuxRCtrl, .value = kCtrlAmpRamp},
    {.reg = Reg::MixinLSelect, .value = kMixinSelectAux},
    {.reg = Reg::MixinRSelect, .value = kMixinSelectAux},
    {.reg = Reg::MixinLGain, .value = kMixinGain0dB},
    {.reg = Reg::MixinRGain, .value = kMixinGain0dB},
    {.reg = Reg::MixinLCtrl, .value = kCtrlAmpMix},
    {.reg = Reg::MixinRCtrl, .value = kCtrlAmpMix},
    {.reg = Reg::AdcLGain, .value = kAdcGain0dB},
    {.reg = Reg::AdcRGain, .value = kAdcGain0dB},
    {.reg = Reg::AdcLCtrl, .value = kCtrlAmpRamp},
    {.reg = Reg::AdcRCtrl, .value = kCtrlAmpRamp},
    {.reg = Reg::DigRoutingDac, .value = kDigRoutingDacFromDai},
}};

// DAC -> output mixer; the headphone amplifiers, which drive AUX OUT, get
// their gain here and are switched on separately (HpCtrlValue), after the
// charge pump that supplies them.
inline constexpr std::array<RegValue, 8> kOutputPath{{
    {.reg = Reg::DacLGain, .value = kDacGain0dB},
    {.reg = Reg::DacRGain, .value = kDacGain0dB},
    {.reg = Reg::DacLCtrl, .value = kCtrlAmpRamp},
    {.reg = Reg::DacRCtrl, .value = kCtrlAmpRamp},
    {.reg = Reg::MixoutLSelect, .value = kMixoutSelectDac},
    {.reg = Reg::MixoutRSelect, .value = kMixoutSelectDac},
    {.reg = Reg::MixoutLCtrl, .value = kCtrlAmpMix},
    {.reg = Reg::MixoutRCtrl, .value = kCtrlAmpMix},
}};

// HP_x_CTRL: amplifier on, output enabled, gain ramp on, so that mute and
// volume changes ramp instead of stepping (click suppression).
constexpr std::uint8_t HpCtrlValue(bool muted) {
    const auto value = static_cast<std::uint8_t>(kCtrlAmpRamp | kCtrlOutputEnable);
    return muted ? static_cast<std::uint8_t>(value | kCtrlMute) : value;
}

}  // namespace pedal::da7212
