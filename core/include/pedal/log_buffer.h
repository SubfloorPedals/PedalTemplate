/*
 *  log_buffer.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-06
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

// RAM log buffer (design D6): the framework's logger writes into it from the
// first line of startup, and the log writer later drains it to partition 4.
// A ring of bytes over storage the caller owns. When it is full, new text
// overwrites the oldest undrained text, and the lost bytes are counted, so
// the drained log can say that something is missing.
//
// Not thread-safe: the framework wraps it in a lock. Freestanding, no
// allocation.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace pedal {

class LogBuffer {
public:
    explicit LogBuffer(std::span<char> storage) noexcept : m_storage(storage) {}

    // Appends the text; overwrites the oldest pending bytes when full.
    void Write(std::span<const char> text) noexcept;

    // Moves the oldest pending bytes into out; returns how many.
    [[nodiscard]] std::size_t Drain(std::span<char> out) noexcept;

    // Bytes overwritten before they were drained since the last call.
    [[nodiscard]] std::uint64_t TakeLostBytes() noexcept;

    [[nodiscard]] std::size_t Pending() const noexcept { return m_pending; }
    [[nodiscard]] std::size_t Capacity() const noexcept { return m_storage.size(); }

private:
    std::span<char> m_storage;
    std::size_t m_first = 0;  // index of the oldest pending byte
    std::size_t m_pending = 0;
    std::uint64_t m_lost = 0;
};

}  // namespace pedal
