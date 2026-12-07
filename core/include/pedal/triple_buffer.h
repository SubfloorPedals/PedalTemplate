/*
 *  triple_buffer.h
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

// Triple buffer for the live effect settings (design D8, effect-api spec
// "Live settings updates"): one writer (core 0) hands whole values to one
// reader (core 1) without locks, allocation or copies on the reader's side.
//
// Three slots: the writer fills its back slot and publishes it; the reader
// takes the newest published slot at a block boundary and keeps it as its
// front slot until it takes the next one. The middle index, an atomic,
// swaps slots between the two. Neither side ever touches the slot the other
// one owns, so a read is never torn and a slot in use is never reused. A
// value published twice before the reader comes skips the older one.
//
// Freestanding. The reader's calls are wait-free and real-time safe.

#pragma once

#include <array>
#include <atomic>
#include <concepts>
#include <cstdint>

namespace pedal {

template <std::default_initializable T>
class TripleBuffer {
public:
    // --- Writer (one thread) ---

    // The slot to fill before Publish. It holds an older value, or the
    // default at first: overwrite all of it.
    [[nodiscard]] T& Back() noexcept { return m_Slots.at(m_Back); }

    // Hands the back slot to the reader; the writer gets a free slot back.
    void Publish() noexcept {
        const std::uint8_t previous = m_Middle.exchange(static_cast<std::uint8_t>(m_Back | kFresh),
                                                        std::memory_order_acq_rel);
        m_Back = static_cast<std::uint8_t>(previous & kIndexMask);
    }

    // --- Reader (one thread) ---

    // Takes the newest published value as the front slot. False, and the
    // front slot unchanged, if nothing was published since the last call.
    [[nodiscard]] bool Acquire() noexcept {
        if ((m_Middle.load(std::memory_order_relaxed) & kFresh) == 0) {
            return false;
        }
        const std::uint8_t previous = m_Middle.exchange(m_Front, std::memory_order_acq_rel);
        m_Front = static_cast<std::uint8_t>(previous & kIndexMask);
        return true;
    }

    // The value taken by the last Acquire; the default before the first.
    [[nodiscard]] const T& Front() const noexcept { return m_Slots.at(m_Front); }

private:
    static constexpr std::uint8_t kIndexMask = 0x03;
    static constexpr std::uint8_t kFresh = 0x04;  // published, not yet taken

    static_assert(std::atomic<std::uint8_t>::is_always_lock_free);

    std::array<T, 3> m_Slots{};
    std::uint8_t m_Back = 0;                // the writer's
    std::atomic<std::uint8_t> m_Middle{1};  // shared
    std::uint8_t m_Front = 2;               // the reader's
};

}  // namespace pedal
