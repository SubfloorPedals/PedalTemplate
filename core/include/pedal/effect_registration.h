/*
 *  effect_registration.h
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

// The one effect of a build (design D8, effect-api spec "Single effect per
// firmware"). The effect's source registers it once, at namespace scope:
//
//   PEDAL_REGISTER_EFFECT(PassthroughEffect);
//
// This defines pedal::kRegisteredEffect, which the framework reads:
//   - a second registration fails the build: "redefinition" in one source,
//     "multiple definition of pedal::kRegisteredEffect" from the linker
//     across sources;
//   - no registration fails to link: "undefined reference to
//     pedal::kRegisteredEffect".
// The registration also checks the effect at compile time: it must derive
// from pedal::Effect<Settings> and declare kHardware and kDeviceId, and
// kHardware must pass ValidateHardware (hardware_check.h). A failed hardware
// check names the problem, and pedal::ReportHardware's template arguments in
// the compiler's message name the GPIO and both of its users.
//
// kRegisteredEffect is constant initialized, so the framework can read the
// pin assignment before any constructor has run and without constructing the
// effect; create() constructs it later, in static storage.
//
// Display support (design D13, task 21.7): a registration refers to
// pedal::CreateDisplayService, which only the framework's display library
// defines, and only when the effect declares a display. The linker pulls
// that library, with Circle's display driver, into the app only then; a build
// without a display carries none of it. A declared display must be one the
// framework has a driver for (DisplayDriverAvailable, hardware.h).

#pragma once

#include <pedal/device_id.h>
#include <pedal/effect.h>
#include <pedal/hardware.h>
#include <pedal/hardware_check.h>

#include <array>
#include <concepts>
#include <cstddef>
#include <new>
#include <string_view>
#include <type_traits>

// The framework's display service (framework/display/display_service.h).
class IDisplayService;

namespace pedal {

// Defined by the framework's display library: constructs the display service
// in static storage on the first call and returns it on later ones.
[[nodiscard]] IDisplayService& CreateDisplayService();

// Name and version reported to the companion app when the effect declares
// none (usb-config-link spec, "Device information").
inline constexpr std::string_view kUnnamedEffect = "effect";
inline constexpr std::string_view kUnversionedEffect = "0.0.0";

struct EffectRegistration {
    const Hardware* hardware = nullptr;             // the effect's kHardware
    DeviceId deviceId;                              // the effect's kDeviceId
    std::string_view name = kUnnamedEffect;         // the effect's kName, if declared
    std::string_view version = kUnversionedEffect;  // the effect's kVersion, if declared
    EffectBase& (*create)() = nullptr;              // constructs the effect; call once
    IDisplayService& (*createDisplay)() = nullptr;  // set only with a declared display
};

extern const EffectRegistration kRegisteredEffect;

template <typename T>
concept DeclaresHardware =
    requires { requires std::same_as<std::remove_cvref_t<decltype(T::kHardware)>, Hardware>; };

// Optional: static constexpr std::string_view kName, kVersion.
template <typename T>
concept DeclaresName = requires {
    { T::kName } -> std::convertible_to<std::string_view>;
};
template <typename T>
concept DeclaresVersion = requires {
    { T::kVersion } -> std::convertible_to<std::string_view>;
};

template <typename T>
concept DeclaresDeviceId =
    requires { requires std::same_as<std::remove_cvref_t<decltype(T::kDeviceId)>, DeviceId>; };

// Static storage for the effect, without heap and without a destructor to
// register: the effect lives until the reset.
template <typename TEffect>
class EffectStorage {
public:
    constexpr EffectStorage() = default;

    // Constructs the effect on the first call; later calls return it.
    [[nodiscard]] TEffect& Get() {
        if (m_pEffect == nullptr) {
            // Placement new into the static bytes: nothing to own or delete.
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            m_pEffect = ::new (static_cast<void*>(m_Bytes.data())) TEffect();
        }
        return *m_pEffect;
    }

private:
    alignas(TEffect) std::array<std::byte, sizeof(TEffect)> m_Bytes{};
    TEffect* m_pEffect = nullptr;
};

template <typename TEffect>
[[nodiscard]] EffectBase& CreateEffect() {
    static constinit EffectStorage<TEffect> storage;
    return storage.Get();
}

// Fails the build for a hardware check that found a problem. The compiler
// prints the template arguments: the error, the GPIO (or MCP3008 channel)
// and the pin's two users, each with a control index where it is a control.
template <HardwareError kError, unsigned kPin, PinUser kFirstUser, unsigned kFirstIndex,
          PinUser kSecondUser, unsigned kSecondIndex>
consteval void ReportHardware() {
    static_assert(kError != HardwareError::PinOutOfRange,
                  "kHardware: a GPIO above 27 (kPin, used by kSecondUser)");
    static_assert(kError != HardwareError::RelayNotPullDown,
                  "kHardware: the relay must be on BCM GPIO 9 to 27, which reset to pull-down "
                  "(kPin)");
    static_assert(kError != HardwareError::CodecZeroPin,
                  "kHardware: a GPIO the Codec Zero uses (kPin, wanted by kSecondUser)");
    static_assert(kError != HardwareError::UartPin,
                  "kHardware: a GPIO of the log UART (kPin, wanted by kSecondUser)");
    static_assert(kError != HardwareError::Spi0Overlap,
                  "kHardware: a GPIO of SPI0 (7 to 11), which the MCP3008 or the SPI display "
                  "uses (kPin, wanted by kSecondUser)");
    static_assert(kError != HardwareError::PinUsedTwice,
                  "kHardware: a GPIO is used twice (kPin, by kFirstUser and kSecondUser)");
    static_assert(kError != HardwareError::ChipSelectNotSpi0,
                  "kHardware: an SPI chip select must be CE0 (GPIO 8) or CE1 (GPIO 7) (kPin, "
                  "kSecondUser)");
    static_assert(kError != HardwareError::ControlIdEmpty,
                  "kHardware: a control without an id (kSecondIndex)");
    static_assert(kError != HardwareError::ControlIdUsedTwice,
                  "kHardware: two controls with one id (kFirstIndex, kSecondIndex)");
    static_assert(kError != HardwareError::ControlBinding,
                  "kHardware: a control's pins or MCP3008 channel do not fit its type "
                  "(kSecondIndex)");
    static_assert(kError != HardwareError::PotentiometerWithoutAdc,
                  "kHardware: a potentiometer needs an MCP3008 (.adc) (kSecondIndex)");
    static_assert(kError != HardwareError::AdcChannelOutOfRange,
                  "kHardware: MCP3008 channels are 0 to 7 (kPin, kSecondIndex)");
    static_assert(kError != HardwareError::AdcChannelUsedTwice,
                  "kHardware: two potentiometers on one MCP3008 channel (kPin, kFirstIndex, "
                  "kSecondIndex)");
    static_assert(kError != HardwareError::ControlRange,
                  "kHardware: a control's range needs minimum < maximum, step >= 0 and the "
                  "default inside (kSecondIndex)");
    static_assert(kError != HardwareError::DisplayBinding,
                  "kHardware: only an SPI display has a chip select (kPin)");
    static_assert(kError != HardwareError::DisplayFrameRate,
                  "kHardware: a display renders at 1 to 30 fps");
}

// Fails the build for a display the framework has no driver for.
template <bool kAvailable>
consteval void ReportDisplayDriver() {
    static_assert(kAvailable,
                  "kHardware: the framework has no driver for this display (SSD1306 on I2C, "
                  "128x64 or 128x32)");
}

template <typename TEffect>
[[nodiscard]] consteval EffectRegistration MakeEffectRegistration() {
    static_assert(std::derived_from<TEffect, EffectBase>,
                  "PEDAL_REGISTER_EFFECT: the effect must derive from pedal::Effect<Settings>");
    static_assert(DeclaresHardware<TEffect>,
                  "PEDAL_REGISTER_EFFECT: the effect must declare static constexpr "
                  "pedal::Hardware kHardware");
    static_assert(DeclaresDeviceId<TEffect>,
                  "PEDAL_REGISTER_EFFECT: the effect must declare static constexpr "
                  "pedal::DeviceId kDeviceId");
    if constexpr (std::derived_from<TEffect, EffectBase> && DeclaresHardware<TEffect> &&
                  DeclaresDeviceId<TEffect>) {
        constexpr HardwareCheck kCheck = ValidateHardware(TEffect::kHardware);
        ReportHardware<kCheck.error, kCheck.pin, kCheck.first.user, kCheck.first.index,
                       kCheck.second.user, kCheck.second.index>();
        EffectRegistration registration{.hardware = &TEffect::kHardware,
                                        .deviceId = TEffect::kDeviceId,
                                        .name = kUnnamedEffect,
                                        .version = kUnversionedEffect,
                                        .create = &CreateEffect<TEffect>,
                                        .createDisplay = nullptr};
        if constexpr (TEffect::kHardware.display.has_value()) {
            ReportDisplayDriver<DisplayDriverAvailable(*TEffect::kHardware.display)>();
            registration.createDisplay = &CreateDisplayService;
        }
        if constexpr (DeclaresName<TEffect>) {
            registration.name = TEffect::kName;
        }
        if constexpr (DeclaresVersion<TEffect>) {
            registration.version = TEffect::kVersion;
        }
        return registration;
    } else {
        return EffectRegistration{};
    }
}

}  // namespace pedal

// The one registration point (design D8): defines pedal::kRegisteredEffect.
// Use it once, at namespace scope, followed by a semicolon.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): a macro is the design's registration point
#define PEDAL_REGISTER_EFFECT(EffectType)                                  \
    constinit const ::pedal::EffectRegistration pedal::kRegisteredEffect = \
        ::pedal::MakeEffectRegistration<EffectType>()
