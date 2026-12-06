/*
 *  log_buffer.cpp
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

#include <pedal/log_buffer.h>

#include <algorithm>

namespace pedal {

void LogBuffer::Write(std::span<const char> text) noexcept {
    const std::size_t capacity = m_storage.size();
    if (capacity == 0) {
        m_lost += text.size();
        return;
    }
    // Only the last `capacity` bytes can survive; the rest is lost at once.
    if (text.size() > capacity) {
        m_lost += text.size() - capacity;
        text = text.last(capacity);
    }
    const std::size_t free = capacity - m_pending;
    if (text.size() > free) {
        const std::size_t overwritten = text.size() - free;
        m_lost += overwritten;
        m_first = (m_first + overwritten) % capacity;
        m_pending -= overwritten;
    }
    // Two pieces: up to the end of the storage, then from its start.
    const std::size_t end = (m_first + m_pending) % capacity;
    const std::size_t head = std::min(text.size(), capacity - end);
    std::ranges::copy(text.first(head), m_storage.subspan(end).begin());
    std::ranges::copy(text.subspan(head), m_storage.begin());
    m_pending += text.size();
}

std::size_t LogBuffer::Drain(std::span<char> out) noexcept {
    const std::size_t count = std::min(out.size(), m_pending);
    if (count == 0) {
        return 0;
    }
    const std::size_t head = std::min(count, m_storage.size() - m_first);
    std::ranges::copy(m_storage.subspan(m_first, head), out.begin());
    std::ranges::copy(m_storage.first(count - head), out.subspan(head).begin());
    m_first = (m_first + count) % m_storage.size();
    m_pending -= count;
    return count;
}

std::uint64_t LogBuffer::TakeLostBytes() noexcept {
    const std::uint64_t lost = m_lost;
    m_lost = 0;
    return lost;
}

}  // namespace pedal
