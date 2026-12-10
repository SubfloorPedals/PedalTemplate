/*
 *  hardware.h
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

// An effect's compile-time hardware declaration (design D8, effect-api spec):
// every effect declares `static constexpr pedal::Hardware kHardware{...}`.
// The framework reads it without constructing the effect, so the relay pin is
// driven low as the first startup step, and PEDAL_REGISTER_EFFECT checks it at
// compile time (hardware_check.h).
//
//   static constexpr pedal::Hardware kHardware{
//       .relay = pedal::Gpio{17},
//       .footswitch = pedal::Gpio{5},
//       .statusLed = pedal::Gpio{22},
//       .controls = {pedal::EncoderControl("gain", "Gain", pedal::Gpio{6}, pedal::Gpio{12},
//                                          {.minimum = 0, .maximum = 100, .step = 1}, 50)},
//   };
//
// Freestanding, no allocation.

#pragma once

#include <pedal/value_range.h>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace pedal {

// A BCM GPIO number (0..27 on the 40-pin header).
struct Gpio {
    std::uint8_t number = 0;

    friend constexpr bool operator==(Gpio, Gpio) = default;
};

inline constexpr std::uint8_t kLastGpio = 27;

// The relay pin must reset to pull-down, so the relay stays unpowered until
// the framework drives it (true-bypass spec): BCM GPIO 9 to 27.
inline constexpr std::uint8_t kFirstRelayGpio = 9;
inline constexpr std::uint8_t kLastRelayGpio = 27;

[[nodiscard]] constexpr bool IsRelayGpio(Gpio gpio) noexcept {
    return gpio.number >= kFirstRelayGpio && gpio.number <= kLastRelayGpio;
}

// SPI0, used by the MCP3008 and by an SPI display (Circle's SPI0 master).
inline constexpr Gpio kSpi0Ce1{.number = 7};
inline constexpr Gpio kSpi0Ce0{.number = 8};
inline constexpr Gpio kSpi0Miso{.number = 9};
inline constexpr Gpio kSpi0Mosi{.number = 10};
inline constexpr Gpio kSpi0Sclk{.number = 11};

[[nodiscard]] constexpr bool IsSpi0ChipSelect(Gpio gpio) noexcept {
    return gpio == kSpi0Ce0 || gpio == kSpi0Ce1;
}

// --- Controls ------------------------------------------------------------------

enum class ControlType : std::uint8_t {
    Switch,         // a GPIO contact to ground: value 0 or 1 (SwitchMode)
    Encoder,        // a rotary encoder on two GPIO contacts
    Potentiometer,  // a potentiometer on an MCP3008 channel
};

// How a switch contact gives its value.
enum class SwitchMode : std::uint8_t {
    Toggle,  // a momentary push button: each press flips 0 and 1; restored at power-on
    Level,   // a latching switch: 1 while closed; the contact decides, also at power-on
};

inline constexpr std::uint8_t kMcp3008Channels = 8;
inline constexpr std::uint8_t kFullStepTransitions = 4;  // EC11 and similar

// One physical control (effect-api spec, "Control declarations"). Build it
// with SwitchControl, EncoderControl or PotentiometerControl. The bypass
// footswitch is not a control.
struct Control {
    std::string_view id;    // stable key in the settings and on the USB link
    std::string_view name;  // display name
    ControlType type = ControlType::Switch;
    SwitchMode switchMode = SwitchMode::Toggle;  // switch only
    std::optional<Gpio> pinA;                    // switch contact, or encoder contact A
    std::optional<Gpio> pinB;                    // encoder contact B
    std::optional<std::uint8_t> adcChannel;      // potentiometer: MCP3008 channel 0..7
    ValueRange range{.minimum = 0.0F, .maximum = 1.0F, .step = 1.0F};
    float defaultValue = 0.0F;
    std::uint8_t transitionsPerDetent = kFullStepTransitions;  // encoder: 4 full step, 2 half step
};

[[nodiscard]] constexpr Control SwitchControl(std::string_view id, std::string_view name, Gpio pin,
                                              SwitchMode mode = SwitchMode::Toggle,
                                              bool onByDefault = false) {
    Control control{};
    control.id = id;
    control.name = name;
    control.type = ControlType::Switch;
    control.switchMode = mode;
    control.pinA = pin;
    control.defaultValue = onByDefault ? 1.0F : 0.0F;
    return control;
}

[[nodiscard]] constexpr Control EncoderControl(
    std::string_view id, std::string_view name, Gpio pinA, Gpio pinB, ValueRange range,
    float defaultValue, std::uint8_t transitionsPerDetent = kFullStepTransitions) {
    Control control{};
    control.id = id;
    control.name = name;
    control.type = ControlType::Encoder;
    control.pinA = pinA;
    control.pinB = pinB;
    control.range = range;
    control.defaultValue = defaultValue;
    control.transitionsPerDetent = transitionsPerDetent;
    return control;
}

[[nodiscard]] constexpr Control PotentiometerControl(std::string_view id, std::string_view name,
                                                     std::uint8_t adcChannel, ValueRange range,
                                                     float defaultValue) {
    Control control{};
    control.id = id;
    control.name = name;
    control.type = ControlType::Potentiometer;
    control.adcChannel = adcChannel;
    control.range = range;
    control.defaultValue = defaultValue;
    return control;
}

inline constexpr std::size_t kMaxControls = 16;

// Up to kMaxControls controls, written as a braced list in kHardware:
// `.controls = {SwitchControl(...), EncoderControl(...)}`. A control's
// position is its index in ControlValues (see ControlIndex).
class ControlList {
public:
    constexpr ControlList() = default;

    template <std::same_as<Control>... TControls>
        requires(sizeof...(TControls) <= kMaxControls)
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor): implicit, for the braced list
    constexpr ControlList(TControls... controls) noexcept
        : m_Items{controls...}, m_Count{sizeof...(TControls)} {}

    [[nodiscard]] constexpr std::span<const Control> Items() const noexcept {
        return std::span{m_Items}.first(m_Count);
    }
    [[nodiscard]] constexpr std::size_t Size() const noexcept { return m_Count; }

private:
    std::array<Control, kMaxControls> m_Items{};
    std::size_t m_Count = 0;
};

// --- Buses -----------------------------------------------------------------------

inline constexpr std::uint32_t kMcp3008DefaultClockHz = 1'000'000;  // 1.35 MHz max at 3.3 V

// An MCP3008 (10 bit, 8 channels) on SPI0, needed for potentiometers.
struct Mcp3008Bus {
    Gpio chipSelect = kSpi0Ce0;  // CE0 (GPIO 8) or CE1 (GPIO 7)
    std::uint32_t clockHz = kMcp3008DefaultClockHz;
};

enum class DisplayBus : std::uint8_t {
    I2c,  // I2C1 (GPIO 2/3), shared with the DA7212
    Spi,  // SPI0
};

inline constexpr std::uint8_t kMaxDisplayFps = 30;
inline constexpr std::uint8_t kDefaultDisplayI2cAddress = 0x3C;

// Display models the framework drives (display-support spec "Optional
// display service"; Circle's addon/display drivers).
enum class DisplayModel : std::uint8_t {
    Ssd1306,  // 128x32 or 128x64, 1 bit per pixel, on I2C (CSSD1306Display)
};

inline constexpr std::uint16_t kSsd1306Width = 128;
inline constexpr std::uint16_t kSsd1306Height = 64;  // or 32

// An optional display (display-support spec): model, size, bus and pins.
// The default is an SSD1306 of 128x64 pixels at I2C address 0x3C.
struct DisplayConfig {
    DisplayModel model = DisplayModel::Ssd1306;
    std::uint16_t width = kSsd1306Width;
    std::uint16_t height = kSsd1306Height;
    DisplayBus bus = DisplayBus::I2c;
    std::uint8_t i2cAddress = kDefaultDisplayI2cAddress;  // I2C only
    std::optional<Gpio> chipSelect;                       // SPI only: CE0 (8) or CE1 (7)
    std::optional<Gpio> dataCommand;
    std::optional<Gpio> reset;
    std::uint8_t maxFps = kMaxDisplayFps;  // render rate the effect asks for, 1..30
};

// --- Hardware --------------------------------------------------------------------

struct Hardware {
    Gpio relay;       // drives the relay transistor; high = engaged (BCM 9..27)
    Gpio footswitch;  // momentary switch to ground
    std::optional<Gpio> statusLed;
    ControlList controls;
    std::optional<Mcp3008Bus> adc;         // needed for potentiometers
    std::optional<DisplayConfig> display;  // default: none
};

// True when the framework has a driver for `display` (model, bus and size).
[[nodiscard]] constexpr bool DisplayDriverAvailable(const DisplayConfig& display) noexcept {
    switch (display.model) {
        case DisplayModel::Ssd1306:
            return display.bus == DisplayBus::I2c && display.width == kSsd1306Width &&
                   (display.height == kSsd1306Height || display.height == kSsd1306Height / 2);
    }
    return false;
}

// True when a display shares I2C1 with the DA7212; the bus then runs in fast
// mode (400 kHz), so a display band takes about 3.5 ms of bus time.
[[nodiscard]] constexpr bool UsesI2cDisplay(const Hardware& hardware) noexcept {
    return hardware.display.has_value() && hardware.display->bus == DisplayBus::I2c;
}

namespace detail {
// Not constexpr: reaching it in a constant evaluation fails the build.
void UnknownControlId();
}  // namespace detail

// The index of the control with this id, for ControlValues. An id the
// declaration does not have fails the build:
//   static constexpr std::size_t kGain = pedal::ControlIndex(kHardware, "gain");
[[nodiscard]] consteval std::size_t ControlIndex(const Hardware& hardware, std::string_view id) {
    std::size_t index = 0;
    for (const Control& control : hardware.controls.Items()) {
        if (control.id == id) {
            return index;
        }
        ++index;
    }
    detail::UnknownControlId();
    return kMaxControls;
}

}  // namespace pedal
