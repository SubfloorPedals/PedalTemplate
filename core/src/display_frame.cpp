/*
 *  display_frame.cpp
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

#include <pedal/display_frame.h>

#include <algorithm>

namespace pedal {

namespace {

constexpr std::chrono::microseconds kSecond = std::chrono::seconds{1};

[[nodiscard]] unsigned ClampFps(unsigned fps) noexcept {
    return std::clamp(fps, 1U, static_cast<unsigned>(kMaxDisplayFps));
}

[[nodiscard]] std::uint32_t AllBands(int bands) noexcept {
    return bands >= kMaxBands ? ~std::uint32_t{0}
                              : (std::uint32_t{1} << static_cast<unsigned>(bands)) - 1U;
}

}  // namespace

FramePacer::FramePacer(unsigned fps) noexcept : m_Interval(kSecond / ClampFps(fps)) {}

bool FramePacer::Due(std::chrono::microseconds now) noexcept {
    if (m_Started && now < m_Next) {
        return false;
    }
    m_Next = (m_Started ? std::max(now, m_Next) : now) + m_Interval;
    m_Started = true;
    return true;
}

std::uint32_t ChangedBands(std::span<const std::uint8_t> shown, std::span<const std::uint8_t> next,
                           Size size) noexcept {
    const int bands = std::min((size.height + kBandRows - 1) / kBandRows, kMaxBands);
    if (bands <= 0) {
        return 0;
    }
    const std::size_t needed = MonoCanvas::BufferSize(size);
    if (shown.size() < needed || next.size() < needed) {
        return AllBands(bands);
    }
    const std::size_t rowBytes = MonoCanvas::RowBytes(size.width);
    std::uint32_t changed = 0;
    for (int band = 0; band < bands; ++band) {
        const int firstRow = band * kBandRows;
        const int rows = std::min(kBandRows, size.height - firstRow);
        const std::size_t offset = static_cast<std::size_t>(firstRow) * rowBytes;
        const std::size_t length = static_cast<std::size_t>(rows) * rowBytes;
        if (!std::ranges::equal(shown.subspan(offset, length), next.subspan(offset, length))) {
            changed |= std::uint32_t{1} << static_cast<unsigned>(band);
        }
    }
    return changed;
}

}  // namespace pedal
