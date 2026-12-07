/*
 *  hardware_check.h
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

// Compile-time check of an effect's hardware declaration (design D8,
// effect-api spec "Compile-time hardware declaration"). PEDAL_REGISTER_EFFECT
// runs ValidateHardware on the effect's kHardware and fails the build on the
// first problem, naming the error, the GPIO and both of its users.
//
// The rules:
//   - no GPIO above 27;
//   - the relay on BCM GPIO 9 to 27 (pull-down at reset);
//   - no pin the Codec Zero uses (kCodecZeroPins), and not the log UART;
//   - no pin used twice;
//   - with an MCP3008 or an SPI display, SPI0 (GPIO 7 to 11) is the bus's:
//     only the devices' chip selects may sit on CE0 (8) or CE1 (7);
//   - each control: a non-empty unique id, the pins or MCP3008 channel its
//     type needs, a range with minimum < maximum, step >= 0 and the default
//     inside; potentiometers only with an MCP3008, each channel once;
//   - a display renders at 1 to 30 fps, and only an SPI display has a chip
//     select.
//
// Freestanding, compile time only.

#pragma once

#include <pedal/hardware.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace pedal {

// Who uses a pin.
enum class PinUser : std::uint8_t {
    None,
    CodecZero,  // the Codec Zero (kCodecZeroPins)
    Uart,       // the framework's log UART
    Spi0Bus,    // SPI0, while an MCP3008 or an SPI display is declared
    Relay,
    Footswitch,
    StatusLed,
    Control,  // index: the control's position in kHardware.controls
    Mcp3008ChipSelect,
    DisplayChipSelect,
    DisplayDataCommand,
    DisplayReset,
};

struct ReservedPin {
    Gpio pin;
    std::string_view use;
};

// GPIOs the Codec Zero uses (docs/dev/codec-zero.md, task 2.1).
inline constexpr std::array kCodecZeroPins{
    ReservedPin{.pin = Gpio{.number = 0}, .use = "HAT ID EEPROM data (ID_SD)"},
    ReservedPin{.pin = Gpio{.number = 1}, .use = "HAT ID EEPROM clock (ID_SC)"},
    ReservedPin{.pin = Gpio{.number = 2}, .use = "I2C1 SDA, codec control"},
    ReservedPin{.pin = Gpio{.number = 3}, .use = "I2C1 SCL, codec control"},
    ReservedPin{.pin = Gpio{.number = 18}, .use = "I2S BCLK"},
    ReservedPin{.pin = Gpio{.number = 19}, .use = "I2S LRCLK"},
    ReservedPin{.pin = Gpio{.number = 20}, .use = "I2S data into the Pi (codec ADC)"},
    ReservedPin{.pin = Gpio{.number = 21}, .use = "I2S data out of the Pi (codec DAC)"},
    ReservedPin{.pin = Gpio{.number = 23}, .use = "green LED"},
    ReservedPin{.pin = Gpio{.number = 24}, .use = "red LED"},
    ReservedPin{.pin = Gpio{.number = 27}, .use = "push button"},
};

// The PL011 UART that carries the log (framework/kernel.h).
inline constexpr std::array kUartPins{
    ReservedPin{.pin = Gpio{.number = 14}, .use = "UART TXD (log)"},
    ReservedPin{.pin = Gpio{.number = 15}, .use = "UART RXD"},
};

inline constexpr std::array kSpi0Pins{kSpi0Ce1, kSpi0Ce0, kSpi0Miso, kSpi0Mosi, kSpi0Sclk};

enum class HardwareError : std::uint8_t {
    None,
    PinOutOfRange,            // a GPIO above 27
    RelayNotPullDown,         // the relay outside BCM GPIO 9..27
    CodecZeroPin,             // a pin the Codec Zero uses
    UartPin,                  // a pin of the log UART
    Spi0Overlap,              // a pin of SPI0 while the bus is declared
    PinUsedTwice,             // two users of one pin
    ChipSelectNotSpi0,        // an MCP3008 or SPI display chip select other than GPIO 7 or 8
    ControlIdEmpty,           // a control without an id
    ControlIdUsedTwice,       // two controls with one id
    ControlBinding,           // pins or channel do not fit the control type
    PotentiometerWithoutAdc,  // a potentiometer, but no MCP3008
    AdcChannelOutOfRange,     // an MCP3008 channel above 7
    AdcChannelUsedTwice,      // two potentiometers on one channel
    ControlRange,             // minimum >= maximum, step < 0, or the default outside
    DisplayBinding,           // a chip select on an I2C display
    DisplayFrameRate,         // 0 or above 30 fps
};

struct PinUse {
    PinUser user = PinUser::None;
    std::uint8_t index = 0;  // the control's position, for PinUser::Control
};

struct HardwareCheck {
    HardwareError error = HardwareError::None;
    std::uint8_t pin = 0;  // the GPIO, or the MCP3008 channel
    PinUse first;          // the earlier user: the Codec Zero, SPI0, a control, ...
    PinUse second;         // the user that is rejected

    [[nodiscard]] constexpr bool Ok() const noexcept { return error == HardwareError::None; }
};

namespace detail {

struct PinClaim {
    Gpio pin;
    PinUse use;
};

// Every pin claim of a declaration: reserved pins, the effect's pins, the
// controls' pins and the bus devices' pins.
inline constexpr std::size_t kMaxPinClaims =
    kCodecZeroPins.size() + kUartPins.size() + kSpi0Pins.size() + 3 + (2 * kMaxControls) + 4;

class PinClaims {
public:
    constexpr void Add(Gpio pin, PinUse use) {
        m_Claims.at(m_Count) = PinClaim{.pin = pin, .use = use};
        ++m_Count;
    }
    [[nodiscard]] constexpr std::span<const PinClaim> Items() const {
        return std::span{m_Claims}.first(m_Count);
    }

private:
    std::array<PinClaim, kMaxPinClaims> m_Claims{};
    std::size_t m_Count = 0;
};

[[nodiscard]] constexpr HardwareCheck Fail(HardwareError error, std::uint8_t pin, PinUse first,
                                           PinUse second) {
    return HardwareCheck{.error = error, .pin = pin, .first = first, .second = second};
}

[[nodiscard]] constexpr HardwareCheck FailControl(HardwareError error, std::size_t index,
                                                  std::uint8_t pin = 0) {
    return Fail(error, pin, PinUse{},
                PinUse{.user = PinUser::Control, .index = static_cast<std::uint8_t>(index)});
}

[[nodiscard]] constexpr bool UsesSpi0(const Hardware& hardware) {
    return hardware.adc.has_value() ||
           (hardware.display.has_value() && hardware.display->bus == DisplayBus::Spi);
}

[[nodiscard]] constexpr bool IsDeviceChipSelect(const Hardware& hardware, Gpio pin) {
    const bool adc = hardware.adc.has_value() && hardware.adc->chipSelect == pin;
    const bool display = hardware.display.has_value() && hardware.display->chipSelect == pin;
    return adc || display;
}

[[nodiscard]] constexpr PinClaims CollectPinClaims(const Hardware& hardware) {
    PinClaims claims;
    for (const ReservedPin& reserved : kCodecZeroPins) {
        claims.Add(reserved.pin, PinUse{.user = PinUser::CodecZero});
    }
    for (const ReservedPin& reserved : kUartPins) {
        claims.Add(reserved.pin, PinUse{.user = PinUser::Uart});
    }
    if (UsesSpi0(hardware)) {
        // A chip select claims its own pin below.
        for (const Gpio pin : kSpi0Pins) {
            if (!IsDeviceChipSelect(hardware, pin)) {
                claims.Add(pin, PinUse{.user = PinUser::Spi0Bus});
            }
        }
    }
    claims.Add(hardware.relay, PinUse{.user = PinUser::Relay});
    claims.Add(hardware.footswitch, PinUse{.user = PinUser::Footswitch});
    if (hardware.statusLed) {
        claims.Add(*hardware.statusLed, PinUse{.user = PinUser::StatusLed});
    }
    std::uint8_t index = 0;
    for (const Control& control : hardware.controls.Items()) {
        const PinUse use{.user = PinUser::Control, .index = index};
        if (control.pinA) {
            claims.Add(*control.pinA, use);
        }
        if (control.pinB) {
            claims.Add(*control.pinB, use);
        }
        ++index;
    }
    if (hardware.adc) {
        claims.Add(hardware.adc->chipSelect, PinUse{.user = PinUser::Mcp3008ChipSelect});
    }
    if (hardware.display) {
        if (hardware.display->chipSelect) {
            claims.Add(*hardware.display->chipSelect, PinUse{.user = PinUser::DisplayChipSelect});
        }
        if (hardware.display->dataCommand) {
            claims.Add(*hardware.display->dataCommand, PinUse{.user = PinUser::DisplayDataCommand});
        }
        if (hardware.display->reset) {
            claims.Add(*hardware.display->reset, PinUse{.user = PinUser::DisplayReset});
        }
    }
    return claims;
}

[[nodiscard]] constexpr HardwareError ConflictWith(PinUser first) {
    switch (first) {
        case PinUser::CodecZero:
            return HardwareError::CodecZeroPin;
        case PinUser::Uart:
            return HardwareError::UartPin;
        case PinUser::Spi0Bus:
            return HardwareError::Spi0Overlap;
        default:
            return HardwareError::PinUsedTwice;
    }
}

[[nodiscard]] constexpr HardwareCheck CheckPins(const Hardware& hardware) {
    const PinClaims claims = CollectPinClaims(hardware);
    const std::span<const PinClaim> items = claims.Items();
    for (std::size_t later = 0; later < items.size(); ++later) {
        const PinClaim& claim = items.subspan(later, 1).front();
        if (claim.pin.number > kLastGpio) {
            return Fail(HardwareError::PinOutOfRange, claim.pin.number, PinUse{}, claim.use);
        }
        for (const PinClaim& earlier : items.first(later)) {
            if (earlier.pin == claim.pin) {
                return Fail(ConflictWith(earlier.use.user), claim.pin.number, earlier.use,
                            claim.use);
            }
        }
    }
    return HardwareCheck{};
}

[[nodiscard]] constexpr bool HasBinding(const Control& control) {
    const bool pinA = control.pinA.has_value();
    const bool pinB = control.pinB.has_value();
    const bool channel = control.adcChannel.has_value();
    switch (control.type) {
        case ControlType::Switch:
            return pinA && !pinB && !channel;
        case ControlType::Encoder:
            return pinA && pinB && !channel;
        case ControlType::Potentiometer:
            return !pinA && !pinB && channel;
    }
    return false;
}

[[nodiscard]] constexpr bool HasValidRange(const Control& control) {
    const ValueRange& range = control.range;
    return range.minimum < range.maximum && range.step >= 0.0F &&
           control.defaultValue >= range.minimum && control.defaultValue <= range.maximum;
}

[[nodiscard]] constexpr HardwareCheck CheckControls(const Hardware& hardware) {
    const std::span<const Control> controls = hardware.controls.Items();
    for (std::size_t index = 0; index < controls.size(); ++index) {
        const Control& control = controls.subspan(index, 1).front();
        if (control.id.empty()) {
            return FailControl(HardwareError::ControlIdEmpty, index);
        }
        std::size_t earlierIndex = 0;
        for (const Control& earlier : controls.first(index)) {
            if (earlier.id == control.id) {
                return Fail(
                    HardwareError::ControlIdUsedTwice, 0,
                    PinUse{.user = PinUser::Control,
                           .index = static_cast<std::uint8_t>(earlierIndex)},
                    PinUse{.user = PinUser::Control, .index = static_cast<std::uint8_t>(index)});
            }
            ++earlierIndex;
        }
        if (!HasBinding(control)) {
            return FailControl(HardwareError::ControlBinding, index);
        }
        if (!HasValidRange(control)) {
            return FailControl(HardwareError::ControlRange, index);
        }
        if (control.type != ControlType::Potentiometer) {
            continue;
        }
        const std::uint8_t channel = *control.adcChannel;
        if (!hardware.adc) {
            return FailControl(HardwareError::PotentiometerWithoutAdc, index, channel);
        }
        if (channel >= kMcp3008Channels) {
            return FailControl(HardwareError::AdcChannelOutOfRange, index, channel);
        }
        earlierIndex = 0;
        for (const Control& earlier : controls.first(index)) {
            if (earlier.adcChannel == control.adcChannel) {
                return Fail(
                    HardwareError::AdcChannelUsedTwice, channel,
                    PinUse{.user = PinUser::Control,
                           .index = static_cast<std::uint8_t>(earlierIndex)},
                    PinUse{.user = PinUser::Control, .index = static_cast<std::uint8_t>(index)});
            }
            ++earlierIndex;
        }
    }
    return HardwareCheck{};
}

[[nodiscard]] constexpr HardwareCheck CheckBuses(const Hardware& hardware) {
    if (hardware.adc && !IsSpi0ChipSelect(hardware.adc->chipSelect)) {
        return Fail(HardwareError::ChipSelectNotSpi0, hardware.adc->chipSelect.number, PinUse{},
                    PinUse{.user = PinUser::Mcp3008ChipSelect});
    }
    if (!hardware.display) {
        return HardwareCheck{};
    }
    const DisplayConfig& display = *hardware.display;
    if (display.bus == DisplayBus::Spi &&
        (!display.chipSelect || !IsSpi0ChipSelect(*display.chipSelect))) {
        return Fail(HardwareError::ChipSelectNotSpi0, display.chipSelect.value_or(Gpio{}).number,
                    PinUse{}, PinUse{.user = PinUser::DisplayChipSelect});
    }
    if (display.bus == DisplayBus::I2c && display.chipSelect) {
        return Fail(HardwareError::DisplayBinding, display.chipSelect->number, PinUse{},
                    PinUse{.user = PinUser::DisplayChipSelect});
    }
    if (display.maxFps == 0 || display.maxFps > kMaxDisplayFps) {
        return Fail(HardwareError::DisplayFrameRate, 0, PinUse{}, PinUse{});
    }
    return HardwareCheck{};
}

}  // namespace detail

// The first problem of a declaration, or Ok().
[[nodiscard]] consteval HardwareCheck ValidateHardware(const Hardware& hardware) {
    if (!IsRelayGpio(hardware.relay)) {
        return detail::Fail(HardwareError::RelayNotPullDown, hardware.relay.number, PinUse{},
                            PinUse{.user = PinUser::Relay});
    }
    if (const HardwareCheck buses = detail::CheckBuses(hardware); !buses.Ok()) {
        return buses;
    }
    if (const HardwareCheck controls = detail::CheckControls(hardware); !controls.Ok()) {
        return controls;
    }
    return detail::CheckPins(hardware);
}

}  // namespace pedal
