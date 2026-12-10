/*
 *  canvas.h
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

// The drawing surface of a display (design D13, display-support spec
// "Effect-facing drawing interface"; tasks 21.1 and 21.2). An effect draws
// into a Canvas in its Render hook; the framework pushes the canvas to the
// display after Render returns. The canvas is independent of the display
// model: it has a size, a pixel format and a few primitives.
//
//   void Render(pedal::Canvas& canvas, const pedal::ControlValues& controls) override {
//       canvas.Clear(pedal::kBlack);
//       canvas.Text({.x = 0, .y = 0}, "Gain", pedal::kWhite);
//       canvas.FillRect({.x = 0, .y = 12, .width = 100, .height = 6}, pedal::kWhite);
//   }
//
// Coordinates start at the top left corner, x to the right, y down. Anything
// outside the canvas is clipped. The canvas keeps its pixels from one frame
// to the next; Render clears it when it draws a whole frame.
//
// Freestanding, no allocation: the pixels live in a buffer the owner passes.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace pedal {

enum class PixelFormat : std::uint8_t {
    Mono1,   // 1 bit per pixel (SSD1306, SSD1309)
    Rgb565,  // 16 bits per pixel (ST7789, ILI9341)
};

// A color as RGB565. On a 1-bit canvas any color but black lights a pixel.
struct Color {
    std::uint16_t rgb565 = 0;

    friend constexpr bool operator==(Color, Color) = default;
};

inline constexpr Color kBlack{.rgb565 = 0x0000};
inline constexpr Color kWhite{.rgb565 = 0xFFFF};

// A color from 8-bit red, green and blue.
[[nodiscard]] constexpr Color Rgb(std::uint8_t red, std::uint8_t green,
                                  std::uint8_t blue) noexcept {
    constexpr unsigned kRedShift = 11;
    constexpr unsigned kGreenShift = 5;
    constexpr unsigned kDropFive = 3;  // 8 to 5 bits
    constexpr unsigned kDropSix = 2;   // 8 to 6 bits
    return Color{.rgb565 = static_cast<std::uint16_t>(
                     (static_cast<unsigned>(red >> kDropFive) << kRedShift) |
                     (static_cast<unsigned>(green >> kDropSix) << kGreenShift) |
                     static_cast<unsigned>(blue >> kDropFive))};
}

struct Point {
    int x = 0;
    int y = 0;
};

struct Size {
    int width = 0;
    int height = 0;
};

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// The built-in font: 5x7 glyphs of printable ASCII in a 6x8 cell. Other
// characters draw as '?'.
inline constexpr Size kGlyphCell{.width = 6, .height = 8};

// The width of `text` in pixels.
[[nodiscard]] constexpr int TextWidth(std::string_view text) noexcept {
    return static_cast<int>(text.size()) * kGlyphCell.width;
}

class Canvas {
public:
    Canvas() = default;
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&&) = delete;
    Canvas& operator=(Canvas&&) = delete;

    [[nodiscard]] virtual Size Dimensions() const noexcept = 0;
    [[nodiscard]] virtual PixelFormat Format() const noexcept = 0;

    // Sets every pixel.
    virtual void Clear(Color color) noexcept = 0;
    // Sets one pixel; a point outside the canvas is ignored.
    virtual void SetPixel(Point point, Color color) noexcept = 0;
    // The pixel at `point` as stored (black or white on a 1-bit canvas);
    // black outside the canvas.
    [[nodiscard]] virtual Color Pixel(Point point) const noexcept = 0;

    // A line from `from` to `to`, both ends included.
    void Line(Point from, Point to, Color color) noexcept;
    // The outline of `rect`, one pixel wide, inside the rectangle.
    void FrameRect(Rect rect, Color color) noexcept;
    void FillRect(Rect rect, Color color) noexcept;
    // `text` from `origin` (the top left corner of the first glyph cell), on
    // one line, without a background. Returns the x after the last glyph.
    int Text(Point origin, std::string_view text, Color color) noexcept;

protected:
    ~Canvas() = default;
};

// 1 bit per pixel, row by row, the leftmost pixel in the most significant
// bit, each row padded to whole bytes: the layout Circle's CDisplay::SetArea
// takes for a 1-bit display.
class MonoCanvas final : public Canvas {
public:
    // Bytes a buffer needs for `size`.
    [[nodiscard]] static constexpr std::size_t BufferSize(Size size) noexcept {
        if (size.width <= 0 || size.height <= 0) {
            return 0;
        }
        return RowBytes(size.width) * static_cast<std::size_t>(size.height);
    }

    [[nodiscard]] static constexpr std::size_t RowBytes(int width) noexcept {
        constexpr int kBitsPerByte = 8;
        return width <= 0 ? 0 : static_cast<std::size_t>((width + kBitsPerByte - 1) / kBitsPerByte);
    }

    // `pixels` must hold BufferSize(size) bytes; with fewer, or a size that
    // is not positive, the canvas is 0x0 and draws nothing.
    MonoCanvas(std::span<std::uint8_t> pixels, Size size) noexcept;

    [[nodiscard]] Size Dimensions() const noexcept override { return m_Size; }
    [[nodiscard]] PixelFormat Format() const noexcept override { return PixelFormat::Mono1; }
    void Clear(Color color) noexcept override;
    void SetPixel(Point point, Color color) noexcept override;
    [[nodiscard]] Color Pixel(Point point) const noexcept override;

    // The bytes of `count` rows from `firstRow`; empty when out of range.
    [[nodiscard]] std::span<const std::uint8_t> Rows(int firstRow, int count) const noexcept;

private:
    std::span<std::uint8_t> m_Pixels;
    Size m_Size;
};

// 16 bits per pixel (RGB565 in the CPU's byte order), row by row.
class Rgb565Canvas final : public Canvas {
public:
    [[nodiscard]] static constexpr std::size_t BufferSize(Size size) noexcept {
        if (size.width <= 0 || size.height <= 0) {
            return 0;
        }
        return static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height);
    }

    // `pixels` must hold BufferSize(size) values; with fewer, or a size that
    // is not positive, the canvas is 0x0 and draws nothing.
    Rgb565Canvas(std::span<std::uint16_t> pixels, Size size) noexcept;

    [[nodiscard]] Size Dimensions() const noexcept override { return m_Size; }
    [[nodiscard]] PixelFormat Format() const noexcept override { return PixelFormat::Rgb565; }
    void Clear(Color color) noexcept override;
    void SetPixel(Point point, Color color) noexcept override;
    [[nodiscard]] Color Pixel(Point point) const noexcept override;

    [[nodiscard]] std::span<const std::uint16_t> Pixels() const noexcept { return m_Pixels; }

private:
    std::span<std::uint16_t> m_Pixels;
    Size m_Size;
};

}  // namespace pedal
