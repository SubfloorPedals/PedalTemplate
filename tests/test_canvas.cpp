/*
 *  test_canvas.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/canvas.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace {

using pedal::Canvas;
using pedal::Color;
using pedal::kBlack;
using pedal::kWhite;
using pedal::MonoCanvas;
using pedal::Point;
using pedal::Rect;
using pedal::Rgb565Canvas;
using pedal::Size;

constexpr Size kSmall{.width = 10, .height = 3};
constexpr Size kLargest{.width = 128, .height = 64};
constexpr std::size_t kLargestBytes = 1024;
constexpr std::size_t kSmallBytes = 6;  // 2 bytes per row
constexpr std::size_t kSmallPixels = 30;
constexpr int kSmallLast = kSmall.width - 1;
constexpr Size kText{.width = 24, .height = 8};
constexpr Size kSquare{.width = 8, .height = 8};
constexpr int kEdge = kSquare.width - 1;  // last row and column of kSquare
constexpr int kSquarePixels = kSquare.width * kSquare.height;
constexpr int kGlyphRows = 7;
constexpr int kShallowEnd = 6;
constexpr int kOverhang = 20;
constexpr int kLowRow = 6;
constexpr int kTallRect = 5;
constexpr std::uint8_t kFull = 0xFF;
constexpr std::uint8_t kTopBit = 0x80;
constexpr std::uint8_t kSecondBit = 0x40;
constexpr std::uint8_t kChannelMax = 255;
constexpr std::uint16_t kRed = 0xF800;
constexpr std::uint16_t kGreen = 0x07E0;
constexpr std::uint16_t kBlue = 0x001F;

[[nodiscard]] int Lit(const Canvas& canvas) {
    int count = 0;
    const Size size = canvas.Dimensions();
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            count += canvas.Pixel({.x = x, .y = y}) == kBlack ? 0 : 1;
        }
    }
    return count;
}

template <std::size_t kBytes>
struct Mono {
    explicit Mono(Size size) : canvas(bytes, size) {}

    std::array<std::uint8_t, kBytes> bytes{};
    MonoCanvas canvas;
};

}  // namespace

TEST_CASE("colors convert to RGB565") {
    static_assert(pedal::Rgb(kChannelMax, kChannelMax, kChannelMax) == kWhite);
    static_assert(pedal::Rgb(0, 0, 0) == kBlack);
    static_assert(pedal::Rgb(kChannelMax, 0, 0).rgb565 == kRed);
    static_assert(pedal::Rgb(0, kChannelMax, 0).rgb565 == kGreen);
    static_assert(pedal::Rgb(0, 0, kChannelMax).rgb565 == kBlue);
    static_assert(pedal::TextWidth("abc") == 3 * pedal::kGlyphCell.width);
}

TEST_CASE("a 1-bit canvas packs rows MSB first, padded to whole bytes") {
    static_assert(MonoCanvas::BufferSize(kLargest) == kLargestBytes);
    static_assert(MonoCanvas::BufferSize(kSmall) == kSmallBytes);
    static_assert(MonoCanvas::BufferSize(Size{.width = 0, .height = 4}) == 0);
    static_assert(MonoCanvas::RowBytes(-1) == 0);

    Mono<MonoCanvas::BufferSize(kSmall)> mono(kSmall);
    MonoCanvas& canvas = mono.canvas;
    CHECK(canvas.Format() == pedal::PixelFormat::Mono1);
    CHECK(canvas.Dimensions().width == kSmall.width);

    canvas.SetPixel({.x = 0, .y = 0}, kWhite);
    canvas.SetPixel({.x = kSmallLast, .y = 1}, pedal::Rgb(1, 1, 1 << 3));  // any but black lights
    CHECK(mono.bytes.at(0) == kTopBit);
    CHECK(mono.bytes.at(3) == kSecondBit);
    CHECK(canvas.Pixel({.x = kSmallLast, .y = 1}) == kWhite);
    canvas.SetPixel({.x = kSmallLast, .y = 1}, kBlack);
    CHECK(mono.bytes.at(3) == 0);

    // Outside: ignored, read as black.
    canvas.SetPixel({.x = -1, .y = 0}, kWhite);
    canvas.SetPixel({.x = kSmall.width, .y = 0}, kWhite);
    canvas.SetPixel({.x = 0, .y = 3}, kWhite);
    CHECK(canvas.Pixel({.x = 0, .y = -1}) == kBlack);
    CHECK(Lit(canvas) == 1);

    canvas.Clear(kWhite);
    CHECK(std::ranges::all_of(mono.bytes, [](std::uint8_t byte) { return byte == kFull; }));
    canvas.Clear(kBlack);
    CHECK(Lit(canvas) == 0);

    CHECK(canvas.Rows(1, 2).size() == 4);
    CHECK(canvas.Rows(1, 2).data() == &mono.bytes.at(2));
    CHECK(canvas.Rows(2, 2).empty());
    CHECK(canvas.Rows(-1, 1).empty());
    CHECK(canvas.Rows(0, 0).empty());
}

TEST_CASE("a canvas with too small a buffer is empty") {
    std::array<std::uint8_t, kSmallBytes - 1> bytes{};
    MonoCanvas canvas(bytes, kSmall);
    CHECK(canvas.Dimensions().width == 0);
    canvas.SetPixel({.x = 0, .y = 0}, kWhite);
    canvas.Clear(kWhite);
    CHECK(std::ranges::all_of(bytes, [](std::uint8_t byte) { return byte == 0; }));

    std::array<std::uint16_t, 3> pixels{};
    Rgb565Canvas color(pixels, kSmall);
    CHECK(color.Dimensions().height == 0);
    CHECK(color.Pixels().empty());
}

TEST_CASE("an RGB565 canvas stores one value per pixel") {
    static_assert(Rgb565Canvas::BufferSize(kSmall) == kSmallPixels);
    static_assert(Rgb565Canvas::BufferSize(Size{.width = 3, .height = -1}) == 0);
    std::array<std::uint16_t, Rgb565Canvas::BufferSize(kSmall)> pixels{};
    Rgb565Canvas canvas(pixels, kSmall);
    CHECK(canvas.Format() == pedal::PixelFormat::Rgb565);

    canvas.SetPixel({.x = 2, .y = 1}, Color{.rgb565 = kRed});
    CHECK(pixels.at(12) == kRed);
    CHECK(canvas.Pixel({.x = 2, .y = 1}).rgb565 == kRed);
    CHECK(canvas.Pixel({.x = 10, .y = 1}) == kBlack);
    canvas.SetPixel({.x = 2, .y = 3}, kWhite);  // ignored
    CHECK(Lit(canvas) == 1);

    canvas.Clear(Color{.rgb565 = kBlue});
    CHECK(std::ranges::all_of(canvas.Pixels(), [](std::uint16_t value) { return value == kBlue; }));
}

TEST_CASE("lines include both ends in every direction") {
    Mono<MonoCanvas::BufferSize(kSquare)> mono(kSquare);
    MonoCanvas& canvas = mono.canvas;

    canvas.Line({.x = 0, .y = 0}, {.x = kEdge, .y = 0}, kWhite);
    CHECK(Lit(canvas) == 8);
    CHECK(mono.bytes.at(0) == kFull);

    canvas.Clear(kBlack);
    canvas.Line({.x = 3, .y = kEdge}, {.x = 3, .y = 0}, kWhite);  // upwards
    CHECK(Lit(canvas) == 8);
    CHECK(canvas.Pixel({.x = 3, .y = 4}) == kWhite);

    canvas.Clear(kBlack);
    canvas.Line({.x = kEdge, .y = kEdge}, {.x = 0, .y = 0}, kWhite);  // diagonal, backwards
    CHECK(Lit(canvas) == 8);
    for (int i = 0; i < kSquare.width; ++i) {
        CHECK(canvas.Pixel({.x = i, .y = i}) == kWhite);
    }

    canvas.Clear(kBlack);
    canvas.Line({.x = 0, .y = 1}, {.x = kShallowEnd, .y = 3}, kWhite);  // shallow
    CHECK(Lit(canvas) == 7);
    CHECK(canvas.Pixel({.x = 0, .y = 1}) == kWhite);
    CHECK(canvas.Pixel({.x = kShallowEnd, .y = 3}) == kWhite);

    canvas.Clear(kBlack);
    canvas.Line({.x = -4, .y = 2}, {.x = kOverhang, .y = 2}, kWhite);  // clipped
    CHECK(Lit(canvas) == 8);
}

TEST_CASE("rectangles: outline and fill, clipped") {
    Mono<MonoCanvas::BufferSize(kSquare)> mono(kSquare);
    MonoCanvas& canvas = mono.canvas;

    canvas.FrameRect({.x = 1, .y = 1, .width = 4, .height = 3}, kWhite);
    CHECK(Lit(canvas) == 10);
    CHECK(canvas.Pixel({.x = 2, .y = 2}) == kBlack);  // inside stays
    CHECK(canvas.Pixel({.x = 4, .y = 3}) == kWhite);  // bottom right corner

    canvas.FrameRect({.x = 0, .y = 0, .width = 0, .height = 3}, kWhite);  // empty
    CHECK(Lit(canvas) == 10);

    canvas.Clear(kBlack);
    canvas.FillRect({.x = -2, .y = kLowRow, .width = 4, .height = kTallRect}, kWhite);
    CHECK(Lit(canvas) == 4);  // x 0..1, y 6..7
    canvas.FillRect({.x = 0, .y = 0, .width = kSquare.width, .height = kSquare.height}, kWhite);
    CHECK(Lit(canvas) == kSquarePixels);
    canvas.FillRect(Rect{.x = 2, .y = 2, .width = 2, .height = 2}, kBlack);
    CHECK(Lit(canvas) == kSquarePixels - 4);
}

TEST_CASE("text draws 5x7 glyphs in 6x8 cells") {
    Mono<MonoCanvas::BufferSize(kText)> mono(kText);
    MonoCanvas& canvas = mono.canvas;

    CHECK(canvas.Text({.x = 0, .y = 0}, "I", kWhite) == pedal::kGlyphCell.width);
    // 'I': a vertical bar in the middle column with serifs on top and bottom.
    for (int y = 0; y < kGlyphRows; ++y) {
        CHECK(canvas.Pixel({.x = 2, .y = y}) == kWhite);
    }
    CHECK(canvas.Pixel({.x = 1, .y = 0}) == kWhite);
    CHECK(canvas.Pixel({.x = 3, .y = 6}) == kWhite);
    CHECK(canvas.Pixel({.x = 1, .y = 3}) == kBlack);
    CHECK(canvas.Pixel({.x = 2, .y = 7}) == kBlack);  // the cell's last row stays free
    CHECK(Lit(canvas) == 11);

    // Characters outside printable ASCII draw as '?'.
    canvas.Clear(kBlack);
    CHECK(canvas.Text({.x = 6, .y = 0}, "\t?", kWhite) == 18);
    for (int y = 0; y < kText.height; ++y) {
        for (int x = 0; x < pedal::kGlyphCell.width; ++x) {
            CHECK(canvas.Pixel({.x = 6 + x, .y = y}) == canvas.Pixel({.x = 12 + x, .y = y}));
        }
    }
    CHECK(Lit(canvas) > 0);

    // Clipped at the edges; a space draws nothing.
    canvas.Clear(kBlack);
    CHECK(canvas.Text({.x = 20, .y = 4}, "W ", kWhite) == 32);
    CHECK(canvas.Pixel({.x = 20, .y = 4}) == kWhite);
    canvas.Clear(kBlack);
    canvas.Text({.x = 0, .y = 0}, "  ~", kWhite);
    CHECK(Lit(canvas) > 0);
    CHECK(canvas.Pixel({.x = 0, .y = 0}) == kBlack);
}
