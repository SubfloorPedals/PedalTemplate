/*
 *  canvas.cpp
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

#include <pedal/canvas.h>

#include <algorithm>
#include <array>
#include <cstdlib>

namespace pedal {

namespace {

constexpr int kGlyphColumns = 5;
constexpr int kGlyphRows = 7;
constexpr char kFirstGlyph = ' ';
constexpr char kLastGlyph = '~';
constexpr char kUnknownGlyph = '?';

using Glyph = std::array<std::uint8_t, kGlyphColumns>;

// 5x7 glyphs for ' ' to '~', column by column, bit 0 the top row.
constexpr std::array<Glyph, kLastGlyph - kFirstGlyph + 1> kFont{{
    {0x00, 0x00, 0x00, 0x00, 0x00},  // ' '
    {0x00, 0x00, 0x5F, 0x00, 0x00},  // !
    {0x00, 0x07, 0x00, 0x07, 0x00},  // "
    {0x14, 0x7F, 0x14, 0x7F, 0x14},  // #
    {0x24, 0x2A, 0x7F, 0x2A, 0x12},  // $
    {0x23, 0x13, 0x08, 0x64, 0x62},  // %
    {0x36, 0x49, 0x55, 0x22, 0x50},  // &
    {0x00, 0x05, 0x03, 0x00, 0x00},  // '
    {0x00, 0x1C, 0x22, 0x41, 0x00},  // (
    {0x00, 0x41, 0x22, 0x1C, 0x00},  // )
    {0x08, 0x2A, 0x1C, 0x2A, 0x08},  // *
    {0x08, 0x08, 0x3E, 0x08, 0x08},  // +
    {0x00, 0x50, 0x30, 0x00, 0x00},  // ,
    {0x08, 0x08, 0x08, 0x08, 0x08},  // -
    {0x00, 0x60, 0x60, 0x00, 0x00},  // .
    {0x20, 0x10, 0x08, 0x04, 0x02},  // /
    {0x3E, 0x51, 0x49, 0x45, 0x3E},  // 0
    {0x00, 0x42, 0x7F, 0x40, 0x00},  // 1
    {0x42, 0x61, 0x51, 0x49, 0x46},  // 2
    {0x21, 0x41, 0x45, 0x4B, 0x31},  // 3
    {0x18, 0x14, 0x12, 0x7F, 0x10},  // 4
    {0x27, 0x45, 0x45, 0x45, 0x39},  // 5
    {0x3C, 0x4A, 0x49, 0x49, 0x30},  // 6
    {0x01, 0x71, 0x09, 0x05, 0x03},  // 7
    {0x36, 0x49, 0x49, 0x49, 0x36},  // 8
    {0x06, 0x49, 0x49, 0x29, 0x1E},  // 9
    {0x00, 0x36, 0x36, 0x00, 0x00},  // :
    {0x00, 0x56, 0x36, 0x00, 0x00},  // ;
    {0x08, 0x14, 0x22, 0x41, 0x00},  // <
    {0x14, 0x14, 0x14, 0x14, 0x14},  // =
    {0x00, 0x41, 0x22, 0x14, 0x08},  // >
    {0x02, 0x01, 0x51, 0x09, 0x06},  // ?
    {0x32, 0x49, 0x79, 0x41, 0x3E},  // @
    {0x7E, 0x11, 0x11, 0x11, 0x7E},  // A
    {0x7F, 0x49, 0x49, 0x49, 0x36},  // B
    {0x3E, 0x41, 0x41, 0x41, 0x22},  // C
    {0x7F, 0x41, 0x41, 0x22, 0x1C},  // D
    {0x7F, 0x49, 0x49, 0x49, 0x41},  // E
    {0x7F, 0x09, 0x09, 0x09, 0x01},  // F
    {0x3E, 0x41, 0x49, 0x49, 0x7A},  // G
    {0x7F, 0x08, 0x08, 0x08, 0x7F},  // H
    {0x00, 0x41, 0x7F, 0x41, 0x00},  // I
    {0x20, 0x40, 0x41, 0x3F, 0x01},  // J
    {0x7F, 0x08, 0x14, 0x22, 0x41},  // K
    {0x7F, 0x40, 0x40, 0x40, 0x40},  // L
    {0x7F, 0x02, 0x0C, 0x02, 0x7F},  // M
    {0x7F, 0x04, 0x08, 0x10, 0x7F},  // N
    {0x3E, 0x41, 0x41, 0x41, 0x3E},  // O
    {0x7F, 0x09, 0x09, 0x09, 0x06},  // P
    {0x3E, 0x41, 0x51, 0x21, 0x5E},  // Q
    {0x7F, 0x09, 0x19, 0x29, 0x46},  // R
    {0x46, 0x49, 0x49, 0x49, 0x31},  // S
    {0x01, 0x01, 0x7F, 0x01, 0x01},  // T
    {0x3F, 0x40, 0x40, 0x40, 0x3F},  // U
    {0x1F, 0x20, 0x40, 0x20, 0x1F},  // V
    {0x3F, 0x40, 0x38, 0x40, 0x3F},  // W
    {0x63, 0x14, 0x08, 0x14, 0x63},  // X
    {0x07, 0x08, 0x70, 0x08, 0x07},  // Y
    {0x61, 0x51, 0x49, 0x45, 0x43},  // Z
    {0x00, 0x7F, 0x41, 0x41, 0x00},  // [
    {0x02, 0x04, 0x08, 0x10, 0x20},  // backslash
    {0x00, 0x41, 0x41, 0x7F, 0x00},  // ]
    {0x04, 0x02, 0x01, 0x02, 0x04},  // ^
    {0x40, 0x40, 0x40, 0x40, 0x40},  // _
    {0x00, 0x01, 0x02, 0x04, 0x00},  // `
    {0x20, 0x54, 0x54, 0x54, 0x78},  // a
    {0x7F, 0x48, 0x44, 0x44, 0x38},  // b
    {0x38, 0x44, 0x44, 0x44, 0x20},  // c
    {0x38, 0x44, 0x44, 0x48, 0x7F},  // d
    {0x38, 0x54, 0x54, 0x54, 0x18},  // e
    {0x08, 0x7E, 0x09, 0x01, 0x02},  // f
    {0x0C, 0x52, 0x52, 0x52, 0x3E},  // g
    {0x7F, 0x08, 0x04, 0x04, 0x78},  // h
    {0x00, 0x44, 0x7D, 0x40, 0x00},  // i
    {0x20, 0x40, 0x44, 0x3D, 0x00},  // j
    {0x7F, 0x10, 0x28, 0x44, 0x00},  // k
    {0x00, 0x41, 0x7F, 0x40, 0x00},  // l
    {0x7C, 0x04, 0x18, 0x04, 0x78},  // m
    {0x7C, 0x08, 0x04, 0x04, 0x78},  // n
    {0x38, 0x44, 0x44, 0x44, 0x38},  // o
    {0x7C, 0x14, 0x14, 0x14, 0x08},  // p
    {0x08, 0x14, 0x14, 0x18, 0x7C},  // q
    {0x7C, 0x08, 0x04, 0x04, 0x08},  // r
    {0x48, 0x54, 0x54, 0x54, 0x20},  // s
    {0x04, 0x3F, 0x44, 0x40, 0x20},  // t
    {0x3C, 0x40, 0x40, 0x20, 0x7C},  // u
    {0x1C, 0x20, 0x40, 0x20, 0x1C},  // v
    {0x3C, 0x40, 0x30, 0x40, 0x3C},  // w
    {0x44, 0x28, 0x10, 0x28, 0x44},  // x
    {0x0C, 0x50, 0x50, 0x50, 0x3C},  // y
    {0x44, 0x64, 0x54, 0x4C, 0x44},  // z
    {0x00, 0x08, 0x36, 0x41, 0x00},  // {
    {0x00, 0x00, 0x7F, 0x00, 0x00},  // |
    {0x00, 0x41, 0x36, 0x08, 0x00},  // }
    {0x08, 0x04, 0x08, 0x10, 0x08},  // ~
}};

[[nodiscard]] const Glyph& GlyphOf(char character) noexcept {
    const char shown =
        (character >= kFirstGlyph && character <= kLastGlyph) ? character : kUnknownGlyph;
    return kFont.at(static_cast<std::size_t>(shown - kFirstGlyph));
}

[[nodiscard]] bool Inside(Point point, Size size) noexcept {
    return point.x >= 0 && point.y >= 0 && point.x < size.width && point.y < size.height;
}

[[nodiscard]] Size Checked(std::size_t available, std::size_t needed, Size size) noexcept {
    return (needed == 0 || available < needed) ? Size{} : size;
}

constexpr unsigned kBitsPerByte = 8;
constexpr unsigned kTopBit = 0x80U;

// The element at `index`, which the caller has checked.
template <typename T>
[[nodiscard]] T& Element(std::span<T> values, std::size_t index) noexcept {
    return values.subspan(index, 1).front();
}

// Where a pixel's bit is in a MonoCanvas buffer.
struct BitPosition {
    std::size_t index = 0;
    std::uint8_t mask = 0;
};

[[nodiscard]] BitPosition MonoBit(Point point, int width) noexcept {
    return BitPosition{.index = (static_cast<std::size_t>(point.y) * MonoCanvas::RowBytes(width)) +
                                (static_cast<std::size_t>(point.x) / kBitsPerByte),
                       .mask = static_cast<std::uint8_t>(
                           kTopBit >> (static_cast<unsigned>(point.x) % kBitsPerByte))};
}

[[nodiscard]] std::size_t ColorIndex(Point point, int width) noexcept {
    return (static_cast<std::size_t>(point.y) * static_cast<std::size_t>(width)) +
           static_cast<std::size_t>(point.x);
}

}  // namespace

// --- Canvas ---

void Canvas::Line(Point from, Point to, Color color) noexcept {
    // Bresenham, all octants.
    const int dx = std::abs(to.x - from.x);
    const int dy = -std::abs(to.y - from.y);
    const int stepX = from.x < to.x ? 1 : -1;
    const int stepY = from.y < to.y ? 1 : -1;
    int error = dx + dy;
    Point point = from;
    for (;;) {
        SetPixel(point, color);
        if (point.x == to.x && point.y == to.y) {
            return;
        }
        const int doubled = 2 * error;
        if (doubled >= dy) {
            error += dy;
            point.x += stepX;
        }
        if (doubled <= dx) {
            error += dx;
            point.y += stepY;
        }
    }
}

void Canvas::FrameRect(Rect rect, Color color) noexcept {
    if (rect.width <= 0 || rect.height <= 0) {
        return;
    }
    const int right = rect.x + rect.width - 1;
    const int bottom = rect.y + rect.height - 1;
    Line({.x = rect.x, .y = rect.y}, {.x = right, .y = rect.y}, color);
    Line({.x = rect.x, .y = bottom}, {.x = right, .y = bottom}, color);
    Line({.x = rect.x, .y = rect.y}, {.x = rect.x, .y = bottom}, color);
    Line({.x = right, .y = rect.y}, {.x = right, .y = bottom}, color);
}

void Canvas::FillRect(Rect rect, Color color) noexcept {
    const Size size = Dimensions();
    const int left = std::max(rect.x, 0);
    const int top = std::max(rect.y, 0);
    const int right = std::min(rect.x + rect.width, size.width);
    const int bottom = std::min(rect.y + rect.height, size.height);
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            SetPixel({.x = x, .y = y}, color);
        }
    }
}

int Canvas::Text(Point origin, std::string_view text, Color color) noexcept {
    int x = origin.x;
    for (const char character : text) {
        const Glyph& glyph = GlyphOf(character);
        for (int column = 0; column < kGlyphColumns; ++column) {
            const unsigned bits = glyph.at(static_cast<std::size_t>(column));
            for (int row = 0; row < kGlyphRows; ++row) {
                if (((bits >> static_cast<unsigned>(row)) & 1U) != 0) {
                    SetPixel({.x = x + column, .y = origin.y + row}, color);
                }
            }
        }
        x += kGlyphCell.width;
    }
    return x;
}

// --- MonoCanvas ---

MonoCanvas::MonoCanvas(std::span<std::uint8_t> pixels, Size size) noexcept
    : m_Pixels(pixels), m_Size(Checked(pixels.size(), BufferSize(size), size)) {
    m_Pixels = m_Pixels.first(BufferSize(m_Size));
}

void MonoCanvas::Clear(Color color) noexcept {
    const std::uint8_t fill = color == kBlack ? 0x00U : 0xFFU;
    std::ranges::fill(m_Pixels, fill);
}

void MonoCanvas::SetPixel(Point point, Color color) noexcept {
    if (!Inside(point, m_Size)) {
        return;
    }
    const BitPosition bit = MonoBit(point, m_Size.width);
    std::uint8_t& byte = Element(m_Pixels, bit.index);
    byte = color == kBlack ? static_cast<std::uint8_t>(byte & ~bit.mask)
                           : static_cast<std::uint8_t>(byte | bit.mask);
}

Color MonoCanvas::Pixel(Point point) const noexcept {
    if (!Inside(point, m_Size)) {
        return kBlack;
    }
    const BitPosition bit = MonoBit(point, m_Size.width);
    return (Element(m_Pixels, bit.index) & bit.mask) != 0 ? kWhite : kBlack;
}

std::span<const std::uint8_t> MonoCanvas::Rows(int firstRow, int count) const noexcept {
    if (firstRow < 0 || count <= 0 || firstRow + count > m_Size.height) {
        return {};
    }
    const std::size_t rowBytes = RowBytes(m_Size.width);
    return std::span<const std::uint8_t>(m_Pixels).subspan(
        static_cast<std::size_t>(firstRow) * rowBytes, static_cast<std::size_t>(count) * rowBytes);
}

// --- Rgb565Canvas ---

Rgb565Canvas::Rgb565Canvas(std::span<std::uint16_t> pixels, Size size) noexcept
    : m_Pixels(pixels), m_Size(Checked(pixels.size(), BufferSize(size), size)) {
    m_Pixels = m_Pixels.first(BufferSize(m_Size));
}

void Rgb565Canvas::Clear(Color color) noexcept {
    std::ranges::fill(m_Pixels, color.rgb565);
}

void Rgb565Canvas::SetPixel(Point point, Color color) noexcept {
    if (Inside(point, m_Size)) {
        Element(m_Pixels, ColorIndex(point, m_Size.width)) = color.rgb565;
    }
}

Color Rgb565Canvas::Pixel(Point point) const noexcept {
    if (!Inside(point, m_Size)) {
        return kBlack;
    }
    return Color{.rgb565 = Element(m_Pixels, ColorIndex(point, m_Size.width))};
}

}  // namespace pedal
