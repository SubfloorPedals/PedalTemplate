/*
 *  test_hardware.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/hardware_check.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace {

using pedal::ControlIndex;
using pedal::DisplayBus;
using pedal::DisplayConfig;
using pedal::EncoderControl;
using pedal::Gpio;
using pedal::Hardware;
using pedal::HardwareCheck;
using pedal::HardwareError;
using pedal::kCodecZeroPins;
using pedal::PinUse;
using pedal::PinUser;
using pedal::PotentiometerControl;
using pedal::SwitchControl;
using pedal::ValidateHardware;
using pedal::ValueRange;

// The passthrough effect's default pins.
constexpr Gpio kRelay{.number = 17};
constexpr Gpio kFootswitch{.number = 5};
constexpr Gpio kLed{.number = 22};
// Free on the Codec Zero, outside SPI0.
constexpr Gpio kFree4{.number = 4};
constexpr Gpio kFree6{.number = 6};
constexpr Gpio kFree12{.number = 12};
constexpr Gpio kFree25{.number = 25};
constexpr Gpio kFree26{.number = 26};
// Taken.
constexpr Gpio kI2sFrameClock{.number = 19};
constexpr Gpio kCodecButton{.number = 27};
constexpr Gpio kUartTx{.number = 14};
constexpr Gpio kAboveHeader{.number = 28};

constexpr std::uint8_t kChannel1 = 1;
constexpr std::uint8_t kChannel2 = 2;
constexpr std::uint8_t kChannel3 = 3;
constexpr std::uint8_t kChannelBeyond = pedal::kMcp3008Channels;

constexpr ValueRange kPercent{.minimum = 0.0F, .maximum = 100.0F, .step = 1.0F};
constexpr float kHalfway = 50.0F;
constexpr float kAbovePercent = 101.0F;

constexpr Hardware Minimal() {
    return Hardware{.relay = kRelay,
                    .footswitch = kFootswitch,
                    .statusLed = {},
                    .controls = {},
                    .adc = {},
                    .display = {}};
}

constexpr DisplayConfig Display(DisplayBus bus, std::optional<Gpio> chipSelect,
                                std::uint8_t maxFps = pedal::kMaxDisplayFps) {
    return DisplayConfig{.model = pedal::DisplayModel::Ssd1306,
                         .width = pedal::kSsd1306Width,
                         .height = pedal::kSsd1306Height,
                         .bus = bus,
                         .i2cAddress = pedal::kDefaultDisplayI2cAddress,
                         .chipSelect = chipSelect,
                         .dataCommand = {},
                         .reset = {},
                         .maxFps = maxFps};
}

// One control of each type.
constexpr Hardware kValid{
    .relay = kRelay,
    .footswitch = kFootswitch,
    .statusLed = kLed,
    .controls = {SwitchControl("boost", "Boost", kFree4),
                 EncoderControl("gain", "Gain", kFree6, kFree12, kPercent, kHalfway),
                 PotentiometerControl("tone", "Tone", kChannel3, kPercent, kHalfway)},
    .adc = pedal::Mcp3008Bus{},
    .display = {},
};

constexpr PinUse User(PinUser user, std::uint8_t index = 0) {
    return PinUse{.user = user, .index = index};
}

constexpr bool Same(PinUse left, PinUse right) {
    return left.user == right.user && left.index == right.index;
}

constexpr bool Is(const HardwareCheck& check, HardwareError error, std::uint8_t pin, PinUse first,
                  PinUse second) {
    return check.error == error && check.pin == pin && Same(check.first, first) &&
           Same(check.second, second);
}

constexpr Hardware WithControls(pedal::ControlList controls) {
    Hardware hardware = Minimal();
    hardware.adc = pedal::Mcp3008Bus{};
    hardware.controls = controls;
    return hardware;
}

}  // namespace

TEST_CASE("valid declarations pass") {
    static_assert(ValidateHardware(kValid).Ok());
    static_assert(ValidateHardware(Minimal()).Ok());
    constexpr Hardware kSpiDisplay = [] {
        Hardware hardware = Minimal();
        DisplayConfig display = Display(DisplayBus::Spi, pedal::kSpi0Ce1);
        display.dataCommand = kFree25;
        display.reset = kFree26;
        hardware.display = display;
        return hardware;
    }();
    static_assert(ValidateHardware(kSpiDisplay).Ok());
    CHECK(kValid.controls.Size() == 3);
}

TEST_CASE("the relay must be on GPIO 9 to 27") {
    constexpr Hardware kRelayOnPullUp = [] {
        Hardware hardware = Minimal();
        hardware.relay = kFree4;  // effect-api spec scenario: GPIO 4 resets to pull-up
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kRelayOnPullUp), HardwareError::RelayNotPullDown,
                     kFree4.number, PinUse{}, User(PinUser::Relay)));
}

TEST_CASE("a pin used twice names the pin and both users") {
    constexpr Hardware kFootswitchOnRelay = [] {
        Hardware hardware = Minimal();
        hardware.footswitch = hardware.relay;
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kFootswitchOnRelay), HardwareError::PinUsedTwice,
                     kRelay.number, User(PinUser::Relay), User(PinUser::Footswitch)));

    constexpr Hardware kEncoderOnLed = [] {
        Hardware hardware = Minimal();
        hardware.statusLed = kLed;
        hardware.controls = {SwitchControl("a", "A", kFree4),
                             EncoderControl("b", "B", kFree6, kLed, kPercent, kHalfway)};
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kEncoderOnLed), HardwareError::PinUsedTwice, kLed.number,
                     User(PinUser::StatusLed), User(PinUser::Control, 1)));
}

TEST_CASE("Codec Zero and UART pins are taken") {
    constexpr Hardware kOnI2s = [] {
        Hardware hardware = Minimal();
        hardware.controls = {SwitchControl("s", "S", kI2sFrameClock)};
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kOnI2s), HardwareError::CodecZeroPin, kI2sFrameClock.number,
                     User(PinUser::CodecZero), User(PinUser::Control, 0)));

    constexpr Hardware kRelayOnButton = [] {
        Hardware hardware = Minimal();
        hardware.relay = kCodecButton;  // in 9..27, but the Codec Zero's push button
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kRelayOnButton), HardwareError::CodecZeroPin,
                     kCodecButton.number, User(PinUser::CodecZero), User(PinUser::Relay)));

    constexpr Hardware kLedOnUart = [] {
        Hardware hardware = Minimal();
        hardware.statusLed = kUartTx;
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kLedOnUart), HardwareError::UartPin, kUartTx.number,
                     User(PinUser::Uart), User(PinUser::StatusLed)));
}

TEST_CASE("the Codec Zero pin table matches docs/dev/codec-zero.md") {
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-magic-numbers): the documented table
    constexpr std::array<std::uint8_t, 11> kDocumented{0, 1, 2, 3, 18, 19, 20, 21, 23, 24, 27};
    std::array<std::uint8_t, kCodecZeroPins.size()> pins{};
    std::ranges::transform(kCodecZeroPins, pins.begin(),
                           [](const pedal::ReservedPin& reserved) { return reserved.pin.number; });
    CHECK(pins == kDocumented);
}

TEST_CASE("SPI0 belongs to the bus while an MCP3008 or SPI display is declared") {
    constexpr Hardware kSwitchOnMosi = [] {
        Hardware hardware = Minimal();
        hardware.controls = {SwitchControl("s", "S", pedal::kSpi0Mosi)};
        return hardware;
    }();
    static_assert(ValidateHardware(kSwitchOnMosi).Ok());  // no SPI device: a free pin

    constexpr Hardware kWithAdc = [=] {
        Hardware hardware = kSwitchOnMosi;
        hardware.adc = pedal::Mcp3008Bus{};
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kWithAdc), HardwareError::Spi0Overlap,
                     pedal::kSpi0Mosi.number, User(PinUser::Spi0Bus), User(PinUser::Control, 0)));

    // CE1 is the bus's too, even with the MCP3008 on CE0.
    constexpr Hardware kLedOnCe1 = [] {
        Hardware hardware = Minimal();
        hardware.adc = pedal::Mcp3008Bus{};
        hardware.statusLed = pedal::kSpi0Ce1;
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kLedOnCe1), HardwareError::Spi0Overlap,
                     pedal::kSpi0Ce1.number, User(PinUser::Spi0Bus), User(PinUser::StatusLed)));

    // The relay range includes MISO.
    constexpr Hardware kRelayOnMiso = [] {
        Hardware hardware = Minimal();
        hardware.adc = pedal::Mcp3008Bus{};
        hardware.relay = pedal::kSpi0Miso;
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kRelayOnMiso), HardwareError::Spi0Overlap,
                     pedal::kSpi0Miso.number, User(PinUser::Spi0Bus), User(PinUser::Relay)));

    constexpr Hardware kSharedChipSelect = [] {
        Hardware hardware = Minimal();
        hardware.adc = pedal::Mcp3008Bus{};
        hardware.display = Display(DisplayBus::Spi, pedal::kSpi0Ce0);
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kSharedChipSelect), HardwareError::PinUsedTwice,
                     pedal::kSpi0Ce0.number, User(PinUser::Mcp3008ChipSelect),
                     User(PinUser::DisplayChipSelect)));
}

TEST_CASE("chip selects, display settings and the header's range") {
    constexpr Hardware kAdcOffSpi0 = [] {
        Hardware hardware = Minimal();
        hardware.adc =
            pedal::Mcp3008Bus{.chipSelect = kFree4, .clockHz = pedal::kMcp3008DefaultClockHz};
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kAdcOffSpi0), HardwareError::ChipSelectNotSpi0, kFree4.number,
                     PinUse{}, User(PinUser::Mcp3008ChipSelect)));

    constexpr Hardware kSpiDisplayWithoutChipSelect = [] {
        Hardware hardware = Minimal();
        hardware.display = Display(DisplayBus::Spi, std::nullopt);
        return hardware;
    }();
    static_assert(ValidateHardware(kSpiDisplayWithoutChipSelect).error ==
                  HardwareError::ChipSelectNotSpi0);

    constexpr Hardware kI2cDisplayWithChipSelect = [] {
        Hardware hardware = Minimal();
        hardware.display = Display(DisplayBus::I2c, pedal::kSpi0Ce0);
        return hardware;
    }();
    static_assert(ValidateHardware(kI2cDisplayWithChipSelect).error ==
                  HardwareError::DisplayBinding);

    constexpr Hardware kFastDisplay = [] {
        Hardware hardware = Minimal();
        hardware.display = Display(DisplayBus::I2c, std::nullopt, pedal::kMaxDisplayFps + 1);
        return hardware;
    }();
    static_assert(ValidateHardware(kFastDisplay).error == HardwareError::DisplayFrameRate);

    constexpr Hardware kPinAboveHeader = [] {
        Hardware hardware = Minimal();
        hardware.statusLed = kAboveHeader;
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kPinAboveHeader), HardwareError::PinOutOfRange,
                     kAboveHeader.number, PinUse{}, User(PinUser::StatusLed)));
}

TEST_CASE("the framework drives an SSD1306 on I2C at 128x64 or 128x32") {
    constexpr DisplayConfig kDefault{};
    static_assert(pedal::DisplayDriverAvailable(kDefault));

    constexpr DisplayConfig kHalfHeight = [] {
        DisplayConfig display;
        display.height = pedal::kSsd1306Height / 2;
        return display;
    }();
    static_assert(pedal::DisplayDriverAvailable(kHalfHeight));

    constexpr DisplayConfig kOddHeight = [] {
        DisplayConfig display;
        display.height = pedal::kSsd1306Height - 1;
        return display;
    }();
    static_assert(!pedal::DisplayDriverAvailable(kOddHeight));

    constexpr DisplayConfig kWide = [] {
        DisplayConfig display;
        display.width = pedal::kSsd1306Width * 2;
        return display;
    }();
    static_assert(!pedal::DisplayDriverAvailable(kWide));

    static_assert(!pedal::DisplayDriverAvailable(Display(DisplayBus::Spi, pedal::kSpi0Ce1)));

    // Only an I2C display shares the codec's bus (and switches it to fast mode).
    static_assert(!pedal::UsesI2cDisplay(Minimal()));
    constexpr Hardware kI2cDisplay = [] {
        Hardware hardware = Minimal();
        hardware.display = DisplayConfig{};
        return hardware;
    }();
    static_assert(pedal::UsesI2cDisplay(kI2cDisplay));
    constexpr Hardware kSpiDisplay = [] {
        Hardware hardware = Minimal();
        hardware.display = Display(DisplayBus::Spi, pedal::kSpi0Ce1);
        return hardware;
    }();
    static_assert(!pedal::UsesI2cDisplay(kSpiDisplay));
}

TEST_CASE("controls need an id, a fitting binding and a valid range") {
    static_assert(ValidateHardware(WithControls({SwitchControl("", "No id", kFree4)})).error ==
                  HardwareError::ControlIdEmpty);
    static_assert(Is(ValidateHardware(WithControls(
                         {SwitchControl("x", "A", kFree4), SwitchControl("x", "B", kFree6)})),
                     HardwareError::ControlIdUsedTwice, 0, User(PinUser::Control, 0),
                     User(PinUser::Control, 1)));

    constexpr pedal::Control kEncoderWithoutB = [] {
        pedal::Control control = EncoderControl("e", "E", kFree4, kFree6, kPercent, kHalfway);
        control.pinB.reset();
        return control;
    }();
    static_assert(ValidateHardware(WithControls({kEncoderWithoutB})).error ==
                  HardwareError::ControlBinding);

    static_assert(ValidateHardware(WithControls({EncoderControl("e", "E", kFree4, kFree6, kPercent,
                                                                kAbovePercent)}))
                      .error == HardwareError::ControlRange);
    constexpr ValueRange kEmpty{.minimum = 1.0F, .maximum = 1.0F, .step = 0.0F};
    static_assert(
        ValidateHardware(WithControls({PotentiometerControl("p", "P", kChannel1, kEmpty, 1.0F)}))
            .error == HardwareError::ControlRange);
    constexpr ValueRange kNegativeStep{.minimum = 0.0F, .maximum = 1.0F, .step = -1.0F};
    static_assert(ValidateHardware(WithControls({PotentiometerControl("p", "P", kChannel1,
                                                                      kNegativeStep, 0.0F)}))
                      .error == HardwareError::ControlRange);

    static_assert(Is(
        ValidateHardware(
            WithControls({PotentiometerControl("p", "P", kChannelBeyond, kPercent, 0.0F)})),
        HardwareError::AdcChannelOutOfRange, kChannelBeyond, PinUse{}, User(PinUser::Control, 0)));
    static_assert(Is(
        ValidateHardware(WithControls({PotentiometerControl("p", "P", kChannel2, kPercent, 0.0F),
                                       PotentiometerControl("q", "Q", kChannel2, kPercent, 0.0F)})),
        HardwareError::AdcChannelUsedTwice, kChannel2, User(PinUser::Control, 0),
        User(PinUser::Control, 1)));

    constexpr Hardware kPotWithoutAdc = [] {
        Hardware hardware = Minimal();
        hardware.controls = {PotentiometerControl("p", "P", kChannel1, kPercent, 0.0F)};
        return hardware;
    }();
    static_assert(Is(ValidateHardware(kPotWithoutAdc), HardwareError::PotentiometerWithoutAdc,
                     kChannel1, PinUse{}, User(PinUser::Control, 0)));
}

TEST_CASE("ControlIndex finds a control by its id") {
    static_assert(ControlIndex(kValid, "boost") == 0);
    static_assert(ControlIndex(kValid, "tone") == 2);
    constexpr pedal::ControlList kFull{
        SwitchControl("c0", "", Gpio{}), SwitchControl("c1", "", Gpio{}),
        SwitchControl("c2", "", Gpio{}), SwitchControl("c3", "", Gpio{}),
        SwitchControl("c4", "", Gpio{}), SwitchControl("c5", "", Gpio{}),
        SwitchControl("c6", "", Gpio{}), SwitchControl("c7", "", Gpio{}),
        SwitchControl("c8", "", Gpio{}), SwitchControl("c9", "", Gpio{}),
        SwitchControl("ca", "", Gpio{}), SwitchControl("cb", "", Gpio{}),
        SwitchControl("cc", "", Gpio{}), SwitchControl("cd", "", Gpio{}),
        SwitchControl("ce", "", Gpio{}), SwitchControl("cf", "", Gpio{})};
    static_assert(kFull.Size() == pedal::kMaxControls);
    CHECK(kFull.Items().back().id == "cf");
}
