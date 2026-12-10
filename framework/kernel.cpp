/*
 *  kernel.cpp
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

#include "kernel.h"

#include <circle/memory.h>
#include <circle/synchronize.h>
#include <pedal/bypass.h>
#include <pedal/control_settings.h>
#include <pedal/device_id.h>
#include <pedal/display_status.h>
#include <pedal/effect_registration.h>
#include <pedal/effect_settings.h>
#include <pedal/firmware_version.h>
#include <pedal/log_file.h>
#include <pedal/presets.h>
#include <pedal/status_indication.h>

#include <chrono>
#include <string>
#include <utility>

using pedal::Capabilities;
using pedal::Capability;
using pedal::StartupStep;
using pedal::StepOutcome;
using pedal::StepResult;

namespace {

constexpr const char* kFrom = "pedal";
constexpr unsigned kBaudRate = 115200;
constexpr unsigned kCodecI2cBus = 1;  // GPIO 2/3 on the Codec Zero
constexpr std::chrono::milliseconds kDropoutReportInterval{1000};
// Upper bound for the fade to bypass before a reboot (about 14 ms).
constexpr std::chrono::milliseconds kBypassBeforeRebootTimeout{100};
// A reboot the host requested waits for its reply: once the transmit queue
// is empty, this long for the last USB transfer; at most the timeout when no
// host reads.
constexpr std::chrono::milliseconds kRebootReplyGrace{50};
constexpr std::chrono::milliseconds kRebootReplyTimeout{500};

std::unexpected<pedal::LinkError> LinkFailure(std::string message) {
    return std::unexpected(pedal::LinkError{
        .code = pedal::LinkErrorCode::Failed, .message = std::move(message), .location = {}});
}

const char* PowerOnModeName(pedal::BypassPowerOn mode) {
    switch (mode) {
        case pedal::BypassPowerOn::Last:
            return "last state";
        case pedal::BypassPowerOn::Bypassed:
            return "bypassed";
        case pedal::BypassPowerOn::Engaged:
            return "engaged";
    }
    return "?";
}

// The update session holds a 4 KiB read-back buffer: static storage, since
// CKernel lives on the stack. Constructed by CKernel's constructor.
std::optional<pedal::UpdateSession> s_UpdateSession;

pedal::UpdateSession& Session() {
    return *s_UpdateSession;
}

char SlotLetter(pedal::Slot slot) {
    return slot == pedal::Slot::A ? 'A' : 'B';
}

const char* UpdateOutcomeText(pedal::UpdateOutcome outcome) {
    switch (outcome) {
        case pedal::UpdateOutcome::None:
            return "none";
        case pedal::UpdateOutcome::Switched:
            return "switched";
        case pedal::UpdateOutcome::AbortedByHost:
            return "aborted by the host";
        case pedal::UpdateOutcome::LinkLost:
            return "USB link lost";
        case pedal::UpdateOutcome::TimedOut:
            return "no data for 30 s";
        case pedal::UpdateOutcome::VerifyFailed:
            return "read-back SHA-256 mismatch";
        case pedal::UpdateOutcome::StorageFailed:
            return "SD card error";
    }
    return "?";
}

std::chrono::milliseconds Now() {
    // CTimer's clock runs at 1 MHz.
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::microseconds{CTimer::GetClockTicks64()});
}

}  // namespace

CKernel::CKernel()
    : m_Serial(&m_Interrupt),
      m_Timer(&m_Interrupt),
      m_RamLog(&m_Serial),
      m_Logger(m_Options.GetLogLevel(), &m_Timer),
      m_Cores(CMemorySystem::Get()),
      m_EMMC(&m_Interrupt, &m_Timer),
      m_Settings(m_SettingsVolume),
      m_LogWriter(m_RamLog),
      m_BootState(m_SdCard),
      m_I2CBus(kCodecI2cBus, pedal::UsesI2cDisplay(*pedal::kRegisteredEffect.hardware)),
      m_Codec(&m_I2CBus, &m_Timer),
      m_Controls(&m_Interrupt, *pedal::kRegisteredEffect.hardware, m_ControlValues),
      m_UsbLink(&m_Interrupt, pedal::kRegisteredEffect.name) {
    s_UpdateSession.emplace(m_SlotWriter, m_BootState, m_SdCard.Policy());
}

bool CKernel::Initialize() {
    if (!InitializeCircle()) {
        return false;
    }
    m_Startup = pedal::RunStartup(*this);
    LogSummary();
    m_AudioRunning = m_Startup.Outcome(StartupStep::AudioStart) == StepOutcome::Done;
    // Also in the degraded path: the LED shows the fault.
    if (!m_Startup.halted) {
        m_StatusLed.Configure(pedal::kRegisteredEffect.hardware->statusLed);
    }
    return !m_Startup.halted;
}

bool CKernel::InitializeCircle() {
    // The interrupt system first: the UART and the timer attach to it. The
    // log always goes to the RAM log and the UART, whatever cmdline.txt says.
    if (!m_Interrupt.Initialize() || !m_Serial.Initialize(kBaudRate) ||
        !m_Logger.Initialize(&m_RamLog) || !m_Timer.Initialize()) {
        return false;
    }
    m_Logger.Write(kFrom, LogNotice, "PedalTemplate app starting");
    // Cores 1 to 3 start now; core 1 waits for the audio start.
    if (!m_Cores.Initialize()) {
        m_Logger.Write(kFrom, LogError, "secondary cores did not start");
        return false;
    }
    return true;
}

TShutdownMode CKernel::Run() {
    const bool storage = m_Startup.capabilities.Has(Capability::Storage);
    const bool usb = m_Startup.capabilities.Has(Capability::UsbLink);
    if (m_OnTrial) {
        m_Trial.Start(Now());
    }
    for (;;) {
        const std::chrono::milliseconds now = Now();
        // A failed trial stops re-arming: the watchdog resets the pedal and
        // the bootloader counts the attempt (design D5).
        if (m_Trial.MayFeedWatchdog()) {
            m_Watchdog.Service(now, m_Cores.AudioBlocks(), m_AudioRunning);
        }
        if (m_AudioRunning) {
            ReportDropouts(now);
        }
        PollControls(now);
        PollBypass(now);
        if (storage) {
            m_Settings.Poll(now);
            m_LogWriter.Poll(now);
        }
        if (usb) {
            m_UsbLink.Poll(*this, pedal::kRegisteredEffect.deviceId);
        }
        PollUpdate();
        PollTrial(now);
        if (RebootDue(now)) {
            break;
        }
        // USB interrupts wake the loop early; the 100 Hz timer tick at the latest.
        WaitForInterrupt();
    }
    // The reset would drop the relay without the fade.
    BypassForReboot();
    // Pending settings and log text reach the card before the reset.
    if (storage) {
        if (!m_Settings.Flush(Now())) {
            m_Logger.Write(kFrom, LogError, "rebooting with unsaved settings");
        }
        m_Logger.Write(kFrom, LogNotice, "rebooting");
        m_LogWriter.Flush();
    }
    return ShutdownReboot;
}

void CKernel::RequestReboot() {
    if (!m_RebootRequestedAt.has_value()) {
        m_RebootRequestedAt = Now();
        m_Logger.Write(kFrom, LogNotice, "reboot requested");
    }
}

bool CKernel::RebootDue(std::chrono::milliseconds now) const {
    if (!m_RebootRequestedAt.has_value()) {
        return false;
    }
    if (!m_Startup.capabilities.Has(Capability::UsbLink)) {
        return true;
    }
    const std::chrono::milliseconds waited = now - *m_RebootRequestedAt;
    return (m_UsbLink.TxDrained() && waited >= kRebootReplyGrace) || waited >= kRebootReplyTimeout;
}

bool CKernel::StartStorage() {
    if (!m_EMMC.Initialize()) {
        m_Logger.Write(kFrom, LogError, "SD card not found");
        return false;
    }
    // Checks the card layout; without a match nothing is ever written.
    const bool settingsUsable = m_SdCard.Initialize();
    // Also when partition 4 failed: the trial and updates need only partition 1.
    ReadBootState();
    if (!settingsUsable) {
        return false;
    }
    const FRESULT mounted = m_SettingsVolume.Mount();
    if (mounted != FR_OK) {
        m_Logger.Write(kFrom, LogError, "partition 4: mount failed (FatFs error %u)",
                       static_cast<unsigned>(mounted));
        return false;
    }
    // A log file that cannot be opened costs the log on the card, not the settings.
    static_cast<void>(m_LogWriter.Start());
    return true;
}

void CKernel::SetUpEffect() {
    const pedal::EffectRegistration& registration = pedal::kRegisteredEffect;
    m_pEffect = &registration.create();
    m_Logger.Write(kFrom, LogNotice, "effect: device ID %s, settings schema %u",
                   pedal::FormatDeviceId(registration.deviceId).CStr(),
                   m_pEffect->SettingsSchema());
    // Until the controls run (task group 16), every control at its default.
    m_ControlValues.Reset(registration.hardware->controls);

    // The stored settings, migrated where older, before Init (design D8).
    pedal::SettingsPayload payload = m_Settings.Payload();
    const pedal::EffectSettingsReport report = pedal::HandOverEffectSettings(*m_pEffect, payload);
    for (const pedal::MigrationOutcome& outcome : report.migrations) {
        const char* section = outcome.presetId ? "preset" : "live";
        const unsigned id = outcome.presetId.value_or(0);
        if (outcome.migrated) {
            m_Logger.Write(kFrom, LogNotice, "effect settings (%s %u): migrated from schema %u",
                           section, id, outcome.fromSchema);
        } else {
            m_Logger.Write(kFrom, LogWarning,
                           "effect settings (%s %u): schema %u not migrated, loading what fits",
                           section, id, outcome.fromSchema);
        }
    }
    if (report.NewerSchema(m_pEffect->SettingsSchema())) {
        m_Logger.Write(kFrom, LogWarning,
                       "effect settings: written with the newer schema %u, loading what fits",
                       *report.storedSchema);
    }
    if (report.liveError) {
        m_Logger.Write(kFrom, LogError, "effect settings: %s, using the defaults",
                       pedal::SettingsCodecErrorName(*report.liveError));
    }
    // Migrated sections are saved by the settings writer.
    if (report.PayloadChanged()) {
        m_Settings.Change() = std::move(payload);
    }
    // On trial, a newer schema must not reach the card before the firmware
    // confirmed itself: a rollback would find settings it cannot read.
    if (m_OnTrial && report.OlderSchemaLoaded()) {
        m_Settings.HoldSaves(true);
    }
}

bool CKernel::InitEffect() {
    if (m_pEffect == nullptr) {
        return false;
    }
    const pedal::EffectContext context{.sampleRateHz = pedal::kSampleRateHz,
                                       .blockFrames = pedal::kBlockFrames,
                                       .controls = &m_ControlValues};
    if (!m_pEffect->Start(context)) {
        m_Logger.Write(kFrom, LogError, "effect: Init failed");
        return false;
    }
    if (m_pDisplay != nullptr) {
        m_pDisplay->ShowEffect(*m_pEffect);
    }
    return true;
}

StepResult CKernel::StartDisplay() {
    // Set only when the effect declares a display (task 21.7).
    const pedal::EffectRegistration& registration = pedal::kRegisteredEffect;
    if (registration.createDisplay == nullptr || !registration.hardware->display.has_value()) {
        return StepResult::NotNeeded;
    }
    const pedal::DisplayConfig& config = *registration.hardware->display;
    if (!m_I2CBus.Initialize()) {
        m_Logger.Write(kFrom, LogError, "display: I2C %u not available", kCodecI2cBus);
        return StepResult::Failed;
    }
    IDisplayService& display = registration.createDisplay();
    if (!display.Start({.pI2CBus = &m_I2CBus, .pCores = &m_Cores, .pConfig = &config})) {
        m_Logger.Write(kFrom, LogError, "display: no response at I2C address 0x%02X",
                       static_cast<unsigned>(config.i2cAddress));
        return StepResult::Failed;
    }
    m_pDisplay = &display;
    m_Logger.Write(kFrom, LogNotice, "display: %ux%u at up to %u fps",
                   static_cast<unsigned>(config.width), static_cast<unsigned>(config.height),
                   static_cast<unsigned>(config.maxFps));
    return StepResult::Done;
}

StepResult CKernel::StartControls() {
    // Also without declared controls: the footswitch is sampled here.
    const pedal::ControlList& controls = pedal::kRegisteredEffect.hardware->controls;
    // The stored values, clamped to the declarations (settings-storage spec).
    pedal::ControlValueMap stored = m_Settings.Payload().framework.controls;
    const pedal::StoredControls prepared = pedal::PrepareStoredControls(controls, stored);
    for (const pedal::ClampedControl& clamped : prepared.clamped) {
        m_Logger.Write(kFrom, LogWarning, "control %s: stored value %f out of range, using %f",
                       clamped.id.c_str(), static_cast<double>(clamped.stored),
                       static_cast<double>(clamped.applied));
    }
    if (prepared.Changed()) {
        m_Settings.Change().framework.controls = std::move(stored);
    }
    return m_Controls.Start(prepared.values, Now()) ? StepResult::Done : StepResult::Failed;
}

void CKernel::PollControls(std::chrono::milliseconds now) {
    m_Controls.Poll(now);
    // Moved controls go into the live settings; the writer saves them later.
    if (const std::uint32_t changed = m_Controls.TakeChanges(); changed != 0) {
        pedal::RecordControlChanges(m_Settings.Change(),
                                    pedal::kRegisteredEffect.hardware->controls, m_ControlValues,
                                    changed);
    }
}

bool CKernel::StartCodec() {
    if (!m_I2CBus.Initialize()) {
        m_Logger.Write(kFrom, LogError, "I2C %u not available", kCodecI2cBus);
        return false;
    }
    return m_Codec.Probe() && m_Codec.Configure();
}

bool CKernel::StartAudioStream() {
    m_Sound.emplace(&m_Interrupt, &m_Codec);
    if (!m_Sound->AllocateQueues()) {
        return false;
    }
    if (!m_Sound->Start()) {
        m_Logger.Write(kFrom, LogError, "I2S stream did not start");
        return false;
    }
    if constexpr (pedal::kCodecClockMode == pedal::CodecClockMode::PiMaster) {
        // The codec PLL can follow the Pi's word clock only once it runs.
        if (!m_Codec.StartSampleRateMatching()) {
            return false;
        }
    }
    return true;
}

bool CKernel::StartAudio() {
    // The rules skip this step without the stream and the effect; the checks
    // keep it safe on its own.
    if (!m_Sound.has_value() || m_pEffect == nullptr) {
        m_Logger.Write(kFrom, LogError, "no audio stream or no effect to process audio");
        return false;
    }
    // The effect's output passes the fade, silent until the pedal engages.
    m_Output.emplace(*m_pEffect);
    m_AudioEngine.Prepare(*m_Sound, *m_Output);
    m_Cores.StartAudio(m_AudioEngine);
    // The codec stays muted since its configuration; the bypass sequence
    // unmutes it once the relay has switched.
    return true;
}

void CKernel::ReportDropouts(std::chrono::milliseconds now) {
    const std::uint64_t dropouts = m_AudioEngine.Dropouts();
    if (dropouts == m_ReportedDropouts || now - m_LastDropoutReport < kDropoutReportInterval) {
        return;
    }
    m_Logger.Write(kFrom, LogWarning, "audio: %llu dropouts (%llu since the last report)",
                   static_cast<unsigned long long>(dropouts),
                   static_cast<unsigned long long>(dropouts - m_ReportedDropouts));
    m_ReportedDropouts = dropouts;
    m_LastDropoutReport = now;
}

void CKernel::RestoreBypass() {
    const pedal::BypassSettings& bypass = m_Settings.Payload().framework.bypass;
    const bool engaged = pedal::PowerOnEngaged(bypass);
    m_Logger.Write(kFrom, LogNotice, "bypass: power-on mode %s: %s",
                   PowerOnModeName(bypass.powerOn), engaged ? "engaging" : "bypassed");
    // The main loop runs the sequence once core 1 completes blocks.
    m_Bypass.Request(engaged);
}

void CKernel::PollBypass(std::chrono::milliseconds now) {
    // The audio path counts only while core 1 completes blocks: a stall drops
    // the relay within milliseconds instead of waiting for the watchdog.
    const bool alive = m_AudioRunning && m_AudioActivity.Update(m_Cores.AudioBlocks(), now);
    if (m_AudioAlive && !alive) {
        m_Logger.Write(kFrom, LogError, "audio: core 1 stopped completing blocks, bypassing");
    }
    m_AudioAlive = alive;
    m_Bypass.SetAudioPath(alive);

    for (std::uint32_t presses = m_Controls.TakeFootswitchPresses(); presses > 0; --presses) {
        if (!m_Bypass.Toggle()) {
            m_Logger.Write(kFrom, LogWarning, "footswitch: %s, staying in bypass",
                           m_Bypass.Updating() ? "update in progress" : "no audio path");
            continue;
        }
        if (pedal::SavesBypassToggles(m_Settings.Payload().framework.bypass)) {
            m_Settings.Change().framework.bypass.engaged = m_Bypass.Target();
        }
    }

    switch (m_Bypass.Poll(now, *this)) {
        case pedal::BypassEvent::None:
            break;
        case pedal::BypassEvent::Engaged:
            m_Logger.Write(kFrom, LogNotice, "engaged");
            break;
        case pedal::BypassEvent::Bypassed:
            m_Logger.Write(kFrom, LogNotice, "bypassed");
            break;
        case pedal::BypassEvent::CodecFault:
            m_Logger.Write(kFrom, LogError, "codec mute failed: bypassed, engaging blocked");
            break;
    }

    const pedal::StatusIndication indication =
        pedal::SelectIndication(m_Bypass.Updating(), m_Bypass.AudioFault(), m_Bypass.Engaging());
    m_StatusLed.Set(pedal::StatusLedOn(indication, now));
    if (m_pDisplay != nullptr) {
        m_pDisplay->ShowStatus(pedal::SelectDisplayStatus(indication, Session().Progress()));
    }
}

void CKernel::WaitForBypass() {
    const std::chrono::milliseconds deadline = Now() + kBypassBeforeRebootTimeout;
    while (m_Bypass.Phase() != pedal::BypassPhase::Bypassed && Now() < deadline) {
        static_cast<void>(m_Bypass.Poll(Now(), *this));
    }
}

void CKernel::BypassForReboot() {
    // Not saved: under "last state" the pedal comes back as the player left it.
    m_Bypass.Request(false);
    WaitForBypass();
    m_Relay.SetEnergized(false);
    m_StatusLed.Set(false);
}

bool CKernel::StartUsbLink() {
    return m_UsbLink.Initialize();
}

void CKernel::ReadBootState() {
    if (!m_SdCard.Usable(pedal::Partition::Boot)) {
        return;
    }
    const std::optional<pedal::SelectedBootState> current = m_BootState.Load();
    if (!current) {
        m_Logger.Write(kFrom, LogWarning, "no valid boot state on partition 1");
        return;
    }
    const pedal::BootState& state = current->state;
    // The active slot for the device information; without a card it stays unknown.
    m_ActiveSlot = state.active == pedal::Slot::A ? pedal::BootSlotName::A : pedal::BootSlotName::B;
    if (state.trial) {
        // New firmware may write its confirmation, never the rollback target.
        m_SdCard.Policy().EnterTrial();
        m_OnTrial = true;
        m_Logger.Write(kFrom, LogNotice, "slot %c on trial (%u boot attempts left)",
                       SlotLetter(state.active), static_cast<unsigned>(state.attemptsLeft));
    } else if (state.lastTrial == pedal::TrialResult::RolledBack) {
        m_Logger.Write(kFrom, LogWarning, "the last update was rolled back: slot %c is active",
                       SlotLetter(state.active));
    }
}

void CKernel::PollUpdate() {
    pedal::UpdateSession& session = Session();
    if (session.Active()) {
        if (m_UsbLink.Connection() != m_UpdateConnection) {
            session.OnLinkLost();
        } else {
            static_cast<void>(session.Poll(Now()));
        }
    }
    // Ended without a switch (abort, link loss, timeout, card or verify
    // error): the previous bypass state returns (task 20.3).
    if (m_Bypass.Updating() && !session.Active() && !session.RebootPending()) {
        m_Bypass.EndUpdate();
        m_UpdateConnection.reset();
        m_Logger.Write(kFrom, LogWarning, "update ended: %s; boot state unchanged",
                       UpdateOutcomeText(session.LastOutcome()));
    }
}

void CKernel::PollTrial(std::chrono::milliseconds now) {
    // Healthy: core 1 completes blocks and the codec has no fault.
    switch (m_Trial.Poll(now, !m_Bypass.AudioFault())) {
        case pedal::TrialEvent::None:
            return;
        case pedal::TrialEvent::Failed:
            m_Logger.Write(kFrom, LogError,
                           "trial failed: %s; not confirming, the watchdog resets the pedal",
                           pedal::TrialFaultName(m_Trial.Fault()));
            if (m_Startup.capabilities.Has(Capability::Storage)) {
                m_LogWriter.Flush();
            }
            return;
        case pedal::TrialEvent::Confirm:
            ConfirmTrial(now);
            return;
    }
}

void CKernel::ConfirmTrial(std::chrono::milliseconds now) {
    const std::optional<pedal::SelectedBootState> current = m_BootState.Load();
    const std::optional<pedal::BootState> confirmed =
        current ? pedal::BuildTrialConfirmed(current->state) : std::nullopt;
    if (confirmed) {
        if (!m_BootState.Write(pedal::PlanBootStateWrite(current, *confirmed))) {
            m_Logger.Write(kFrom, LogError, "trial confirmation not written, retrying");
            m_Trial.ConfirmFailed(now);
            return;
        }
        m_Logger.Write(kFrom, LogNotice, "trial confirmed: slot %c stays active",
                       SlotLetter(confirmed->active));
    } else {
        m_Logger.Write(kFrom, LogWarning, "trial no longer pending in the boot state");
    }
    m_Trial.Confirmed();
    m_SdCard.Policy().EnterNormal();
    m_Settings.HoldSaves(false);
}

std::expected<pedal::Slot, pedal::UpdateFailure> CKernel::UpdateBegin(
    const pedal::UpdateRequest& request) {
    if (!m_SdCard.Usable(pedal::Partition::Boot)) {
        return std::unexpected(
            pedal::UpdateFailure{.error = pedal::UpdateError::Unavailable, .nextOffset = 0});
    }
    const std::expected<pedal::Slot, pedal::UpdateFailure> slot = Session().Begin(request, Now());
    if (!slot) {
        m_Logger.Write(kFrom, LogWarning, "update.begin rejected: %s",
                       pedal::UpdateErrorName(slot.error().error));
        return slot;
    }
    m_UpdateConnection = m_UsbLink.Connection();
    // The relay drops before the first chunk is written (task 20.3).
    m_Bypass.BeginUpdate();
    WaitForBypass();
    m_Logger.Write(kFrom, LogNotice, "update: writing slot %c, %u bytes, version %s",
                   SlotLetter(*slot), static_cast<unsigned>(request.size),
                   pedal::FormatVersion(request.version).c_str());
    return slot;
}

std::expected<std::uint32_t, pedal::UpdateFailure> CKernel::UpdateChunk(
    std::uint32_t offset, std::span<const std::uint8_t> data) {
    return Session().Chunk(offset, data, Now());
}

std::expected<pedal::UpdateSwitched, pedal::UpdateFailure> CKernel::UpdateCommit() {
    const std::expected<pedal::UpdateSwitched, pedal::UpdateFailure> switched =
        Session().Commit(Now());
    if (!switched) {
        m_Logger.Write(kFrom, LogError, "update.commit failed: %s",
                       pedal::UpdateErrorName(switched.error().error));
        return switched;
    }
    m_SlotWriter.Release();
    m_Logger.Write(kFrom, LogNotice,
                   "update: slot %c verified (CRC32 %08x), boot state switched; rebooting",
                   SlotLetter(switched->slot), static_cast<unsigned>(switched->image.crc32));
    // After the response went out; the pedal stays in bypass until then.
    RequestReboot();
    return switched;
}

std::expected<void, pedal::UpdateFailure> CKernel::UpdateAbort() {
    return Session().Abort();
}

pedal::UpdateStatusReport CKernel::UpdateStatus() {
    pedal::UpdateStatusReport report{.bootState = std::nullopt,
                                     .lastSession = Session().LastOutcome(),
                                     .session = Session().Progress()};
    if (m_SdCard.Usable(pedal::Partition::Boot)) {
        if (const std::optional<pedal::SelectedBootState> current = m_BootState.Load()) {
            report.bootState = current->state;
        }
    }
    return report;
}

pedal::DeviceInfo CKernel::GetDeviceInfo() {
    const pedal::EffectRegistration& registration = pedal::kRegisteredEffect;
    return pedal::DeviceInfo{
        .deviceId = registration.deviceId,
        .effectName = registration.name,
        .effectVersion = registration.version,
        .activeSlot = m_ActiveSlot,
        .settingsSchema = m_pEffect != nullptr ? m_pEffect->SettingsSchema() : 0,
    };
}

const pedal::SettingsPayload& CKernel::LiveSettings() {
    return m_Settings.Payload();
}

const pedal::EffectBase* CKernel::Effect() {
    return m_pEffect;
}

const pedal::ControlList& CKernel::Controls() {
    return pedal::kRegisteredEffect.hardware->controls;
}

const pedal::ControlValues& CKernel::Values() {
    return m_ControlValues;
}

std::expected<void, pedal::LinkError> CKernel::ApplySettings(pedal::SettingsPut put) {
    if (m_pEffect == nullptr) {
        return LinkFailure("no effect");
    }
    // The effect first: if it refuses, nothing changes.
    if (const auto applied = m_pEffect->ApplySettings(put.effect); !applied) {
        return LinkFailure(std::string{"effect settings: "} +
                           pedal::SettingsCodecErrorName(applied.error()));
    }
    pedal::SettingsPayload& payload = m_Settings.Change();
    payload.framework.bypass.powerOn = put.powerOn;
    payload.framework.controls = std::move(put.controls);
    payload.effect = glz::raw_json{std::move(put.effect)};
    if (payload.framework.activePreset.has_value()) {
        payload.framework.modified = true;
    }
    // The controls follow; potentiometers wait for pickup (design D14).
    m_Controls.Restore(put.values);
    m_Logger.Write(kFrom, LogNotice, "settings changed over USB");
    return {};
}

std::expected<pedal::LogRead, pedal::LinkError> CKernel::ReadLog(pedal::LogFile file,
                                                                 std::uint64_t offset,
                                                                 std::span<char> buffer) {
    if (!m_Startup.capabilities.Has(Capability::Storage)) {
        return LinkFailure("no SD card storage");
    }
    const bool current = file == pedal::LogFile::Current;
    // A download starts with what the RAM log holds so far.
    if (current && offset == 0) {
        m_LogWriter.Flush();
    }
    const auto read = m_SettingsVolume.ReadAt(
        current ? pedal::kLogFileName : pedal::kPreviousLogFileName, offset, buffer);
    if (!read) {
        if (read.error() == FR_NO_FILE) {
            return pedal::LogRead{};
        }
        return LinkFailure("log read failed (FatFs error " +
                           std::to_string(static_cast<unsigned>(read.error())) + ")");
    }
    return pedal::LogRead{.fileSize = read->fileSize, .length = read->length};
}

std::expected<void, pedal::LinkError> CKernel::SavePreset(pedal::Preset preset) {
    // Checked on a copy: a rejected save changes nothing and schedules no write.
    pedal::SettingsPayload candidate = m_Settings.Payload();
    const std::uint32_t id = preset.id;
    if (const auto stored = pedal::StorePreset(candidate, std::move(preset)); !stored) {
        return std::unexpected(pedal::PresetLinkError(stored.error()));
    }
    m_Settings.Change() = std::move(candidate);
    m_Logger.Write(kFrom, LogNotice, "preset %u saved over USB", id);
    return {};
}

std::expected<void, pedal::LinkError> CKernel::SelectPreset(std::uint32_t id) {
    if (m_pEffect == nullptr) {
        return LinkFailure("no effect");
    }
    const auto selection = pedal::PreparePresetSelection(
        m_Settings.Payload(), id, pedal::kRegisteredEffect.hardware->controls);
    if (!selection) {
        return std::unexpected(pedal::PresetLinkError(selection.error()));
    }
    // The effect first (from the next block): if it refuses, nothing changes.
    if (const auto applied = m_pEffect->ApplySettings(selection->effect); !applied) {
        return LinkFailure(std::string{"preset effect settings: "} +
                           pedal::SettingsCodecErrorName(applied.error()));
    }
    pedal::CommitPresetSelection(m_Settings.Change(), *selection);
    // Potentiometers keep the preset's values until the knob moves (pickup rule).
    m_Controls.Restore(selection->values);
    m_Logger.Write(kFrom, LogNotice, "preset %u selected", id);
    return {};
}

std::expected<void, pedal::LinkError> CKernel::DeletePreset(std::uint32_t id) {
    if (pedal::FindPreset(m_Settings.Payload(), id) == nullptr) {
        return std::unexpected(pedal::PresetLinkError(pedal::PresetError::NotFound));
    }
    static_cast<void>(pedal::DeletePreset(m_Settings.Change(), id));
    m_Logger.Write(kFrom, LogNotice, "preset %u deleted", id);
    return {};
}

void CKernel::SetRelayEnergized(bool energized) noexcept {
    m_Relay.SetEnergized(energized);
}

bool CKernel::SetCodecMuted(bool muted) noexcept {
    return m_Codec.SetMute(muted);
}

void CKernel::SetOutputRamp(bool up) noexcept {
    if (m_Output.has_value()) {
        m_Output->SetUp(up);
    }
}

StepResult CKernel::RunStep(StartupStep step, Capabilities available) {
    switch (step) {
        case StartupStep::RelayBypass:
            // First of all: the relay pin of the registered effect, without
            // constructing the effect (design D8).
            if (!m_Relay.Configure(pedal::kRegisteredEffect.hardware->relay)) {
                m_Logger.Write(kFrom, LogError, "relay GPIO %u is not in BCM 9..27",
                               pedal::kRegisteredEffect.hardware->relay.number);
                return StepResult::Failed;
            }
            return StepResult::Done;
        case StartupStep::Watchdog:
            m_Watchdog.StartForStartup();
            return StepResult::Done;
        case StartupStep::Display:
            return StartDisplay();
        case StartupStep::Storage:
            return StartStorage() ? StepResult::Done : StepResult::Failed;
        case StartupStep::SettingsLoad:
            m_Settings.Load(available.Has(Capability::Storage));
            return StepResult::Done;
        case StartupStep::EffectSetup:
            SetUpEffect();
            return StepResult::Done;
        case StartupStep::EffectInit:
            return InitEffect() ? StepResult::Done : StepResult::Failed;
        case StartupStep::Codec:
            return StartCodec() ? StepResult::Done : StepResult::Failed;
        case StartupStep::AudioStream:
            return StartAudioStream() ? StepResult::Done : StepResult::Failed;
        case StartupStep::Controls:
            return StartControls();
        case StartupStep::AudioStart:
            return StartAudio() ? StepResult::Done : StepResult::Failed;
        case StartupStep::BypassRestore:
            RestoreBypass();
            return StepResult::Done;
        case StartupStep::UsbLink:
            return StartUsbLink() ? StepResult::Done : StepResult::Failed;
    }
    return StepResult::Failed;  // not reached: every enumerator is handled above
}

void CKernel::Completed(StartupStep step, StepOutcome outcome) {
    TLogSeverity severity = LogNotice;
    if (outcome == StepOutcome::Failed) {
        severity = LogError;
    } else if (outcome == StepOutcome::Skipped) {
        severity = LogWarning;
    }
    m_Logger.Write(kFrom, severity, "startup: %s: %s", pedal::StepName(step),
                   pedal::OutcomeName(outcome));
    m_Watchdog.ServiceStartup();
}

void CKernel::LogSummary() {
    if (m_Startup.halted) {
        m_Logger.Write(kFrom, LogError, "startup halted; the relay stays in bypass");
        return;
    }
    if (!m_Startup.capabilities.Has(Capability::Storage)) {
        m_Logger.Write(kFrom, LogWarning, "no SD card storage: settings and log are not saved");
    }
    if (!m_Startup.capabilities.Has(Capability::UsbLink)) {
        m_Logger.Write(kFrom, LogWarning, "no USB link");
    }
    if (m_Startup.Degraded()) {
        m_Logger.Write(kFrom, LogWarning, "degraded: no audio path, the pedal stays in bypass");
    } else {
        m_Logger.Write(kFrom, LogNotice, "startup complete");
    }
}
