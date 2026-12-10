/*
 *  display_service.cpp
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

// The display service for an SSD1306 on I2C (task 21.3), wrapping Circle's
// CSSD1306Display. Part of the display library (framework/Makefile), which
// the app links only when the effect declares a display (task 21.7).
//
// Frames: the effect (or a status screen) draws into a 1-bit canvas on core
// 2; the service then compares it with the frame on the display and pushes
// only the bands of 8 rows (SSD1306 pages) that changed, each in its own
// hold of the I2C bus lock, so codec control on core 0 waits at most one
// band.

#include <circle/timer.h>
#include <display/ssd1306display.h>
#include <pedal/canvas.h>
#include <pedal/display_frame.h>
#include <pedal/effect_registration.h>
#include <pedal/triple_buffer.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>

#include "display_service.h"

namespace {

// The largest SSD1306: 128x64 pixels.
constexpr pedal::Size kMaxSize{.width = pedal::kSsd1306Width, .height = pedal::kSsd1306Height};
constexpr std::size_t kMaxBytes = pedal::MonoCanvas::BufferSize(kMaxSize);

// How long core 2 waits between checks for the next frame.
constexpr unsigned kPollIntervalUs = 500;

[[nodiscard]] std::chrono::microseconds Now() {
    // The system timer counts microseconds (CLOCKHZ) and is readable from
    // any core.
    return std::chrono::microseconds{CTimer::GetClockTicks64()};
}

class CSsd1306DisplayService final : public IDisplayService, private IRenderLoop {
public:
    CSsd1306DisplayService() = default;

    bool Start(const TDisplayEnvironment& environment) override {
        const pedal::DisplayConfig& config = *environment.pConfig;
        const pedal::Size size{.width = config.width, .height = config.height};
        if (!pedal::DisplayDriverAvailable(config) ||
            pedal::MonoCanvas::BufferSize(size) > kMaxBytes) {
            return false;
        }
        m_pBus = environment.pI2CBus;
        m_Display.emplace(m_pBus->Master(), config.width, config.height, config.i2cAddress);
        {
            // Initialize also clears the display: one long transfer, before
            // audio runs.
            const CI2CBus::CGuard guard(*m_pBus);
            if (m_Display->Initialize() == FALSE) {
                return false;
            }
        }
        m_Canvas.emplace(m_Pixels, size);
        m_Shown.fill(0);  // the display is blank now
        m_Pacer = pedal::FramePacer(config.maxFps);
        environment.pCores->StartRender(*this);
        return true;
    }

    void ShowEffect(pedal::EffectBase& effect) override {
        m_pEffect.store(&effect, std::memory_order_release);
    }

    void ShowStatus(const pedal::DisplayStatus& status) override {
        if (status == m_Published) {
            return;
        }
        m_Published = status;
        m_Status.Back() = status;
        m_Status.Publish();
    }

private:
    // --- Core 2 ---

    void RenderNext() noexcept override {
        while (!m_Pacer.Due(Now())) {
            CTimer::SimpleusDelay(kPollIntervalUs);
        }
        if (m_Status.Acquire()) {
            m_Current = m_Status.Front();
        }
        pedal::MonoCanvas& canvas = *m_Canvas;
        if (pedal::DrawStatusScreen(canvas, m_Current)) {
            m_bStatusShown = true;
        } else {
            if (m_bStatusShown) {
                canvas.Clear(pedal::kBlack);  // the effect starts on a blank canvas
                m_bStatusShown = false;
            }
            if (pedal::EffectBase* effect = m_pEffect.load(std::memory_order_acquire)) {
                effect->RenderFrame(canvas);
            }
        }
        Push(canvas);
    }

    void Push(const pedal::MonoCanvas& canvas) {
        const pedal::Size size = canvas.Dimensions();
        const std::span<const std::uint8_t> frame = canvas.Rows(0, size.height);
        const std::span<std::uint8_t> shown =
            std::span<std::uint8_t>(m_Shown).first(pedal::MonoCanvas::BufferSize(size));
        const std::uint32_t changed = pedal::ChangedBands(shown, frame, size);
        const std::size_t bandBytes =
            pedal::MonoCanvas::RowBytes(size.width) * static_cast<std::size_t>(pedal::kBandRows);
        for (int band = 0; band * pedal::kBandRows < size.height; ++band) {
            if ((changed & (std::uint32_t{1} << static_cast<unsigned>(band))) == 0) {
                continue;
            }
            const int firstRow = band * pedal::kBandRows;
            const std::span<const std::uint8_t> rows = canvas.Rows(firstRow, pedal::kBandRows);
            const CDisplay::TArea area{
                .x1 = 0,
                .x2 = static_cast<unsigned>(size.width - 1),
                .y1 = static_cast<unsigned>(firstRow),
                .y2 = static_cast<unsigned>(firstRow + pedal::kBandRows - 1)};
            {
                const CI2CBus::CGuard guard(*m_pBus);
                m_Display->SetArea(area, rows.data());
            }
            std::ranges::copy(
                rows, shown.subspan(static_cast<std::size_t>(band) * bandBytes, bandBytes).begin());
        }
    }

    CI2CBus* m_pBus = nullptr;
    std::optional<CSSD1306Display> m_Display;
    std::array<std::uint8_t, kMaxBytes> m_Pixels{};  // the canvas (core 2)
    std::array<std::uint8_t, kMaxBytes> m_Shown{};   // what the display shows (core 2)
    std::optional<pedal::MonoCanvas> m_Canvas;
    pedal::FramePacer m_Pacer{pedal::kMaxDisplayFps};
    std::atomic<pedal::EffectBase*> m_pEffect{nullptr};
    pedal::TripleBuffer<pedal::DisplayStatus> m_Status;  // core 0 to core 2
    pedal::DisplayStatus m_Published;                    // core 0: published last
    pedal::DisplayStatus m_Current;                      // core 2: shown now
    bool m_bStatusShown = false;                         // core 2
};

CSsd1306DisplayService s_DisplayService;

}  // namespace

IDisplayService& pedal::CreateDisplayService() {
    return s_DisplayService;
}
