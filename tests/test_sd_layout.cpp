/*
 *  test_sd_layout.cpp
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
#include <pedal/sd_layout.h>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

using pedal::CheckPartitionTable;
using pedal::CheckPartitionVolume;
using pedal::EncodeMbr;
using pedal::ExpectedExtent;
using pedal::LayoutError;
using pedal::LayoutFault;
using pedal::Partition;
using pedal::PartitionExtent;
using pedal::Sector;
using pedal::VolumeError;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): MiB counts and on-disk offsets read better
// inline
namespace {

constexpr unsigned kBitsPerByte = 8;
constexpr std::uint32_t kSectorsPerMiB = 2048;
constexpr std::uint32_t kDiskSignature = 0x1234'5678;

constexpr std::size_t kOffsetPartitionTable = 446;
constexpr std::size_t kEntrySize = 16;
constexpr std::size_t kEntryType = 4;
constexpr std::size_t kEntryFirstSector = 8;
constexpr std::size_t kEntrySectors = 12;

void Store32(Sector& sector, std::size_t offset, std::uint32_t value) {
    for (std::size_t i = 0; i < sizeof value; ++i) {
        sector.at(offset + i) = static_cast<std::uint8_t>(value >> (kBitsPerByte * i));
    }
}

void Store16(Sector& sector, std::size_t offset, std::uint16_t value) {
    sector.at(offset) = static_cast<std::uint8_t>(value);
    sector.at(offset + 1) = static_cast<std::uint8_t>(value >> kBitsPerByte);
}

std::uint32_t Load32(const Sector& sector, std::size_t offset) {
    std::uint32_t value = 0;
    for (std::size_t i = sizeof value; i-- > 0;) {
        value = (value << kBitsPerByte) | sector.at(offset + i);
    }
    return value;
}

std::size_t Entry(Partition partition) {
    return kOffsetPartitionTable + ((static_cast<std::size_t>(partition) - 1) * kEntrySize);
}

// A FAT32 boot sector as mformat writes it for a partition of the layout.
struct BootSectorFields {
    std::uint16_t bytesPerSector = 512;
    std::uint8_t sectorsPerCluster = 1;
    std::uint16_t reservedSectors = 32;
    std::uint8_t fatCount = 2;
    std::uint16_t rootEntries = 0;
    std::uint16_t totalSectors16 = 0;
    std::uint16_t fatSectors16 = 0;
    std::uint32_t totalSectors = 0;
    std::uint32_t fatSectors = 1024;
    bool signature = true;
};

Sector BootSector(const BootSectorFields& fields) {
    constexpr std::size_t kBytesPerSector = 11;
    constexpr std::size_t kSectorsPerCluster = 13;
    constexpr std::size_t kReserved = 14;
    constexpr std::size_t kFatCount = 16;
    constexpr std::size_t kRootEntries = 17;
    constexpr std::size_t kTotal16 = 19;
    constexpr std::size_t kFat16 = 22;
    constexpr std::size_t kTotal32 = 32;
    constexpr std::size_t kFat32 = 36;
    constexpr std::size_t kSignature = 510;
    constexpr std::uint16_t kSignatureValue = 0xAA55;

    Sector sector{};
    Store16(sector, kBytesPerSector, fields.bytesPerSector);
    sector.at(kSectorsPerCluster) = fields.sectorsPerCluster;
    Store16(sector, kReserved, fields.reservedSectors);
    sector.at(kFatCount) = fields.fatCount;
    Store16(sector, kRootEntries, fields.rootEntries);
    Store16(sector, kTotal16, fields.totalSectors16);
    Store16(sector, kFat16, fields.fatSectors16);
    Store32(sector, kTotal32, fields.totalSectors);
    Store32(sector, kFat32, fields.fatSectors);
    if (fields.signature) {
        Store16(sector, kSignature, kSignatureValue);
    }
    return sector;
}

BootSectorFields SlotFields() {
    return BootSectorFields{.totalSectors = pedal::PartitionSectors(Partition::SlotA)};
}

BootSectorFields BootFields() {
    BootSectorFields fields{
        .reservedSectors = static_cast<std::uint16_t>(pedal::kBootReservedSectors),
        .totalSectors = pedal::PartitionSectors(Partition::Boot)};
    return fields;
}

}  // namespace

TEST_CASE("partitions lie on 4 MiB boundaries with sizes 64, 64, 64 and 256 MiB") {
    CHECK(ExpectedExtent(Partition::Boot) ==
          PartitionExtent{.firstSector = 4 * kSectorsPerMiB, .sectors = 64 * kSectorsPerMiB});
    CHECK(ExpectedExtent(Partition::SlotA) ==
          PartitionExtent{.firstSector = 68 * kSectorsPerMiB, .sectors = 64 * kSectorsPerMiB});
    CHECK(ExpectedExtent(Partition::SlotB) ==
          PartitionExtent{.firstSector = 132 * kSectorsPerMiB, .sectors = 64 * kSectorsPerMiB});
    CHECK(ExpectedExtent(Partition::Settings) ==
          PartitionExtent{.firstSector = 196 * kSectorsPerMiB, .sectors = 256 * kSectorsPerMiB});
    CHECK(pedal::kImageSectors == 452 * kSectorsPerMiB);
}

TEST_CASE("the encoded MBR passes the partition table check") {
    const Sector mbr = EncodeMbr(kDiskSignature);
    CHECK(CheckPartitionTable(mbr).has_value());
    CHECK(Load32(mbr, 440) == kDiskSignature);
    for (const Partition partition :
         {Partition::Boot, Partition::SlotA, Partition::SlotB, Partition::Settings}) {
        CAPTURE(static_cast<int>(partition));
        CHECK(mbr.at(Entry(partition) + kEntryType) == pedal::kMbrTypeFat32Lba);
        CHECK(Load32(mbr, Entry(partition) + kEntryFirstSector) ==
              ExpectedExtent(partition).firstSector);
        CHECK(Load32(mbr, Entry(partition) + kEntrySectors) == ExpectedExtent(partition).sectors);
    }
}

TEST_CASE("an MBR without signature is rejected") {
    Sector mbr = EncodeMbr(kDiskSignature);
    mbr.at(510) = 0;
    CHECK(CheckPartitionTable(mbr).error() ==
          LayoutFault{.error = LayoutError::MissingSignature, .partition = std::nullopt});
    CHECK(CheckPartitionTable(Sector{}).error().error == LayoutError::MissingSignature);
}

TEST_CASE("a missing or non-FAT32 partition is rejected") {
    Sector mbr = EncodeMbr(kDiskSignature);
    mbr.at(Entry(Partition::Settings) + kEntryType) = 0;  // fewer than four partitions
    CHECK(CheckPartitionTable(mbr).error() ==
          LayoutFault{.error = LayoutError::WrongType, .partition = Partition::Settings});

    mbr = EncodeMbr(kDiskSignature);
    mbr.at(Entry(Partition::SlotA) + kEntryType) = 0x83;  // Linux
    CHECK(CheckPartitionTable(mbr).error() ==
          LayoutFault{.error = LayoutError::WrongType, .partition = Partition::SlotA});
}

TEST_CASE("FAT32 with CHS addressing is accepted") {
    Sector mbr = EncodeMbr(kDiskSignature);
    mbr.at(Entry(Partition::Boot) + kEntryType) = pedal::kMbrTypeFat32Chs;
    CHECK(CheckPartitionTable(mbr).has_value());
}

TEST_CASE("a moved or resized partition is rejected") {
    Sector mbr = EncodeMbr(kDiskSignature);
    Store32(mbr, Entry(Partition::SlotB) + kEntryFirstSector,
            ExpectedExtent(Partition::SlotB).firstSector + 1);
    CHECK(CheckPartitionTable(mbr).error() ==
          LayoutFault{.error = LayoutError::WrongStart, .partition = Partition::SlotB});

    mbr = EncodeMbr(kDiskSignature);
    Store32(mbr, Entry(Partition::Settings) + kEntrySectors,
            0xFFFF'FFFFU);  // grown to fill the card
    CHECK(CheckPartitionTable(mbr).error() ==
          LayoutFault{.error = LayoutError::WrongSize, .partition = Partition::Settings});
}

TEST_CASE("a FAT32 volume that fills its partition is accepted") {
    const auto slot = CheckPartitionVolume(Partition::SlotA, BootSector(SlotFields()));
    REQUIRE(slot.has_value());
    CHECK(slot->FirstDataSector() == 32 + (2 * 1024));
    CHECK(slot->clusterCount ==
          pedal::PartitionSectors(Partition::SlotA) - slot->FirstDataSector());

    const auto boot = CheckPartitionVolume(Partition::Boot, BootSector(BootFields()));
    REQUIRE(boot.has_value());
    CHECK(boot->reservedSectors == pedal::kBootReservedSectors);
    CHECK(boot->FirstDataSector() > pedal::kBootStateSectorB.value);
}

TEST_CASE("boot sectors that are not FAT32 are rejected") {
    BootSectorFields fields = SlotFields();
    fields.signature = false;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::MissingSignature);

    fields = SlotFields();
    fields.bytesPerSector = 4096;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadSectorSize);

    fields = SlotFields();
    fields.sectorsPerCluster = 3;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadClusterSize);

    fields = SlotFields();
    fields.sectorsPerCluster = 0;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadClusterSize);

    fields = SlotFields();
    fields.rootEntries = 512;  // FAT16 root directory
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::NotFat32);

    fields = SlotFields();
    fields.fatSectors16 = 256;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::NotFat32);
}

TEST_CASE("a FAT32 boot sector with too few clusters counts as FAT16") {
    BootSectorFields fields = SlotFields();
    fields.sectorsPerCluster = 2;  // about 64000 clusters of 1 KiB
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::NotFat32);
}

TEST_CASE("broken geometry is rejected") {
    BootSectorFields fields = SlotFields();
    fields.reservedSectors = 0;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadGeometry);

    fields = SlotFields();
    fields.fatCount = 0;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadGeometry);

    fields = SlotFields();
    fields.fatSectors = 0;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadGeometry);

    fields = SlotFields();
    fields.fatSectors = 0xFFFF'FFFFU;  // FATs larger than the volume, no wrap-around
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::BadGeometry);
}

TEST_CASE("a volume that does not fill exactly its partition is rejected") {
    BootSectorFields fields = SlotFields();
    fields.totalSectors -= 1;
    CHECK(CheckPartitionVolume(Partition::SlotA, BootSector(fields)).error() ==
          VolumeError::SizeMismatch);
    // A slot-sized volume in the larger settings partition.
    CHECK(CheckPartitionVolume(Partition::Settings, BootSector(SlotFields())).error() ==
          VolumeError::SizeMismatch);
}

TEST_CASE("partition 1 needs the enlarged reserved region") {
    BootSectorFields fields = BootFields();
    fields.reservedSectors = 32;
    CHECK(CheckPartitionVolume(Partition::Boot, BootSector(fields)).error() ==
          VolumeError::ReservedTooSmall);
    // The slots keep the usual 32 reserved sectors.
    CHECK(CheckPartitionVolume(Partition::SlotB, BootSector(SlotFields())).has_value());
}

TEST_CASE("the reserved region may hold only boot sectors and boot-state copies") {
    std::vector<std::uint8_t> region(std::size_t{pedal::kBootReservedSectors} * pedal::kSectorSize);
    const auto sectorByte = [&region](std::uint32_t sector) -> std::uint8_t& {
        return region.at(std::size_t{sector} * pedal::kSectorSize + 100);
    };
    for (std::uint32_t sector = 0; sector <= pedal::kLastFat32BootSector; ++sector) {
        sectorByte(sector) = 1;
    }
    sectorByte(pedal::kBootStateSectorA.value) = 1;
    sectorByte(pedal::kBootStateSectorB.value) = 1;
    CHECK_FALSE(pedal::FindForeignReservedData(region).has_value());

    sectorByte(pedal::kBootReservedSectors - 1) = 1;
    CHECK(pedal::FindForeignReservedData(region) ==
          pedal::PartitionSector{.value = pedal::kBootReservedSectors - 1});

    sectorByte(pedal::kLastFat32BootSector + 1) = 1;
    CHECK(pedal::FindForeignReservedData(region) ==
          pedal::PartitionSector{.value = pedal::kLastFat32BootSector + 1});
}
TEST_CASE("layout and volume errors have names for the log") {
    using pedal::LayoutError;
    using pedal::VolumeError;
    for (const LayoutError error : {LayoutError::MissingSignature, LayoutError::WrongType,
                                    LayoutError::WrongStart, LayoutError::WrongSize}) {
        CHECK(std::string_view(pedal::LayoutErrorName(error)) != "?");
    }
    for (const VolumeError error :
         {VolumeError::MissingSignature, VolumeError::BadSectorSize, VolumeError::BadClusterSize,
          VolumeError::BadGeometry, VolumeError::NotFat32, VolumeError::SizeMismatch,
          VolumeError::ReservedTooSmall}) {
        CHECK(std::string_view(pedal::VolumeErrorName(error)) != "?");
    }
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
