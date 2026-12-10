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

// Application kernel on core 0 (design D6, framework-startup spec):
//   1. Circle's core services: interrupts, UART, logger into the RAM log,
//      timer, the other cores.
//   2. The startup sequence of pedal::RunStartup, beginning with the relay
//      pin of the registered effect, driven low.
//   3. The main loop: watchdog, potentiometers and control changes, the
//      footswitch and the bypass sequence, the status LED, settings writer,
//      log writer, dropout reports, the USB link, the firmware update
//      session and the trial confirmation of new firmware. It ends only for a
//      reboot the framework requested, after the pedal faded to bypass and
//      pending settings and log text are on the card.
//
// Pins: the PL011 UART on GPIO 14/15 (115200 baud) carries a copy of the log;
// the Codec Zero takes I2C1 on GPIO 2/3 and I2S on GPIO 18 to 21; every other
// pin belongs to the effect's kHardware.

#pragma once

#include <SDCard/emmc.h>
#include <circle/devicenameservice.h>
#include <circle/exceptionhandler.h>
#include <circle/interrupt.h>
#include <circle/koptions.h>
#include <circle/logger.h>
#include <circle/serial.h>
#include <circle/timer.h>
#include <pedal/bypass.h>
#include <pedal/control_values.h>
#include <pedal/effect.h>
#include <pedal/link.h>
#include <pedal/output_ramp.h>
#include <pedal/startup.h>
#include <pedal/trial_monitor.h>
#include <pedal/update_session.h>

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

#include "audio/audio_engine.h"
#include "audio/da7212_controller.h"
#include "audio/sound_device.h"
#include "cores.h"
#include "display/display_service.h"
#include "io/controls.h"
#include "io/i2c_bus.h"
#include "io/relay.h"
#include "io/status_led.h"
#include "storage/boot_state_store.h"
#include "storage/log_writer.h"
#include "storage/ram_log.h"
#include "storage/sd_card.h"
#include "storage/settings_store.h"
#include "storage/settings_volume.h"
#include "storage/slot_writer.h"
#include "usb/usb_link.h"
#include "watchdog_service.h"

enum TShutdownMode { ShutdownHalt, ShutdownReboot };

class CKernel final : private pedal::IStartupSteps,
                      private pedal::IBypassOutputs,
                      private pedal::ILinkHost {
public:
    CKernel();
    ~CKernel() = default;
    CKernel(const CKernel&) = delete;
    CKernel& operator=(const CKernel&) = delete;
    CKernel(CKernel&&) = delete;
    CKernel& operator=(CKernel&&) = delete;

    // Circle's core services and the startup sequence. False when either
    // could not be brought up far enough to run: main() then halts, and the
    // relay stays in bypass through its pull-downs.
    bool Initialize();

    // Core 0's main loop. Returns ShutdownReboot after RequestReboot().
    TShutdownMode Run();

    // Ends the main loop for a reboot (update, host request), after the
    // queued USB replies went out and the pending settings and log text have
    // been written.
    void RequestReboot() override;

private:
    bool InitializeCircle();
    bool StartStorage();
    void SetUpEffect();
    bool InitEffect();
    pedal::StepResult StartControls();
    pedal::StepResult StartDisplay();
    void PollControls(std::chrono::milliseconds now);
    bool StartCodec();
    bool StartAudioStream();
    bool StartAudio();
    void ReportDropouts(std::chrono::milliseconds now);
    void RestoreBypass();
    void PollBypass(std::chrono::milliseconds now);
    void BypassForReboot();
    void WaitForBypass();
    bool StartUsbLink();
    [[nodiscard]] bool RebootDue(std::chrono::milliseconds now) const;
    void ReadBootState();
    void PollUpdate();
    void PollTrial(std::chrono::milliseconds now);
    void ConfirmTrial(std::chrono::milliseconds now);

    // pedal::IStartupSteps
    pedal::StepResult RunStep(pedal::StartupStep step, pedal::Capabilities available) override;
    void Completed(pedal::StartupStep step, pedal::StepOutcome outcome) override;

    // pedal::IBypassOutputs
    void SetRelayEnergized(bool energized) noexcept override;
    [[nodiscard]] bool SetCodecMuted(bool muted) noexcept override;
    void SetOutputRamp(bool up) noexcept override;

    // pedal::ILinkHost (USB requests, main loop)
    [[nodiscard]] pedal::DeviceInfo GetDeviceInfo() override;
    [[nodiscard]] const pedal::SettingsPayload& LiveSettings() override;
    [[nodiscard]] const pedal::EffectBase* Effect() override;
    [[nodiscard]] const pedal::ControlList& Controls() override;
    [[nodiscard]] const pedal::ControlValues& Values() override;
    [[nodiscard]] std::expected<void, pedal::LinkError> ApplySettings(
        pedal::SettingsPut put) override;
    [[nodiscard]] std::expected<pedal::LogRead, pedal::LinkError> ReadLog(
        pedal::LogFile file, std::uint64_t offset, std::span<char> buffer) override;
    [[nodiscard]] std::expected<void, pedal::LinkError> SavePreset(pedal::Preset preset) override;
    [[nodiscard]] std::expected<void, pedal::LinkError> SelectPreset(std::uint32_t id) override;
    [[nodiscard]] std::expected<void, pedal::LinkError> DeletePreset(std::uint32_t id) override;
    [[nodiscard]] std::expected<pedal::Slot, pedal::UpdateFailure> UpdateBegin(
        const pedal::UpdateRequest& request) override;
    [[nodiscard]] std::expected<std::uint32_t, pedal::UpdateFailure> UpdateChunk(
        std::uint32_t offset, std::span<const std::uint8_t> data) override;
    [[nodiscard]] std::expected<pedal::UpdateSwitched, pedal::UpdateFailure> UpdateCommit()
        override;
    [[nodiscard]] std::expected<void, pedal::UpdateFailure> UpdateAbort() override;
    [[nodiscard]] pedal::UpdateStatusReport UpdateStatus() override;
    void LogSummary();

    // Order matters: each member may use the ones above it.
    CKernelOptions m_Options;
    CDeviceNameService m_DeviceNameService;
    CExceptionHandler m_ExceptionHandler;
    CInterruptSystem m_Interrupt;
    CSerialDevice m_Serial;  // interrupt driven: logging never blocks core 0 for long
    CTimer m_Timer;
    CRamLogDevice m_RamLog;
    CLogger m_Logger;
    CPedalCores m_Cores;
    CRelay m_Relay;
    CStatusLed m_StatusLed;
    CWatchdogService m_Watchdog;
    CEMMCDevice m_EMMC;  // no activity LED: its pin may belong to the effect
    CSdCard m_SdCard;
    CSettingsVolume m_SettingsVolume;
    CSettingsStore m_Settings;
    CLogWriter m_LogWriter;
    CBootStateStore m_BootState;  // for the update session and trial confirmation
    CSlotWriter m_SlotWriter;     // app.bin on the inactive slot, during an update
    CI2CBus m_I2CBus;             // I2C1, GPIO 2/3: the DA7212 and an I2C display
    CDA7212SoundController m_Codec;
    std::optional<CPedalSoundDevice> m_Sound;  // created at the audio-stream step
    CAudioEngine m_AudioEngine;
    pedal::EffectBase* m_pEffect = nullptr;       // constructed at the effect-setup step
    std::optional<pedal::RampedOutput> m_Output;  // the effect with the fade, at the audio start
    pedal::ControlValues m_ControlValues;         // written by the controls, read by the effect
    CControls m_Controls;                         // switches, encoders, potentiometers
    IDisplayService* m_pDisplay = nullptr;        // started at the display step, if declared
    CUsbLink m_UsbLink;                           // companion app (design D11)
    pedal::BootSlotName m_ActiveSlot = pedal::BootSlotName::Unknown;  // for device info
    bool m_OnTrial = false;       // the boot state's trial flag was set at startup
    pedal::TrialMonitor m_Trial;  // confirms new firmware (design D5)
    // The USB connection that began the running update (task 20.6).
    std::optional<std::uint32_t> m_UpdateConnection;

    pedal::BypassController m_Bypass;  // relay, codec mute and fade (design D12)
    pedal::AudioActivity m_AudioActivity;
    bool m_AudioAlive = false;

    pedal::StartupReport m_Startup;
    bool m_AudioRunning = false;
    std::optional<std::chrono::milliseconds> m_RebootRequestedAt;
    std::uint64_t m_ReportedDropouts = 0;
    std::chrono::milliseconds m_LastDropoutReport{0};
};
