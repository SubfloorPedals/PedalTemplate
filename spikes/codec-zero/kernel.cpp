/*
 *  kernel.cpp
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

#include "kernel.h"

#include <circle/sysconfig.h>

#include <cmath>
#include <numbers>
#include <string_view>

namespace da = pedal::da7212;

namespace {

constexpr const char* kFromKernel = "spike";

// Codec Zero board wiring (Raspberry Pi Codec Zero product brief).
constexpr unsigned kGreenLedPin = 23;
constexpr unsigned kRedLedPin = 24;

constexpr unsigned kI2cBus = 1;  // GPIO 2/3
constexpr unsigned kSampleRateHz = 48'000;
constexpr std::uint32_t kSysClk48k = 256 * kSampleRateHz;  // DA7212 system clock for 48 kHz
constexpr unsigned kChunkSize = 2 * 384;                   // words per DMA chunk (8 ms)
constexpr unsigned kQueueMs = 100;
constexpr unsigned kChannels = 2;

constexpr unsigned kWakeDelayMs = 10;
constexpr unsigned kResetDelayMs = 10;
constexpr unsigned kVmidSettleMs = 40;  // REFERENCES: VMID ramp after BIAS_EN
constexpr unsigned kPllLockTimeoutMs = 100;
constexpr unsigned kSrmLockTimeoutMs = 1'000;
constexpr unsigned kTicksPerMs = CLOCKHZ / 1'000;
constexpr unsigned kStatusIntervalTicks = CLOCKHZ;  // once per second

constexpr double kToneHz = 1'000.0;
constexpr double kToneLevel = 0.25;  // -12 dBFS
constexpr double kFullScale24 = 8'388'607.0;

constexpr auto kPll = da::ComputePll(da::kCodecZeroMclkHz, kSysClk48k);
static_assert(kPll.has_value(), "Codec Zero MCLK must be usable for 48 kHz");
static_assert(kSampleRateHz / static_cast<unsigned>(kToneHz) == 48,
              "the tone block relies on whole periods");

constexpr unsigned RegNumber(da::Reg reg) {
    return static_cast<unsigned>(reg);
}

constexpr std::array kDumpRegisters{
    da::Reg::PllStatus,    da::Reg::CifCtrl,       da::Reg::DigRoutingDai, da::Reg::Sr,
    da::Reg::References,   da::Reg::PllFracTop,    da::Reg::PllFracBot,    da::Reg::PllInteger,
    da::Reg::PllCtrl,      da::Reg::DaiClkMode,    da::Reg::DaiCtrl,       da::Reg::DigRoutingDac,
    da::Reg::AuxLGain,     da::Reg::AuxRGain,      da::Reg::MixinLSelect,  da::Reg::MixinRSelect,
    da::Reg::MixinLGain,   da::Reg::MixinRGain,    da::Reg::AdcLGain,      da::Reg::AdcRGain,
    da::Reg::AdcFilters1,  da::Reg::DacFilters5,   da::Reg::DacFilters1,   da::Reg::DacLGain,
    da::Reg::DacRGain,     da::Reg::CpCtrl,        da::Reg::HpLGain,       da::Reg::HpRGain,
    da::Reg::LineGain,     da::Reg::MixoutLSelect, da::Reg::MixoutRSelect, da::Reg::AuxLCtrl,
    da::Reg::AuxRCtrl,     da::Reg::MixinLCtrl,    da::Reg::MixinRCtrl,    da::Reg::AdcLCtrl,
    da::Reg::AdcRCtrl,     da::Reg::DacLCtrl,      da::Reg::DacRCtrl,      da::Reg::HpLCtrl,
    da::Reg::HpRCtrl,      da::Reg::LineCtrl,      da::Reg::MixoutLCtrl,   da::Reg::MixoutRCtrl,
    da::Reg::LdoCtrl,      da::Reg::IoCtrl,        da::Reg::GainRampCtrl,  da::Reg::SystemStatus,
    da::Reg::SystemActive,
};

ClockMode ParseClockMode(std::string_view value) {
    return value == "pi-master" ? ClockMode::PiMaster : ClockMode::CodecMaster;
}

SpikeTest ParseTest(std::string_view value) {
    if (value == "probe") {
        return SpikeTest::Probe;
    }
    if (value == "codec-loopback") {
        return SpikeTest::CodecLoopback;
    }
    if (value == "pi-loopback") {
        return SpikeTest::PiLoopback;
    }
    return SpikeTest::Tone;
}

const char* Name(ClockMode mode) {
    return mode == ClockMode::PiMaster ? "pi-master" : "codec-master";
}

const char* Name(SpikeTest test) {
    switch (test) {
        case SpikeTest::Probe:
            return "probe";
        case SpikeTest::CodecLoopback:
            return "codec-loopback";
        case SpikeTest::PiLoopback:
            return "pi-loopback";
        case SpikeTest::Tone:
            break;
    }
    return "tone";
}

}  // namespace

CKernel::CKernel()
    : m_Screen(m_Options.GetWidth(), m_Options.GetHeight()),
      m_Timer(&m_Interrupt),
      m_Logger(m_Options.GetLogLevel(), &m_Timer),
      m_I2CMaster(kI2cBus, FALSE),
      m_Codec(m_I2CMaster, m_Logger),
      m_GreenLed(kGreenLedPin, GPIOModeOutput),
      m_RedLed(kRedLedPin, GPIOModeOutput) {
    m_ActLED.Blink(5);  // alive
}

bool CKernel::Initialize() {
    bool ok = m_Screen.Initialize() && m_Serial.Initialize(115'200);
    if (ok) {
        CDevice* target = m_DeviceNameService.GetDevice(m_Options.GetLogDevice(), FALSE);
        ok = m_Logger.Initialize(target != nullptr ? target : &m_Screen);
    }
    ok = ok && m_Interrupt.Initialize() && m_Timer.Initialize() && m_I2CMaster.Initialize();
    if (!ok) {
        return false;
    }

    m_ClockMode = ParseClockMode(m_Options.GetAppOptionString("clock", "codec-master"));
    m_Test = ParseTest(m_Options.GetAppOptionString("test", "tone"));

    for (unsigned frame = 0; frame < kToneBlockFrames; ++frame) {
        const double phase = 2.0 * std::numbers::pi * kToneHz * frame / kSampleRateHz;
        const auto sample = static_cast<std::int32_t>(kToneLevel * kFullScale24 * std::sin(phase));
        m_ToneBlock[kChannels * frame] = sample;
        m_ToneBlock[(kChannels * frame) + 1] = sample;
    }
    return true;
}

TShutdownMode CKernel::Run() {
    m_Logger.Write(kFromKernel, LogNotice, "Codec Zero spike: clock=%s test=%s", Name(m_ClockMode),
                   Name(m_Test));

    bool ok = Probe();
    if (ok && m_Test != SpikeTest::Probe) {
        ok = PowerUp() && ConfigureClocks() && ConfigureRouting() && StartI2s();
        if (ok && m_ClockMode == ClockMode::PiMaster) {
            ok = StartSampleRateMatching();
        }
    }
    DumpRegisters();
    SignalResult(ok);
    m_Logger.Write(kFromKernel, ok ? LogNotice : LogError, "setup %s",
                   ok ? "complete" : "FAILED, see messages above");

    // Keep running so the log stays readable and the audio keeps flowing.
    unsigned lastStatus = CTimer::GetClockTicks();
    for (;;) {
        if (ok && m_Test == SpikeTest::Tone) {
            FillToneQueue();
        } else if (ok && m_Test == SpikeTest::PiLoopback) {
            CopyInputToOutput();
        }
        if (CTimer::GetClockTicks() - lastStatus >= kStatusIntervalTicks) {
            lastStatus += kStatusIntervalTicks;
            LogPllStatus();
        }
    }
}

bool CKernel::Probe() {
    // The first access after power-up can be NACKed while the chip leaves
    // standby, so the wake-up write is tried twice.
    if (!m_Codec.Write(da::Reg::SystemActive, da::kSystemActive)) {
        m_Timer.MsDelay(kWakeDelayMs);
        if (!m_Codec.Write(da::Reg::SystemActive, da::kSystemActive)) {
            m_Logger.Write(kFromKernel, LogError, "no device acknowledges at I2C 0x%02X",
                           da::kI2cAddress);
            return false;
        }
    }
    m_Timer.MsDelay(kWakeDelayMs);

    // Soft reset returns every register to its default, SYSTEM_ACTIVE
    // included. The reset write itself may not be acknowledged.
    static_cast<void>(m_Codec.Write(da::Reg::CifCtrl, da::kCifCtrlSoftReset));
    m_Timer.MsDelay(kResetDelayMs);
    if (!m_Codec.Write(da::Reg::SystemActive, da::kSystemActive)) {
        return false;
    }
    m_Timer.MsDelay(kWakeDelayMs);

    // The DA7212 has no chip ID register: compare reset defaults instead.
    unsigned mismatches = 0;
    for (const auto& [reg, expected] : da::kResetSignature) {
        const auto value = m_Codec.Read(reg);
        if (!value) {
            return false;
        }
        if (*value != expected) {
            ++mismatches;
            m_Logger.Write(kFromKernel, LogWarning, "reset default 0x%02X: 0x%02X, expected 0x%02X",
                           RegNumber(reg), *value, expected);
        }
    }
    m_Logger.Write(kFromKernel, mismatches == 0 ? LogNotice : LogWarning,
                   "reset signature: %u of %u registers match%s",
                   static_cast<unsigned>(da::kResetSignature.size()) - mismatches,
                   static_cast<unsigned>(da::kResetSignature.size()),
                   mismatches == 0 ? ", DA7212 identified" : "");
    LogPllStatus();
    return true;  // mismatches are findings, not a reason to stop the spike
}

bool CKernel::PowerUp() {
    const bool ok =
        m_Codec.WriteVerified(da::Reg::IoCtrl, da::kIoCtrl2V5To3V6) &&
        m_Codec.Write(da::Reg::References, da::kReferencesReserved | da::kReferencesBiasEn);
    if (!ok) {
        return false;
    }
    m_Timer.MsDelay(kVmidSettleMs);
    return m_Codec.WriteVerified(da::Reg::Sr, static_cast<std::uint8_t>(da::SampleRate::Hz48000)) &&
           m_Codec.WriteVerified(da::Reg::DaiCtrl, da::kDaiCtrlEnable | da::kDaiCtrlOutputEnable |
                                                       da::kDaiCtrlWordLength24 |
                                                       da::kDaiCtrlFormatI2s);
}

bool CKernel::ConfigureClocks() {
    m_Logger.Write(kFromKernel, LogNotice,
                   "PLL for MCLK %u Hz -> %u Hz: INTEGER 0x%02X FRAC 0x%02X%02X",
                   da::kCodecZeroMclkHz, kSysClk48k, kPll->integer, kPll->fracTop, kPll->fracBot);
    const bool ok = m_Codec.WriteVerified(da::Reg::PllFracTop, kPll->fracTop) &&
                    m_Codec.WriteVerified(da::Reg::PllFracBot, kPll->fracBot) &&
                    m_Codec.WriteVerified(da::Reg::PllInteger, kPll->integer);
    if (!ok) {
        return false;
    }

    if (m_ClockMode == ClockMode::PiMaster) {
        // Codec is clock slave; the PLL waits for the Pi's BCLK/LRCLK.
        return m_Codec.WriteVerified(da::Reg::DaiClkMode, da::kDaiClkModeBclks64);
    }

    if (!m_Codec.Write(da::Reg::PllCtrl,
                       da::PllCtrlValue(da::PllMode::Normal, kPll->inputDivider))) {
        return false;
    }
    if (!WaitForPll(da::kPllStatusLock, kPllLockTimeoutMs)) {
        m_Logger.Write(kFromKernel, LogWarning, "PLL did not report lock, continuing");
    }
    return m_Codec.WriteVerified(da::Reg::DaiClkMode,
                                 da::kDaiClkModeMaster | da::kDaiClkModeBclks64);
}

bool CKernel::StartSampleRateMatching() {
    if (!m_Codec.Write(da::Reg::PllCtrl,
                       da::PllCtrlValue(da::PllMode::SampleRateMatching, kPll->inputDivider))) {
        return false;
    }
    if (!WaitForPll(da::kPllStatusSrmLock, kSrmLockTimeoutMs)) {
        m_Logger.Write(kFromKernel, LogWarning, "SRM did not lock to the Pi's LRCLK");
        return false;
    }
    return true;
}

bool CKernel::WaitForPll(std::uint8_t lockMask, unsigned timeoutMs) {
    const unsigned start = CTimer::GetClockTicks();
    while (CTimer::GetClockTicks() - start < timeoutMs * kTicksPerMs) {
        const auto status = m_Codec.Read(da::Reg::PllStatus);
        if (status && (*status & lockMask) == lockMask) {
            m_Logger.Write(kFromKernel, LogNotice, "PLL_STATUS 0x%02X after %u ms", *status,
                           (CTimer::GetClockTicks() - start) / kTicksPerMs);
            return true;
        }
        m_Timer.MsDelay(1);
    }
    LogPllStatus();
    return false;
}

bool CKernel::ConfigureRouting() {
    constexpr std::uint8_t kAmpRamp = da::kCtrlAmpEnable | da::kCtrlRamp;
    constexpr std::uint8_t kAmpMix = da::kCtrlAmpEnable | da::kCtrlMixEnable;
    const std::uint8_t dacSource =
        m_Test == SpikeTest::CodecLoopback ? da::kDigRoutingDacFromAdc : da::kDigRoutingDacFromDai;

    // AUX in -> input mixer -> ADC, and the DAC source.
    const std::array<da::RegValue, 15> inputPath{{
        {.reg = da::Reg::AuxLGain, .value = da::kAuxGain0dB},
        {.reg = da::Reg::AuxRGain, .value = da::kAuxGain0dB},
        {.reg = da::Reg::AuxLCtrl, .value = kAmpRamp},
        {.reg = da::Reg::AuxRCtrl, .value = kAmpRamp},
        {.reg = da::Reg::MixinLSelect, .value = da::kMixinSelectAux},
        {.reg = da::Reg::MixinRSelect, .value = da::kMixinSelectAux},
        {.reg = da::Reg::MixinLGain, .value = da::kMixinGain0dB},
        {.reg = da::Reg::MixinRGain, .value = da::kMixinGain0dB},
        {.reg = da::Reg::MixinLCtrl, .value = kAmpMix},
        {.reg = da::Reg::MixinRCtrl, .value = kAmpMix},
        {.reg = da::Reg::AdcLGain, .value = da::kAdcGain0dB},
        {.reg = da::Reg::AdcRGain, .value = da::kAdcGain0dB},
        {.reg = da::Reg::AdcLCtrl, .value = kAmpRamp},
        {.reg = da::Reg::AdcRCtrl, .value = kAmpRamp},
        {.reg = da::Reg::DigRoutingDac, .value = dacSource},
    }};

    // DAC -> output mixer -> headphone amplifiers, which drive AUX OUT.
    const std::array<da::RegValue, 10> outputPath{{
        {.reg = da::Reg::DacLGain, .value = da::kDacGain0dB},
        {.reg = da::Reg::DacRGain, .value = da::kDacGain0dB},
        {.reg = da::Reg::DacLCtrl, .value = kAmpRamp},
        {.reg = da::Reg::DacRCtrl, .value = kAmpRamp},
        {.reg = da::Reg::MixoutLSelect, .value = da::kMixoutSelectDac},
        {.reg = da::Reg::MixoutRSelect, .value = da::kMixoutSelectDac},
        {.reg = da::Reg::MixoutLCtrl, .value = kAmpMix},
        {.reg = da::Reg::MixoutRCtrl, .value = kAmpMix},
        {.reg = da::Reg::HpLGain, .value = da::kHpGain0dB},
        {.reg = da::Reg::HpRGain, .value = da::kHpGain0dB},
    }};

    const std::array<da::RegValue, 2> headphoneEnable{{
        {.reg = da::Reg::HpLCtrl, .value = kAmpRamp | da::kCtrlOutputEnable},
        {.reg = da::Reg::HpRCtrl, .value = kAmpRamp | da::kCtrlOutputEnable},
    }};

    // The headphone amplifiers run from the charge pump, so it starts first.
    return ApplySteps(inputPath) && ApplySteps(outputPath) &&
           m_Codec.Update(da::Reg::CpCtrl, da::kCpCtrlEnable, 0) && ApplySteps(headphoneEnable);
}

bool CKernel::ApplySteps(std::span<const da::RegValue> steps) {
    for (const auto& [reg, value] : steps) {
        if (!m_Codec.Write(reg, value)) {
            return false;
        }
        const auto readBack = m_Codec.Read(reg);
        if (!readBack) {
            return false;
        }
        if (*readBack != value) {
            m_Logger.Write(kFromKernel, LogWarning, "0x%02X: wrote 0x%02X, reads 0x%02X",
                           RegNumber(reg), value, *readBack);
        }
    }
    return true;
}

bool CKernel::StartI2s() {
    // In codec-master mode the Pi's PCM block is the clock slave.
    const bool piIsSlave = m_ClockMode == ClockMode::CodecMaster;
    const auto mode = m_Test == SpikeTest::PiLoopback ? CI2SSoundBaseDevice::DeviceModeTXRX
                                                      : CI2SSoundBaseDevice::DeviceModeTXOnly;

    // No I2C master: Circle must not probe for a controller. Its probe would
    // try the WM8960, which shares address 0x1A with the DA7212.
    m_Sound = std::make_unique<CI2SSoundBaseDevice>(&m_Interrupt, kSampleRateHz, kChunkSize,
                                                    piIsSlave, nullptr, 0, mode);

    if (!m_Sound->AllocateQueue(kQueueMs)) {
        m_Logger.Write(kFromKernel, LogError, "cannot allocate the output queue");
        return false;
    }
    m_Sound->SetWriteFormat(SoundFormatSigned24_32, kChannels);
    if (mode == CI2SSoundBaseDevice::DeviceModeTXRX) {
        if (!m_Sound->AllocateReadQueue(kQueueMs)) {
            m_Logger.Write(kFromKernel, LogError, "cannot allocate the input queue");
            return false;
        }
        m_Sound->SetReadFormat(SoundFormatSigned24_32, kChannels);
    }
    if (!m_Sound->Start()) {
        m_Logger.Write(kFromKernel, LogError, "cannot start the I2S device");
        return false;
    }
    m_Logger.Write(kFromKernel, LogNotice, "I2S running, Pi is clock %s",
                   piIsSlave ? "slave" : "master");
    return true;
}

void CKernel::FillToneQueue() {
    while (m_Sound->GetQueueSizeFrames() - m_Sound->GetQueueFramesAvail() >= kToneBlockFrames) {
        constexpr int kBlockBytes = sizeof(std::int32_t) * 2 * kToneBlockFrames;
        if (m_Sound->Write(m_ToneBlock.data(), kBlockBytes) != kBlockBytes) {
            ++m_DroppedWrites;
            return;
        }
    }
}

void CKernel::CopyInputToOutput() {
    std::array<std::int32_t, 2 * 256> buffer{};
    const int bytes = m_Sound->Read(buffer.data(), sizeof(buffer));
    if (bytes > 0 && m_Sound->Write(buffer.data(), static_cast<size_t>(bytes)) != bytes) {
        ++m_DroppedWrites;
    }
}

void CKernel::LogPllStatus() {
    const auto status = m_Codec.Read(da::Reg::PllStatus);
    if (!status) {
        return;
    }
    m_Logger.Write(kFromKernel, LogNotice,
                   "PLL_STATUS 0x%02X: mclk=%u lock=%u srm_lock=%u bypass=%u dropped=%u", *status,
                   (*status & da::kPllStatusMclkPresent) != 0 ? 1U : 0U,
                   (*status & da::kPllStatusLock) != 0 ? 1U : 0U,
                   (*status & da::kPllStatusSrmLock) != 0 ? 1U : 0U,
                   (*status & da::kPllStatusBypassActive) != 0 ? 1U : 0U, m_DroppedWrites);
}

void CKernel::DumpRegisters() {
    m_Logger.Write(kFromKernel, LogNotice, "register dump:");
    for (const da::Reg reg : kDumpRegisters) {
        const auto value = m_Codec.Read(reg);
        if (value) {
            m_Logger.Write(kFromKernel, LogNotice, "  0x%02X = 0x%02X", RegNumber(reg), *value);
        }
    }
}

void CKernel::SignalResult(bool ok) {
    m_GreenLed.Write(ok ? HIGH : LOW);
    m_RedLed.Write(ok ? LOW : HIGH);
}
