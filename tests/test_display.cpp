/*
 *  test_display.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-10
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

// Included first to check that the headers are self-contained.
#include <pedal/display_frame.h>
#include <pedal/display_status.h>

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace {

using pedal::DisplayScreen;
using pedal::DisplayStatus;
using pedal::FramePacer;
using pedal::kBlack;
using pedal::MonoCanvas;
using pedal::Size;
using pedal::StatusIndication;
using pedal::UpdateProgress;
using std::chrono::microseconds;

constexpr Size kTall{.width = 128, .height = 64};
constexpr Size kShort{.width = 128, .height = 32};
constexpr Size kOddRows{.width = 16, .height = 20};
constexpr std::size_t kTallBytes = MonoCanvas::BufferSize(kTall);
constexpr std::uint32_t kImageSize = 1000;
constexpr std::uint32_t kHalfImage = 500;
constexpr unsigned kHalfPercent = 50;
constexpr unsigned kFullPercent = 100;
constexpr unsigned kTooFast = 100;
constexpr microseconds kFrame30{33333};
constexpr microseconds kStart{1000};
constexpr std::uint8_t kSomeBits = 0x18;
constexpr std::size_t kBandOneRow = 9;
constexpr std::size_t kLastRow = 63;
constexpr std::size_t kLastByte = 15;
constexpr std::size_t kOddLastRow = 19;

[[nodiscard]] int Lit(const pedal::Canvas& canvas) {
    int count = 0;
    const Size size = canvas.Dimensions();
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            count += canvas.Pixel({.x = x, .y = y}) == kBlack ? 0 : 1;
        }
    }
    return count;
}

struct Screen {
    explicit Screen(Size size) : canvas(bytes, size) {}

    std::array<std::uint8_t, kTallBytes> bytes{};
    MonoCanvas canvas;
};

[[nodiscard]] DisplayStatus Updating(std::uint32_t received, std::uint32_t size) {
    return DisplayStatus{.screen = DisplayScreen::Update, .received = received, .size = size};
}

}  // namespace

TEST_CASE("the display follows the status LED's indication") {
    const UpdateProgress progress{
        .slot = pedal::Slot::B, .received = kHalfImage, .size = kImageSize};
    CHECK(pedal::SelectDisplayStatus(StatusIndication::Update, progress) ==
          Updating(kHalfImage, kImageSize));
    CHECK(pedal::SelectDisplayStatus(StatusIndication::Update, std::nullopt) == Updating(0, 0));
    CHECK(pedal::SelectDisplayStatus(StatusIndication::AudioFault, progress).screen ==
          DisplayScreen::Fault);
    CHECK(pedal::SelectDisplayStatus(StatusIndication::Engaged, std::nullopt) == DisplayStatus{});
    CHECK(pedal::SelectDisplayStatus(StatusIndication::Bypassed, progress) == DisplayStatus{});
}

TEST_CASE("update progress in percent") {
    CHECK(pedal::UpdatePercent(Updating(kHalfImage, 0)) == 0);
    CHECK(pedal::UpdatePercent(Updating(0, kImageSize)) == 0);
    CHECK(pedal::UpdatePercent(Updating(kHalfImage, kImageSize)) == kHalfPercent);
    CHECK(pedal::UpdatePercent(Updating(kImageSize, kImageSize)) == kFullPercent);
    CHECK(pedal::UpdatePercent(Updating(kImageSize + 1, kImageSize)) == kFullPercent);
}

TEST_CASE("status screens replace the effect's frame") {
    Screen screen(kTall);
    screen.canvas.Clear(pedal::kWhite);

    // The effect's frame: nothing drawn.
    CHECK_FALSE(pedal::DrawStatusScreen(screen.canvas, DisplayStatus{}));
    CHECK(Lit(screen.canvas) == kTall.width * kTall.height);

    // An update: the bar fills with the progress.
    REQUIRE(pedal::DrawStatusScreen(screen.canvas, Updating(0, kImageSize)));
    const int empty = Lit(screen.canvas);
    CHECK(empty > 0);
    REQUIRE(pedal::DrawStatusScreen(screen.canvas, Updating(kHalfImage, kImageSize)));
    const int half = Lit(screen.canvas);
    REQUIRE(pedal::DrawStatusScreen(screen.canvas, Updating(kImageSize, kImageSize)));
    const int full = Lit(screen.canvas);
    CHECK(half > empty);
    CHECK(full > half);

    // Size unknown: the title only.
    REQUIRE(pedal::DrawStatusScreen(screen.canvas, Updating(0, 0)));
    const int title = Lit(screen.canvas);
    CHECK(title > 0);
    CHECK(title < empty);

    REQUIRE(pedal::DrawStatusScreen(
        screen.canvas, DisplayStatus{.screen = DisplayScreen::Fault, .received = 0, .size = 0}));
    CHECK(Lit(screen.canvas) > title);

    // 128x32 fits the update screen exactly: the percentage is on the last text row.
    Screen small(kShort);
    REQUIRE(pedal::DrawStatusScreen(small.canvas, Updating(kImageSize, kImageSize)));
    CHECK(Lit(small.canvas) > 0);
}

TEST_CASE("frames are spaced by the rate, at most 30 per second, without bursts") {
    FramePacer pacer(kTooFast);
    CHECK(pacer.Interval() == kFrame30);
    CHECK(FramePacer(0).Interval() == std::chrono::seconds{1});

    CHECK(pacer.Due(kStart));  // the first frame at once
    CHECK_FALSE(pacer.Due(kStart + kFrame30 - microseconds{1}));
    CHECK(pacer.Due(kStart + kFrame30));
    // Late by three intervals: one frame now, the next a whole interval later.
    const microseconds late = kStart + (4 * kFrame30);
    CHECK(pacer.Due(late));
    CHECK_FALSE(pacer.Due(late + microseconds{1}));
    CHECK(pacer.Due(late + kFrame30));
}

TEST_CASE("only the bands of 8 rows that changed are pushed") {
    std::array<std::uint8_t, kTallBytes> shown{};
    std::array<std::uint8_t, kTallBytes> next{};
    CHECK(pedal::ChangedBands(shown, next, kTall) == 0);

    const std::size_t rowBytes = MonoCanvas::RowBytes(kTall.width);
    next.at(kBandOneRow * rowBytes) = kSomeBits;             // row 9: band 1
    next.at((kLastRow * rowBytes) + kLastByte) = kSomeBits;  // row 63, last byte: band 7
    CHECK(pedal::ChangedBands(shown, next, kTall) == 0b1000'0010U);

    // A partial last band: 20 rows are 3 bands.
    const std::size_t oddRowBytes = MonoCanvas::RowBytes(kOddRows.width);
    std::array<std::uint8_t, MonoCanvas::BufferSize(kOddRows)> before{};
    std::array<std::uint8_t, MonoCanvas::BufferSize(kOddRows)> after{};
    after.at(kOddLastRow * oddRowBytes) = kSomeBits;
    CHECK(pedal::ChangedBands(before, after, kOddRows) == 0b100U);

    // Too small a buffer: everything counts as changed.
    CHECK(pedal::ChangedBands(std::span(shown).first(4), next, kTall) == 0xFFU);
    CHECK(pedal::ChangedBands(std::span(shown).first(4), next, Size{.width = 8, .height = 300}) ==
          0xFFFF'FFFFU);  // at most 32 bands
    CHECK(pedal::ChangedBands(shown, next, Size{.width = 8, .height = 0}) == 0);
}
