/*
 *  test_limits.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-05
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
#include <pedal/limits.h>

#include <doctest/doctest.h>

#include <cstdint>

TEST_CASE("partition numbers follow the MBR order Boot, Slot A, Slot B, Settings") {
    CHECK(static_cast<std::uint8_t>(pedal::Partition::Boot) == 1);
    CHECK(static_cast<std::uint8_t>(pedal::Partition::SlotA) == 2);
    CHECK(static_cast<std::uint8_t>(pedal::Partition::SlotB) == 3);
    CHECK(static_cast<std::uint8_t>(pedal::Partition::Settings) == 4);
}

TEST_CASE("kernel size limit matches the configured megabytes") {
    constexpr std::uint32_t kBytesPerMiB = 1024U * 1024U;
    CHECK(pedal::kKernelMaxSize == pedal::kKernelMaxSizeMb * kBytesPerMiB);
}

TEST_CASE("boot-state copies sit at the sectors of design D2") {
    constexpr std::uint32_t kExpectedA = 2048;
    constexpr std::uint32_t kExpectedB = 10240;
    constexpr std::uint32_t kExpectedReserved = 16384;
    CHECK(pedal::kBootStateSectorA == pedal::PartitionSector{.value = kExpectedA});
    CHECK(pedal::kBootStateSectorB == pedal::PartitionSector{.value = kExpectedB});
    CHECK(pedal::kBootReservedSectors == kExpectedReserved);
}

TEST_CASE("boot-state copies are distinct sectors") {
    CHECK_FALSE(pedal::kBootStateSectorA == pedal::kBootStateSectorB);
}
