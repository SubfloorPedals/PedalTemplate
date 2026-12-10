/*
 *  effect.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-07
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

// The effect API (design D8, effect-api spec). An effect derives from
// pedal::Effect<Settings>, declares its hardware and device ID, and is
// registered once per build with PEDAL_REGISTER_EFFECT
// (effect_registration.h):
//
//   struct GainSettings {
//       static constexpr unsigned schema = 1;
//       float gain = 1.0F;
//   };
//
//   class GainEffect final : public pedal::Effect<GainSettings> {
//   public:
//       static constexpr pedal::Hardware kHardware{...};
//       static constexpr pedal::DeviceId kDeviceId{.vendor = 0, .deviceType = 2};
//       void Process(pedal::AudioBlock& block, const pedal::ControlValues& controls) noexcept
//       override;
//   };
//
// Where the hooks run:
//   - Init: core 0, once, after the stored settings were handed over and
//     before audio starts. May allocate. False fails the effect-init step:
//     the pedal stays in bypass.
//   - OnSettings: core 1, at a block boundary, with the settings the
//     framework published since the last block. Real time.
//   - Process: core 1, once per block. Real time: no allocation, no locks,
//     no I/O, no blocking.
//   - Render: core 2, at the display's rate, only with a declared display
//     and only after Init succeeded. Draws into the canvas (canvas.h), which
//     the framework then pushes to the display. Reads the control values and
//     what the effect shares through atomics; not LiveSettings, which belong
//     to core 1. No allocation, and no I2C or SPI of its own.
//   - Migrate: core 0, at startup, for each stored section with an older
//     schema; rewrites the JSON to the current schema.
//
// Settings reach the audio core through a triple buffer: core 0 reads new
// settings into a free slot and publishes it; core 1 takes it at the next
// block, so the audio path never allocates, locks or copies. Prefer
// fixed-size members (numbers, enums, std::array), so that settings never
// allocate on the audio side either.

#pragma once

#include <pedal/audio_block.h>
#include <pedal/audio_config.h>
#include <pedal/canvas.h>
#include <pedal/control_values.h>
#include <pedal/json_error.h>
#include <pedal/settings.h>
#include <pedal/settings_codec.h>
#include <pedal/triple_buffer.h>

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace pedal {

// What Init gets besides the settings.
struct EffectContext {
    unsigned sampleRateHz = kSampleRateHz;
    std::size_t blockFrames = kBlockFrames;
    const ControlValues* controls = nullptr;  // the framework's live control values
};

// The framework's view of the effect, independent of its settings type.
// Implemented by Effect<TSettings>; effects do not derive from it directly.
class EffectBase : public IAudioProcessor, public EffectSettingsMigrator {
public:
    EffectBase() = default;
    EffectBase(const EffectBase&) = delete;
    EffectBase(EffectBase&&) = delete;
    EffectBase& operator=(const EffectBase&) = delete;
    EffectBase& operator=(EffectBase&&) = delete;
    ~EffectBase() override = default;

    // --- Core 0 ---

    [[nodiscard]] virtual unsigned SettingsSchema() const noexcept = 0;

    // Reads an effect section (tolerant: missing keys keep their defaults)
    // and hands the settings to the audio core at the next block boundary.
    // On an error the effect keeps its settings.
    [[nodiscard]] virtual std::expected<void, SettingsCodecError> ApplySettings(
        std::string_view effectJson) = 0;

    // The settings applied last, as an effect section with "schema".
    [[nodiscard]] virtual std::expected<std::string, SettingsCodecError> SerializeSettings()
        const = 0;

    // Checks an effect section from the host without applying it, and
    // returns it normalized (defaults filled in, "schema" stamped), or where
    // it failed (usb-config-link spec, "Read and write settings").
    [[nodiscard]] virtual std::expected<std::string, JsonError> NormalizeSettings(
        std::string_view effectJson) const = 0;

    // Calls Init with the settings applied so far. Before the audio start.
    [[nodiscard]] virtual bool Start(const EffectContext& context) = 0;

    // --- Core 2 ---

    // Calls Render once the effect started; before, it leaves the canvas.
    virtual void RenderFrame(Canvas& canvas) = 0;
};

template <EffectSettings TSettings>
class Effect : public EffectBase {
public:
    using Settings = TSettings;

    // --- Hooks ---

    [[nodiscard]] virtual bool Init(const Settings& /*settings*/,
                                    const EffectContext& /*context*/) {
        return true;
    }
    virtual void OnSettings(const Settings& /*settings*/) noexcept {}
    virtual void Process(AudioBlock& block, const ControlValues& controls) noexcept = 0;
    virtual void Render(Canvas& /*canvas*/, const ControlValues& /*controls*/) {}

    // Default: only the current schema loads unchanged; an older section is
    // left as it is, and tolerant reading keeps what still fits.
    bool Migrate(unsigned fromSchema, std::string& /*effectJson*/) override {
        return fromSchema == Settings::schema;
    }

    // --- EffectBase ---

    [[nodiscard]] unsigned SettingsSchema() const noexcept final { return Settings::schema; }

    [[nodiscard]] std::expected<void, SettingsCodecError> ApplySettings(
        std::string_view effectJson) final {
        Settings& next = m_Live.Back();
        if (auto read = SettingsCodec<Settings>::Read(effectJson, next); !read) {
            return read;
        }
        m_Applied = next;
        m_Live.Publish();
        return {};
    }

    [[nodiscard]] std::expected<std::string, SettingsCodecError> SerializeSettings() const final {
        return SettingsCodec<Settings>::Write(m_Applied);
    }

    [[nodiscard]] std::expected<std::string, JsonError> NormalizeSettings(
        std::string_view effectJson) const final {
        return SettingsCodec<Settings>::Normalize(effectJson);
    }

    [[nodiscard]] bool Start(const EffectContext& context) final {
        if (context.controls == nullptr) {
            return false;
        }
        m_pControls = context.controls;
        // Core 1 does not run yet: the startup settings become the live ones
        // here, so the first block gets no OnSettings call for them.
        static_cast<void>(m_Live.Acquire());
        return Init(m_Applied, context);
    }

    // Core 1: the settings published since the last block, then the block.
    void ProcessAudio(AudioBlock& block) noexcept final {
        if (m_pControls == nullptr) {
            return;  // not started: the output stays silent
        }
        if (m_Live.Acquire()) {
            OnSettings(m_Live.Front());
        }
        Process(block, *m_pControls);
    }

    void RenderFrame(Canvas& canvas) final {
        if (m_pControls != nullptr) {
            Render(canvas, *m_pControls);
        }
    }

protected:
    // The settings the audio core runs with, for Process and OnSettings
    // (core 1). Init gets the same values.
    [[nodiscard]] const Settings& LiveSettings() const noexcept { return m_Live.Front(); }

private:
    TripleBuffer<Settings> m_Live;
    Settings m_Applied{};  // core 0's copy of the settings applied last
    const ControlValues* m_pControls = nullptr;
};

}  // namespace pedal
