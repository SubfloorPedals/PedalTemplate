/*
 *  test_da7212.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/da7212.h>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>

namespace {

using pedal::da7212::ComputePll;
using pedal::da7212::PllDivider;
using pedal::da7212::PllInputDivider;

constexpr std::uint32_t kSysClk48k = 12'288'000;
constexpr std::uint32_t kSysClk44k1 = 11'289'600;

struct TableRow {
    std::uint32_t mclkHz;
    std::uint32_t sysClkHz;
    std::uint8_t fracTop;
    std::uint8_t fracBot;
    std::uint8_t integer;
};

// DA7212 datasheet rev 3.6, Table 36 "Example PLL configurations".
constexpr std::array kTable36{
    TableRow{.mclkHz = 13'000'000,
             .sysClkHz = kSysClk44k1,
             .fracTop = 0x19,
             .fracBot = 0x45,
             .integer = 0x1B},
    TableRow{.mclkHz = 13'000'000,
             .sysClkHz = kSysClk48k,
             .fracTop = 0x07,
             .fracBot = 0xEA,
             .integer = 0x1E},
    TableRow{.mclkHz = 15'000'000,
             .sysClkHz = kSysClk44k1,
             .fracTop = 0x02,
             .fracBot = 0xB4,
             .integer = 0x18},
    TableRow{.mclkHz = 15'000'000,
             .sysClkHz = kSysClk48k,
             .fracTop = 0x06,
             .fracBot = 0xDC,
             .integer = 0x1A},
    TableRow{.mclkHz = 19'200'000,
             .sysClkHz = kSysClk44k1,
             .fracTop = 0x1A,
             .fracBot = 0x1C,
             .integer = 0x12},
    TableRow{.mclkHz = 19'200'000,
             .sysClkHz = kSysClk48k,
             .fracTop = 0x0F,
             .fracBot = 0x5C,
             .integer = 0x14},
};

}  // namespace

TEST_CASE("PLL dividers reproduce the datasheet's example configurations") {
    for (const TableRow& row : kTable36) {
        CAPTURE(row.mclkHz);
        CAPTURE(row.sysClkHz);
        const auto pll = ComputePll(row.mclkHz, row.sysClkHz);
        REQUIRE(pll.has_value());
        CHECK(pll->inputDivider == PllInputDivider::Mclk10To20MHz);
        CHECK(pll->integer == row.integer);
        CHECK(pll->fracTop == row.fracTop);
        CHECK(pll->fracBot == row.fracBot);
    }
}

TEST_CASE("PLL divider for the datasheet's 12.288 MHz worked example is exactly 32") {
    constexpr auto kPll = ComputePll(kSysClk48k, kSysClk48k);
    static_assert(kPll.has_value());
    constexpr std::uint8_t kExpectedInteger = 32;  // 98.304 MHz * 4 / 12.288 MHz
    static_assert(kPll->integer == kExpectedInteger && kPll->fracTop == 0 && kPll->fracBot == 0);
    CHECK(kPll->inputDivider == PllInputDivider::Mclk10To20MHz);
}

TEST_CASE("PLL divider for the Codec Zero's 11.2896 MHz MCLK at 48 kHz") {
    constexpr auto kPll = ComputePll(pedal::da7212::kCodecZeroMclkHz, kSysClk48k);
    static_assert(kPll.has_value());
    CHECK(kPll->inputDivider == PllInputDivider::Mclk10To20MHz);
    CHECK(kPll->integer == 0x22);
    CHECK(kPll->fracTop == 0x1A);
    CHECK(kPll->fracBot == 0x8E);
}

TEST_CASE("PLL input divider follows the MCLK ranges of Table 35") {
    constexpr std::uint32_t kSysClk = kSysClk48k;
    CHECK(ComputePll(4'000'000, kSysClk)->inputDivider == PllInputDivider::Mclk2To10MHz);
    CHECK(ComputePll(24'576'000, kSysClk)->inputDivider == PllInputDivider::Mclk20To40MHz);
    CHECK(ComputePll(49'152'000, kSysClk)->inputDivider == PllInputDivider::Mclk40To80MHz);
}

TEST_CASE("PLL rejects MCLK frequencies outside 2 to 50 MHz") {
    CHECK_FALSE(ComputePll(1'999'999, kSysClk48k).has_value());
    CHECK_FALSE(ComputePll(50'000'001, kSysClk48k).has_value());
}

TEST_CASE("PLL_CTRL value combines enable, SRM and input divider") {
    using pedal::da7212::PllCtrlValue;
    using pedal::da7212::PllMode;
    // Table 36 lists 0x84 for normal PLL mode with a 10-20 MHz MCLK.
    CHECK(PllCtrlValue(PllMode::Normal, PllInputDivider::Mclk10To20MHz) == 0x84);
    CHECK(PllCtrlValue(PllMode::SampleRateMatching, PllInputDivider::Mclk10To20MHz) == 0xC4);
    CHECK(PllCtrlValue(PllMode::Bypass, PllInputDivider::Mclk10To20MHz) == 0x04);
}

TEST_CASE("reset-default signature lists registers with documented defaults") {
    // A few spot checks against the register descriptions in section 14.
    bool foundSr = false;
    bool foundPllCtrl = false;
    for (const auto& entry : pedal::da7212::kResetSignature) {
        if (entry.reg == pedal::da7212::Reg::Sr) {
            foundSr = true;
            CHECK(entry.value == 0x0A);  // 44.1 kHz
        }
        if (entry.reg == pedal::da7212::Reg::PllCtrl) {
            foundPllCtrl = true;
            CHECK(entry.value == 0x0C);  // PLL off, PLL_INDIV = 11
        }
    }
    CHECK(foundSr);
    CHECK(foundPllCtrl);
}
