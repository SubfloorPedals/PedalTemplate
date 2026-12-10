/*
 *  da7212_controller.cpp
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

#include "audio/da7212_controller.h"

#include <circle/logger.h>
#include <pedal/audio_config.h>

#include <array>

namespace da = pedal::da7212;

namespace {

constexpr const char* kFrom = "da7212";

constexpr unsigned kWakeDelayMs = 10;
constexpr unsigned kResetDelayMs = 10;
constexpr unsigned kVmidSettleMs = 40;  // REFERENCES: VMID ramp after BIAS_EN
constexpr unsigned kPllLockTimeoutMs = 100;
constexpr unsigned kSrmLockTimeoutMs = 1'000;
constexpr unsigned kTicksPerMs = CLOCKHZ / 1'000;

constexpr auto kRateCode = da::SampleRateCode(pedal::kSampleRateHz);
static_assert(kRateCode.has_value(), "the build-time sample rate must be a DA7212 rate");
constexpr auto kPll = da::ComputePll(da::kCodecZeroMclkHz, da::SystemClockHz(*kRateCode));
static_assert(kPll.has_value(), "the Codec Zero MCLK must reach the system clock of the rate");

constexpr unsigned RegNumber(da::Reg reg) {
    return static_cast<unsigned>(reg);
}

bool IsAuxOut(CSoundController::TJack jack) {
    return jack == CSoundController::JackDefaultOut || jack == CSoundController::JackHeadphone;
}

bool IsAuxIn(CSoundController::TJack jack) {
    return jack == CSoundController::JackDefaultIn || jack == CSoundController::JackLineIn;
}

}  // namespace

CDA7212SoundController::CDA7212SoundController(CI2CBus* pBus, CTimer* pTimer)
    : m_pBus(pBus), m_pTimer(pTimer) {}

boolean CDA7212SoundController::Probe() {
    if (!Wake()) {
        CLogger::Get()->Write(kFrom, LogError, "no device acknowledges at I2C 0x%02X",
                              da::kI2cAddress);
        return FALSE;
    }
    // The soft reset returns every register to its default, SYSTEM_ACTIVE
    // included; the reset write itself may not be acknowledged.
    static_cast<void>(Write(da::Reg::CifCtrl, da::kCifCtrlSoftReset));
    m_pTimer->MsDelay(kResetDelayMs);
    if (!Wake()) {
        return FALSE;
    }

    unsigned mismatches = 0;
    for (const auto& [reg, expected] : da::kResetSignature) {
        const std::optional<std::uint8_t> value = Read(reg);
        if (!value.has_value()) {
            return FALSE;
        }
        if (*value != expected) {
            ++mismatches;
            CLogger::Get()->Write(kFrom, LogError, "reset default 0x%02X: 0x%02X, expected 0x%02X",
                                  RegNumber(reg), *value, expected);
        }
    }
    if (mismatches != 0) {
        CLogger::Get()->Write(kFrom, LogError, "device at 0x%02X is not a DA7212", da::kI2cAddress);
        return FALSE;
    }
    const std::optional<std::uint8_t> status = Read(da::Reg::PllStatus);
    if (status.has_value() && (*status & da::kPllStatusMclkPresent) == 0) {
        CLogger::Get()->Write(kFrom, LogWarning, "PLL_STATUS 0x%02X: no MCLK reported", *status);
    }
    CLogger::Get()->Write(kFrom, LogNotice, "DA7212 identified");
    return TRUE;
}

bool CDA7212SoundController::Configure() {
    if (!WriteVerified(da::Reg::IoCtrl, da::kIoCtrl2V5To3V6) ||
        !Write(da::Reg::References, da::kReferencesReserved | da::kReferencesBiasEn)) {
        return false;
    }
    m_pTimer->MsDelay(kVmidSettleMs);
    if (!WriteVerified(da::Reg::Sr, static_cast<std::uint8_t>(*kRateCode)) ||
        !WriteVerified(da::Reg::DaiCtrl, da::kDaiCtrlI2s24) || !ConfigureClocks()) {
        return false;
    }
    // Output path muted until the audio loop runs. The headphone amplifiers
    // run from the charge pump, so it starts before them.
    const std::optional<std::uint8_t> gain = da::HpGainValue(m_VolumeDb);
    m_Muted = true;
    const bool ok = ApplySteps(da::kInputPath) && ApplySteps(da::kOutputPath) &&
                    Write(da::Reg::HpLGain, *gain) && Write(da::Reg::HpRGain, *gain) &&
                    Update(da::Reg::CpCtrl, da::kCpCtrlEnable) &&
                    Write(da::Reg::HpLCtrl, da::HpCtrlValue(true)) &&
                    Write(da::Reg::HpRCtrl, da::HpCtrlValue(true));
    if (ok) {
        CLogger::Get()->Write(
            kFrom, LogNotice, "configured: %u Hz, %s, output muted", pedal::kSampleRateHz,
            pedal::kCodecClockMode == pedal::CodecClockMode::CodecMaster ? "codec is clock master"
                                                                         : "Pi is clock master");
    }
    return ok;
}

bool CDA7212SoundController::ConfigureClocks() {
    if (!WriteVerified(da::Reg::PllFracTop, kPll->fracTop) ||
        !WriteVerified(da::Reg::PllFracBot, kPll->fracBot) ||
        !WriteVerified(da::Reg::PllInteger, kPll->integer)) {
        return false;
    }
    if constexpr (pedal::kCodecClockMode == pedal::CodecClockMode::PiMaster) {
        // Codec is clock slave; its PLL follows the Pi's clocks once they run
        // (StartSampleRateMatching).
        return WriteVerified(da::Reg::DaiClkMode, da::kDaiClkModeBclks64);
    }
    if (!Write(da::Reg::PllCtrl, da::PllCtrlValue(da::PllMode::Normal, kPll->inputDivider))) {
        return false;
    }
    if (!WaitForPll(da::kPllStatusLock, kPllLockTimeoutMs)) {
        CLogger::Get()->Write(kFrom, LogError, "PLL did not lock to MCLK");
        return false;
    }
    return WriteVerified(da::Reg::DaiClkMode, da::kDaiClkModeMaster | da::kDaiClkModeBclks64);
}

bool CDA7212SoundController::StartSampleRateMatching() {
    if (!Write(da::Reg::PllCtrl,
               da::PllCtrlValue(da::PllMode::SampleRateMatching, kPll->inputDivider))) {
        return false;
    }
    if (!WaitForPll(da::kPllStatusSrmLock, kSrmLockTimeoutMs)) {
        CLogger::Get()->Write(kFrom, LogError, "SRM did not lock to the Pi's word clock");
        return false;
    }
    return true;
}

bool CDA7212SoundController::SetMute(bool muted) {
    if (!Write(da::Reg::HpLCtrl, da::HpCtrlValue(muted)) ||
        !Write(da::Reg::HpRCtrl, da::HpCtrlValue(muted))) {
        return false;
    }
    m_Muted = muted;
    return true;
}

bool CDA7212SoundController::SetVolume(int db) {
    const std::optional<std::uint8_t> gain = da::HpGainValue(db);
    if (!gain.has_value() || !Write(da::Reg::HpLGain, *gain) || !Write(da::Reg::HpRGain, *gain)) {
        return false;
    }
    m_VolumeDb = db;
    return true;
}

boolean CDA7212SoundController::EnableJack(TJack jack) {
    // The route is fixed: AUX IN to AUX OUT.
    return IsAuxOut(jack) || IsAuxIn(jack) ? TRUE : FALSE;
}

const CSoundController::TControlInfo CDA7212SoundController::GetControlInfo(
    TControl control, TJack jack, TChannel channel) const {
    if (!IsAuxOut(jack) || channel != ChannelAll) {
        return {.Supported = FALSE, .RangeMin = 0, .RangeMax = 0};
    }
    switch (control) {
        case ControlMute:
            return {.Supported = TRUE, .RangeMin = 0, .RangeMax = 1};
        case ControlVolume:
            return {.Supported = TRUE, .RangeMin = da::kHpGainMinDb, .RangeMax = da::kHpGainMaxDb};
        case ControlALC:
        case ControlUnknown:
            break;
    }
    return {.Supported = FALSE, .RangeMin = 0, .RangeMax = 0};
}

boolean CDA7212SoundController::SetControl(TControl control, TJack jack, TChannel channel,
                                           int nValue) {
    if (!IsAuxOut(jack) || channel != ChannelAll) {
        return FALSE;
    }
    switch (control) {
        case ControlMute:
            return SetMute(nValue != 0) ? TRUE : FALSE;
        case ControlVolume:
            return SetVolume(nValue) ? TRUE : FALSE;
        case ControlALC:
        case ControlUnknown:
            break;
    }
    return FALSE;
}

bool CDA7212SoundController::Wake() {
    // The first access after power-up or reset can be NACKed while the chip
    // leaves standby, so the wake-up write is tried twice.
    if (!Write(da::Reg::SystemActive, da::kSystemActive)) {
        m_pTimer->MsDelay(kWakeDelayMs);
        if (!Write(da::Reg::SystemActive, da::kSystemActive)) {
            return false;
        }
    }
    m_pTimer->MsDelay(kWakeDelayMs);
    return true;
}

bool CDA7212SoundController::Write(da::Reg reg, std::uint8_t value) {
    const std::array<std::uint8_t, 2> frame{static_cast<std::uint8_t>(reg), value};
    int result = 0;
    {
        const CI2CBus::CGuard guard(*m_pBus);
        result = m_pBus->Master()->Write(da::kI2cAddress, frame.data(), frame.size());
    }
    if (result != static_cast<int>(frame.size())) {
        CLogger::Get()->Write(kFrom, LogError, "write 0x%02X = 0x%02X failed (%d)", RegNumber(reg),
                              value, result);
        return false;
    }
    return true;
}

std::optional<std::uint8_t> CDA7212SoundController::Read(da::Reg reg) {
    // Datasheet figure 23, second form: address write, STOP, then a read.
    const auto address = static_cast<std::uint8_t>(reg);
    std::uint8_t value = 0;
    bool transferred = false;
    {
        const CI2CBus::CGuard guard(*m_pBus);
        CI2CMaster* master = m_pBus->Master();
        transferred = master->Write(da::kI2cAddress, &address, 1) == 1 &&
                      master->Read(da::kI2cAddress, &value, 1) == 1;
    }
    if (!transferred) {
        CLogger::Get()->Write(kFrom, LogError, "read 0x%02X failed", RegNumber(reg));
        return std::nullopt;
    }
    return value;
}

bool CDA7212SoundController::WriteVerified(da::Reg reg, std::uint8_t value) {
    if (!Write(reg, value)) {
        return false;
    }
    const std::optional<std::uint8_t> readBack = Read(reg);
    if (!readBack.has_value() || *readBack != value) {
        CLogger::Get()->Write(kFrom, LogError, "0x%02X: wrote 0x%02X, read back 0x%02X",
                              RegNumber(reg), value, readBack.value_or(0));
        return false;
    }
    return true;
}

bool CDA7212SoundController::Update(da::Reg reg, std::uint8_t set) {
    const std::optional<std::uint8_t> current = Read(reg);
    return current.has_value() && Write(reg, static_cast<std::uint8_t>(*current | set));
}

bool CDA7212SoundController::ApplySteps(std::span<const da::RegValue> steps) {
    for (const auto& [reg, value] : steps) {
        if (!Write(reg, value)) {
            return false;
        }
        // A differing read-back is a finding for docs/dev/codec-zero.md,
        // not a failure: some control registers report status bits.
        const std::optional<std::uint8_t> readBack = Read(reg);
        if (!readBack.has_value()) {
            return false;
        }
        if (*readBack != value) {
            CLogger::Get()->Write(kFrom, LogWarning, "0x%02X: wrote 0x%02X, reads 0x%02X",
                                  RegNumber(reg), value, *readBack);
        }
    }
    return true;
}

bool CDA7212SoundController::WaitForPll(std::uint8_t lockMask, unsigned timeoutMs) {
    const unsigned start = CTimer::GetClockTicks();
    while (CTimer::GetClockTicks() - start < timeoutMs * kTicksPerMs) {
        const std::optional<std::uint8_t> status = Read(da::Reg::PllStatus);
        if (status.has_value() && (*status & lockMask) == lockMask) {
            CLogger::Get()->Write(kFrom, LogNotice, "PLL_STATUS 0x%02X after %u ms", *status,
                                  (CTimer::GetClockTicks() - start) / kTicksPerMs);
            return true;
        }
        m_pTimer->MsDelay(1);
    }
    return false;
}
