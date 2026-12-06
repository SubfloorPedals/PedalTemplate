/*
 *  test_write_policy.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/write_policy.h>

#include <pedal/limits.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>

using pedal::Partition;
using pedal::PartitionSector;
using pedal::SectorRange;
using pedal::Slot;
using pedal::WriteMode;
using pedal::WritePolicy;
using pedal::WriteRejection;

namespace {

constexpr std::uint32_t kSettingsSectors = pedal::PartitionSectors(Partition::Settings);
constexpr std::uint32_t kSlotSectors = pedal::PartitionSectors(Partition::SlotA);
constexpr std::uint32_t kBootSectors = pedal::PartitionSectors(Partition::Boot);
constexpr std::uint32_t kClusterSectors = 8;  // a typical 4 KiB FAT cluster

SectorRange Range(std::uint32_t first, std::uint32_t count) {
    return SectorRange{.first = PartitionSector{.value = first}, .count = count};
}

SectorRange BootStateA() {
    return Range(pedal::kBootStateSectorA.value, 1);
}

SectorRange BootStateB() {
    return Range(pedal::kBootStateSectorB.value, 1);
}

bool Allowed(const WritePolicy& policy, Partition partition, SectorRange range) {
    return policy.Check(partition, range).has_value();
}

WriteRejection Rejection(const WritePolicy& policy, Partition partition, SectorRange range) {
    const auto result = policy.Check(partition, range);
    REQUIRE_FALSE(result.has_value());
    return result.error();
}

}  // namespace

// --- 5.1 Normal mode --------------------------------------------------------

TEST_CASE("write policy starts in normal mode") {
    const WritePolicy policy;
    CHECK(policy.Mode() == WriteMode::Normal);
    CHECK_FALSE(policy.UpdateSlot().has_value());
}

TEST_CASE("normal mode allows writes anywhere inside partition 4") {
    const WritePolicy policy;
    CHECK(Allowed(policy, Partition::Settings, Range(0, 1)));
    CHECK(Allowed(policy, Partition::Settings, Range(kSettingsSectors - 1, 1)));
    CHECK(Allowed(policy, Partition::Settings, Range(0, kSettingsSectors)));
    CHECK(Allowed(policy, Partition::Settings, Range(kClusterSectors, kClusterSectors)));
}

TEST_CASE("normal mode rejects every write to partitions 1 to 3") {
    const WritePolicy policy;
    for (const Partition partition : {Partition::Boot, Partition::SlotA, Partition::SlotB}) {
        CAPTURE(static_cast<int>(partition));
        CHECK(Rejection(policy, partition, Range(0, 1)) == WriteRejection::PartitionNotWritable);
        CHECK(Rejection(policy, partition, Range(kClusterSectors, kClusterSectors)) ==
              WriteRejection::PartitionNotWritable);
    }
}

TEST_CASE("normal mode rejects the boot-state sectors") {
    const WritePolicy policy;
    CHECK(Rejection(policy, Partition::Boot, BootStateA()) == WriteRejection::PartitionNotWritable);
    CHECK(Rejection(policy, Partition::Boot, BootStateB()) == WriteRejection::PartitionNotWritable);
}

// --- range checks (all modes) -----------------------------------------------

TEST_CASE("writes that reach past the end of their partition are rejected") {
    WritePolicy policy;
    CHECK(Rejection(policy, Partition::Settings, Range(kSettingsSectors, 1)) ==
          WriteRejection::BeyondPartition);
    CHECK(Rejection(policy, Partition::Settings, Range(kSettingsSectors - 1, 2)) ==
          WriteRejection::BeyondPartition);
    // first + count would overflow 32 bits and wrap into the partition.
    CHECK(Rejection(policy, Partition::Settings, Range(kClusterSectors, UINT32_MAX)) ==
          WriteRejection::BeyondPartition);

    // A boot partition sector past its end would land in slot A on the card.
    policy.EnterUpdate(Slot::B);
    CHECK(Rejection(policy, Partition::Boot, Range(kBootSectors, 1)) ==
          WriteRejection::BeyondPartition);
    CHECK(Rejection(policy, Partition::SlotB, Range(kSlotSectors, 1)) ==
          WriteRejection::BeyondPartition);
}

TEST_CASE("empty writes are rejected") {
    const WritePolicy policy;
    CHECK(Rejection(policy, Partition::Settings, Range(0, 0)) == WriteRejection::EmptyRange);
}

// --- 5.2 Update mode --------------------------------------------------------

TEST_CASE("update mode allows the inactive slot and rejects the active one") {
    WritePolicy policy;
    SUBCASE("slot A active, update into slot B") {
        policy.EnterUpdate(Slot::B);
        CHECK(policy.Mode() == WriteMode::Update);
        CHECK(policy.UpdateSlot() == Slot::B);
        CHECK(Allowed(policy, Partition::SlotB, Range(0, kSlotSectors)));
        CHECK(Rejection(policy, Partition::SlotA, Range(0, 1)) ==
              WriteRejection::PartitionNotWritable);
    }
    SUBCASE("slot B active, update into slot A") {
        policy.EnterUpdate(Slot::A);
        CHECK(policy.UpdateSlot() == Slot::A);
        CHECK(Allowed(policy, Partition::SlotA, Range(kClusterSectors, kClusterSectors)));
        CHECK(Rejection(policy, Partition::SlotB, Range(0, 1)) ==
              WriteRejection::PartitionNotWritable);
    }
}

TEST_CASE("update mode keeps partition 4 writable") {
    WritePolicy policy;
    policy.EnterUpdate(Slot::B);
    CHECK(Allowed(policy, Partition::Settings, Range(0, 1)));
}

TEST_CASE("update mode allows exactly the two boot-state sectors on partition 1") {
    WritePolicy policy;
    policy.EnterUpdate(Slot::B);
    CHECK(Allowed(policy, Partition::Boot, BootStateA()));
    CHECK(Allowed(policy, Partition::Boot, BootStateB()));
}

TEST_CASE("update mode rejects every other sector of partition 1") {
    WritePolicy policy;
    policy.EnterUpdate(Slot::B);
    const std::uint32_t copyA = pedal::kBootStateSectorA.value;
    const std::uint32_t copyB = pedal::kBootStateSectorB.value;

    SUBCASE("FAT32 boot sector, FSInfo and backups") {
        for (std::uint32_t sector = 0; sector <= pedal::kLastFat32BootSector; ++sector) {
            CAPTURE(sector);
            CHECK(Rejection(policy, Partition::Boot, Range(sector, 1)) ==
                  WriteRejection::NotBootStateSector);
        }
    }
    SUBCASE("FAT and data region (config.txt, kernel8.img)") {
        CHECK(Rejection(policy, Partition::Boot, Range(pedal::kBootReservedSectors, 1)) ==
              WriteRejection::NotBootStateSector);
        CHECK(Rejection(policy, Partition::Boot, Range(kBootSectors - 1, 1)) ==
              WriteRejection::NotBootStateSector);
    }
    SUBCASE("neighbours of the boot-state sectors") {
        CHECK(Rejection(policy, Partition::Boot, Range(copyA - 1, 1)) ==
              WriteRejection::NotBootStateSector);
        CHECK(Rejection(policy, Partition::Boot, Range(copyA + 1, 1)) ==
              WriteRejection::NotBootStateSector);
        CHECK(Rejection(policy, Partition::Boot, Range(copyB + 1, 1)) ==
              WriteRejection::NotBootStateSector);
    }
    SUBCASE("ranges that include a boot-state sector plus more") {
        CHECK(Rejection(policy, Partition::Boot, Range(copyA, 2)) ==
              WriteRejection::NotBootStateSector);
        CHECK(Rejection(policy, Partition::Boot, Range(copyA - 1, 2)) ==
              WriteRejection::NotBootStateSector);
        CHECK(Rejection(policy, Partition::Boot, Range(copyA, copyB - copyA + 1)) ==
              WriteRejection::NotBootStateSector);
    }
}

// --- Trial mode -------------------------------------------------------------

TEST_CASE("trial mode allows partition 4 and the boot-state sectors") {
    WritePolicy policy;
    policy.EnterTrial();
    CHECK(policy.Mode() == WriteMode::Trial);
    CHECK_FALSE(policy.UpdateSlot().has_value());
    CHECK(Allowed(policy, Partition::Settings, Range(0, 1)));
    CHECK(Allowed(policy, Partition::Boot, BootStateA()));
    CHECK(Allowed(policy, Partition::Boot, BootStateB()));
}

TEST_CASE("trial mode protects both slots, including the rollback target") {
    WritePolicy policy;
    policy.EnterTrial();
    CHECK(Rejection(policy, Partition::SlotA, Range(0, 1)) == WriteRejection::PartitionNotWritable);
    CHECK(Rejection(policy, Partition::SlotB, Range(0, 1)) == WriteRejection::PartitionNotWritable);
}

TEST_CASE("trial mode rejects every other sector of partition 1") {
    WritePolicy policy;
    policy.EnterTrial();
    CHECK(Rejection(policy, Partition::Boot, Range(0, 1)) == WriteRejection::NotBootStateSector);
    CHECK(Rejection(policy, Partition::Boot, Range(pedal::kBootReservedSectors, 1)) ==
          WriteRejection::NotBootStateSector);
    CHECK(Rejection(policy, Partition::Boot, Range(pedal::kBootStateSectorA.value, 2)) ==
          WriteRejection::NotBootStateSector);
}

TEST_CASE("an update started during a trial replaces the trial permissions") {
    WritePolicy policy;
    policy.EnterTrial();
    policy.EnterUpdate(Slot::A);
    CHECK(policy.Mode() == WriteMode::Update);
    CHECK(Allowed(policy, Partition::SlotA, Range(0, 1)));
    CHECK(Rejection(policy, Partition::SlotB, Range(0, 1)) == WriteRejection::PartitionNotWritable);
}

// --- 5.3 mode switching -----------------------------------------------------

TEST_CASE("returning to normal mode closes the update permissions") {
    WritePolicy policy;
    policy.EnterUpdate(Slot::B);
    REQUIRE(Allowed(policy, Partition::SlotB, Range(0, 1)));
    policy.EnterNormal();
    CHECK(policy.Mode() == WriteMode::Normal);
    CHECK_FALSE(policy.UpdateSlot().has_value());
    CHECK(Rejection(policy, Partition::SlotB, Range(0, 1)) == WriteRejection::PartitionNotWritable);
    CHECK(Rejection(policy, Partition::Boot, BootStateA()) == WriteRejection::PartitionNotWritable);
}

TEST_CASE("confirming the trial returns to normal mode") {
    WritePolicy policy;
    policy.EnterTrial();
    policy.EnterNormal();
    CHECK(policy.Mode() == WriteMode::Normal);
    CHECK(Rejection(policy, Partition::Boot, BootStateA()) == WriteRejection::PartitionNotWritable);
}

TEST_CASE("a new update can target the other slot") {
    WritePolicy policy;
    policy.EnterUpdate(Slot::B);
    policy.EnterUpdate(Slot::A);
    CHECK(Allowed(policy, Partition::SlotA, Range(0, 1)));
    CHECK(Rejection(policy, Partition::SlotB, Range(0, 1)) == WriteRejection::PartitionNotWritable);
}

// --- partition geometry (limits.h) ------------------------------------------

TEST_CASE("partition sizes follow the fixed card layout") {
    constexpr std::uint32_t kSectorsPerMiB = pedal::kMiB / pedal::kSectorSize;
    CHECK(pedal::PartitionSectors(Partition::Boot) == 64 * kSectorsPerMiB);
    CHECK(pedal::PartitionSectors(Partition::SlotA) == 64 * kSectorsPerMiB);
    CHECK(pedal::PartitionSectors(Partition::SlotB) == 64 * kSectorsPerMiB);
    CHECK(pedal::PartitionSectors(Partition::Settings) == 256 * kSectorsPerMiB);
    CHECK(pedal::SlotPartition(Slot::A) == Partition::SlotA);
    CHECK(pedal::SlotPartition(Slot::B) == Partition::SlotB);
}

TEST_CASE("write rejections have names for the log") {
    using pedal::WriteRejection;
    for (const WriteRejection rejection :
         {WriteRejection::EmptyRange, WriteRejection::BeyondPartition,
          WriteRejection::PartitionNotWritable, WriteRejection::NotBootStateSector}) {
        CHECK(std::string_view(pedal::WriteRejectionName(rejection)) != "?");
    }
}
