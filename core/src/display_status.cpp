/*
 *  display_status.cpp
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

#include <pedal/display_status.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace pedal {

namespace {

constexpr unsigned kFullPercent = 100;
constexpr unsigned kDecimalBase = 10;
constexpr int kBarHeight = 8;
constexpr int kLineGap = 4;

// Text centered horizontally at `y`.
void CenteredText(Canvas& canvas, int y, std::string_view text) noexcept {
    const int x = (canvas.Dimensions().width - TextWidth(text)) / 2;
    static_cast<void>(canvas.Text({.x = std::max(x, 0), .y = y}, text, kWhite));
}

// "0%" to "100%".
struct PercentText {
    std::array<char, 4> characters{};
    std::size_t length = 0;

    [[nodiscard]] std::string_view View() const noexcept { return {characters.data(), length}; }
};

[[nodiscard]] PercentText FormatPercent(unsigned percent) noexcept {
    std::array<char, 3> digits{'0'};
    std::size_t count = percent == 0 ? 1 : 0;
    for (percent = std::min(percent, kFullPercent); percent != 0; percent /= kDecimalBase) {
        digits.at(count) = static_cast<char>('0' + (percent % kDecimalBase));
        ++count;
    }
    PercentText text;
    while (count > 0) {
        --count;
        text.characters.at(text.length) = digits.at(count);
        ++text.length;
    }
    text.characters.at(text.length) = '%';
    ++text.length;
    return text;
}

void DrawUpdate(Canvas& canvas, const DisplayStatus& status) noexcept {
    const Size size = canvas.Dimensions();
    const int textTop = (size.height - (2 * kGlyphCell.height) - kBarHeight - (2 * kLineGap)) / 2;
    CenteredText(canvas, std::max(textTop, 0), "Updating");
    if (status.size == 0) {
        return;
    }
    const unsigned percent = UpdatePercent(status);
    const int barTop = std::max(textTop, 0) + kGlyphCell.height + kLineGap;
    const Rect bar{.x = 0, .y = barTop, .width = size.width, .height = kBarHeight};
    canvas.FrameRect(bar, kWhite);
    const int inner = bar.width - 2;
    canvas.FillRect({.x = 1,
                     .y = barTop + 1,
                     .width = (inner * static_cast<int>(percent)) / static_cast<int>(kFullPercent),
                     .height = kBarHeight - 2},
                    kWhite);
    CenteredText(canvas, barTop + kBarHeight + kLineGap, FormatPercent(percent).View());
}

void DrawFault(Canvas& canvas) noexcept {
    const Size size = canvas.Dimensions();
    const int top = std::max((size.height - (2 * kGlyphCell.height) - kLineGap) / 2, 0);
    CenteredText(canvas, top, "Audio fault");
    CenteredText(canvas, top + kGlyphCell.height + kLineGap, "Bypassed");
}

}  // namespace

DisplayStatus SelectDisplayStatus(StatusIndication indication,
                                  std::optional<UpdateProgress> progress) noexcept {
    switch (indication) {
        case StatusIndication::Update:
            return DisplayStatus{.screen = DisplayScreen::Update,
                                 .received = progress ? progress->received : 0,
                                 .size = progress ? progress->size : 0};
        case StatusIndication::AudioFault:
            return DisplayStatus{.screen = DisplayScreen::Fault, .received = 0, .size = 0};
        case StatusIndication::Bypassed:
        case StatusIndication::Engaged:
            break;
    }
    return DisplayStatus{};
}

unsigned UpdatePercent(const DisplayStatus& status) noexcept {
    if (status.size == 0) {
        return 0;
    }
    const std::uint64_t received = std::min(status.received, status.size);
    return static_cast<unsigned>((received * kFullPercent) / status.size);
}

bool DrawStatusScreen(Canvas& canvas, const DisplayStatus& status) noexcept {
    switch (status.screen) {
        case DisplayScreen::Update:
            canvas.Clear(kBlack);
            DrawUpdate(canvas, status);
            return true;
        case DisplayScreen::Fault:
            canvas.Clear(kBlack);
            DrawFault(canvas);
            return true;
        case DisplayScreen::Effect:
            break;
    }
    return false;
}

}  // namespace pedal
