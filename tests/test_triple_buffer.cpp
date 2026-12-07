/*
 *  test_triple_buffer.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/triple_buffer.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>

namespace {

using pedal::TripleBuffer;

constexpr int kFirst = 1;
constexpr int kSecond = 2;
constexpr int kThird = 3;
constexpr std::size_t kSampleWords = 32;
constexpr int kRounds = 64;

// Every member carries the sequence number: a torn read shows as a mix.
struct Sample {
    std::uint64_t sequence = 0;
    std::array<std::uint64_t, kSampleWords> copies{};

    [[nodiscard]] bool Whole() const {
        return std::ranges::all_of(copies, [this](std::uint64_t copy) { return copy == sequence; });
    }
};

}  // namespace

TEST_CASE("nothing published: the reader keeps the default") {
    TripleBuffer<int> buffer;
    CHECK_FALSE(buffer.Acquire());
    CHECK(buffer.Front() == 0);
}

TEST_CASE("the reader takes the newest published value once") {
    TripleBuffer<int> buffer;
    buffer.Back() = kFirst;
    buffer.Publish();
    REQUIRE(buffer.Acquire());
    CHECK(buffer.Front() == kFirst);
    CHECK_FALSE(buffer.Acquire());  // nothing new: the front stays
    CHECK(buffer.Front() == kFirst);

    // Two publications before the reader comes: the older one is skipped.
    buffer.Back() = kSecond;
    buffer.Publish();
    buffer.Back() = kThird;
    buffer.Publish();
    REQUIRE(buffer.Acquire());
    CHECK(buffer.Front() == kThird);
}

TEST_CASE("the writer never gets the slot the reader holds") {
    TripleBuffer<int> buffer;
    // Every interleaving of up to three publications between two reads.
    for (int round = 0; round < kRounds; ++round) {
        const int publications = round % 4;
        for (int i = 0; i < publications; ++i) {
            CHECK(&buffer.Back() != &buffer.Front());
            buffer.Back() = (round * 4) + i;
            buffer.Publish();
            CHECK(&buffer.Back() != &buffer.Front());
        }
        const int held = buffer.Front();
        const bool fresh = buffer.Acquire();
        CHECK(fresh == (publications > 0));
        if (fresh) {
            CHECK(buffer.Front() == (round * 4) + publications - 1);
        } else {
            CHECK(buffer.Front() == held);
        }
        CHECK(&buffer.Back() != &buffer.Front());
    }
}

TEST_CASE("concurrent writer and reader: no torn reads, sequence never goes back") {
    constexpr std::uint64_t kPublications = 20000;
    TripleBuffer<Sample> buffer;
    std::atomic<bool> done{false};

    std::thread writer([&] {
        for (std::uint64_t sequence = 1; sequence <= kPublications; ++sequence) {
            Sample& next = buffer.Back();
            next.sequence = sequence;
            next.copies.fill(sequence);
            buffer.Publish();
        }
        done.store(true, std::memory_order_release);
    });

    std::uint64_t last = 0;
    std::uint64_t taken = 0;
    bool whole = true;
    bool monotonic = true;
    for (;;) {
        const bool finished = done.load(std::memory_order_acquire);
        if (buffer.Acquire()) {
            ++taken;
            const Sample& sample = buffer.Front();
            whole = whole && sample.Whole();
            monotonic = monotonic && sample.sequence > last;
            last = sample.sequence;
        } else if (finished) {
            break;  // the writer is done and its last value was taken
        }
    }
    writer.join();

    CHECK(whole);
    CHECK(monotonic);
    CHECK(taken > 0);
    CHECK(last == kPublications);  // the last value always arrives
}
