/*
 *  sd_layout.cpp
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

#include <pedal/sd_layout.h>

#include <algorithm>
#include <ranges>

namespace pedal {

namespace {

constexpr unsigned kBitsPerByte = 8;

// Both the MBR and a FAT boot sector end with this signature (bytes 55 AA).
constexpr std::size_t kOffsetBootSignature = 510;
constexpr std::uint16_t kBootSignature = 0xAA55;

// MBR layout.
constexpr std::size_t kOffsetDiskSignature = 440;
constexpr std::size_t kOffsetPartitionTable = 446;
constexpr std::size_t kPartitionEntrySize = 16;
constexpr std::size_t kEntryOffsetChsFirst = 1;
constexpr std::size_t kEntryOffsetType = 4;
constexpr std::size_t kEntryOffsetChsLast = 5;
constexpr std::size_t kEntryOffsetFirstSector = 8;
constexpr std::size_t kEntryOffsetSectors = 12;
// CHS fields of a partition addressed by LBA only (cylinder 1023, head 254,
// sector 63): firmware and operating systems use the LBA fields.
constexpr std::array<std::uint8_t, 3> kChsLbaOnly{0xFE, 0xFF, 0xFF};

// FAT32 boot sector (BIOS parameter block) layout.
constexpr std::size_t kOffsetBytesPerSector = 11;
constexpr std::size_t kOffsetSectorsPerCluster = 13;
constexpr std::size_t kOffsetReservedSectors = 14;
constexpr std::size_t kOffsetFatCount = 16;
constexpr std::size_t kOffsetRootEntries = 17;
constexpr std::size_t kOffsetTotalSectors16 = 19;
constexpr std::size_t kOffsetFatSectors16 = 22;
constexpr std::size_t kOffsetTotalSectors32 = 32;
constexpr std::size_t kOffsetFatSectors32 = 36;

template <typename T>
constexpr T LoadLe(std::span<const std::uint8_t> bytes) {
    T value = 0;
    for (const std::uint8_t byte : std::views::reverse(bytes)) {
        value = static_cast<T>((value << kBitsPerByte) | byte);
    }
    return value;
}

template <typename T>
constexpr T LoadLeAt(ConstSectorSpan sector, std::size_t offset) {
    return LoadLe<T>(sector.subspan(offset, sizeof(T)));
}

template <typename T>
constexpr void StoreLeAt(std::span<std::uint8_t, kSectorSize> sector, std::size_t offset, T value) {
    for (std::uint8_t& byte : sector.subspan(offset, sizeof(T))) {
        byte = static_cast<std::uint8_t>(value);
        value = static_cast<T>(value >> kBitsPerByte);
    }
}

constexpr std::size_t EntryOffset(Partition partition) {
    return kOffsetPartitionTable +
           ((static_cast<std::size_t>(partition) - 1) * kPartitionEntrySize);
}

constexpr bool IsPowerOfTwo(std::uint32_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

constexpr bool IsBootStateSector(std::uint32_t sector) {
    return sector == kBootStateSectorA.value || sector == kBootStateSectorB.value;
}

constexpr std::array kPartitions{Partition::Boot, Partition::SlotA, Partition::SlotB,
                                 Partition::Settings};
static_assert(kPartitions.size() == kPartitionCount);

}  // namespace

Sector EncodeMbr(std::uint32_t diskSignature) noexcept {
    Sector mbr{};
    StoreLeAt(mbr, kOffsetDiskSignature, diskSignature);
    for (const Partition partition : kPartitions) {
        const std::size_t entry = EntryOffset(partition);
        const PartitionExtent extent = ExpectedExtent(partition);
        std::ranges::copy(kChsLbaOnly,
                          std::span{mbr}.subspan(entry + kEntryOffsetChsFirst).begin());
        StoreLeAt(mbr, entry + kEntryOffsetType, kMbrTypeFat32Lba);
        std::ranges::copy(kChsLbaOnly, std::span{mbr}.subspan(entry + kEntryOffsetChsLast).begin());
        StoreLeAt(mbr, entry + kEntryOffsetFirstSector, extent.firstSector);
        StoreLeAt(mbr, entry + kEntryOffsetSectors, extent.sectors);
    }
    StoreLeAt(mbr, kOffsetBootSignature, kBootSignature);
    return mbr;
}

std::expected<void, LayoutFault> CheckPartitionTable(ConstSectorSpan mbr) noexcept {
    if (LoadLeAt<std::uint16_t>(mbr, kOffsetBootSignature) != kBootSignature) {
        return std::unexpected(
            LayoutFault{.error = LayoutError::MissingSignature, .partition = std::nullopt});
    }
    for (const Partition partition : kPartitions) {
        const std::size_t entry = EntryOffset(partition);
        const PartitionExtent expected = ExpectedExtent(partition);
        const auto type = LoadLeAt<std::uint8_t>(mbr, entry + kEntryOffsetType);
        if (type != kMbrTypeFat32Lba && type != kMbrTypeFat32Chs) {
            return std::unexpected(
                LayoutFault{.error = LayoutError::WrongType, .partition = partition});
        }
        if (LoadLeAt<std::uint32_t>(mbr, entry + kEntryOffsetFirstSector) != expected.firstSector) {
            return std::unexpected(
                LayoutFault{.error = LayoutError::WrongStart, .partition = partition});
        }
        if (LoadLeAt<std::uint32_t>(mbr, entry + kEntryOffsetSectors) != expected.sectors) {
            return std::unexpected(
                LayoutFault{.error = LayoutError::WrongSize, .partition = partition});
        }
    }
    return {};
}

std::expected<Fat32Volume, VolumeError> CheckPartitionVolume(Partition partition,
                                                             ConstSectorSpan bootSector) noexcept {
    if (LoadLeAt<std::uint16_t>(bootSector, kOffsetBootSignature) != kBootSignature) {
        return std::unexpected(VolumeError::MissingSignature);
    }
    if (LoadLeAt<std::uint16_t>(bootSector, kOffsetBytesPerSector) != kSectorSize) {
        return std::unexpected(VolumeError::BadSectorSize);
    }
    Fat32Volume volume{
        .reservedSectors = LoadLeAt<std::uint16_t>(bootSector, kOffsetReservedSectors),
        .fatCount = LoadLeAt<std::uint8_t>(bootSector, kOffsetFatCount),
        .fatSectors = LoadLeAt<std::uint32_t>(bootSector, kOffsetFatSectors32),
        .sectorsPerCluster = LoadLeAt<std::uint8_t>(bootSector, kOffsetSectorsPerCluster),
        .totalSectors = LoadLeAt<std::uint32_t>(bootSector, kOffsetTotalSectors32),
    };
    if (!IsPowerOfTwo(volume.sectorsPerCluster)) {
        return std::unexpected(VolumeError::BadClusterSize);
    }
    // FAT12/16 keep these in their 16-bit fields and have a fixed root
    // directory; FAT32 leaves them zero.
    if (LoadLeAt<std::uint16_t>(bootSector, kOffsetRootEntries) != 0 ||
        LoadLeAt<std::uint16_t>(bootSector, kOffsetTotalSectors16) != 0 ||
        LoadLeAt<std::uint16_t>(bootSector, kOffsetFatSectors16) != 0) {
        return std::unexpected(VolumeError::NotFat32);
    }
    // 64-bit, so that corrupt FAT sizes cannot wrap around.
    const std::uint64_t systemSectors =
        volume.reservedSectors + (std::uint64_t{volume.fatCount} * volume.fatSectors);
    if (volume.reservedSectors == 0 || volume.fatCount == 0 || volume.fatSectors == 0 ||
        systemSectors >= volume.totalSectors) {
        return std::unexpected(VolumeError::BadGeometry);
    }
    volume.clusterCount = static_cast<std::uint32_t>((volume.totalSectors - systemSectors) /
                                                     volume.sectorsPerCluster);
    if (volume.clusterCount < kMinFat32Clusters) {
        return std::unexpected(VolumeError::NotFat32);
    }
    if (volume.totalSectors != PartitionSectors(partition)) {
        return std::unexpected(VolumeError::SizeMismatch);
    }
    if (partition == Partition::Boot && volume.reservedSectors < kBootReservedSectors) {
        return std::unexpected(VolumeError::ReservedTooSmall);
    }
    return volume;
}

std::optional<PartitionSector> FindForeignReservedData(
    std::span<const std::uint8_t> reservedRegion) noexcept {
    const std::size_t sectors = reservedRegion.size() / kSectorSize;
    for (std::size_t sector = kLastFat32BootSector + 1; sector < sectors; ++sector) {
        const auto index = static_cast<std::uint32_t>(sector);
        if (IsBootStateSector(index)) {
            continue;
        }
        const auto bytes = reservedRegion.subspan(sector * kSectorSize, kSectorSize);
        if (std::ranges::any_of(bytes, [](std::uint8_t byte) { return byte != 0; })) {
            return PartitionSector{.value = index};
        }
    }
    return std::nullopt;
}

const char* LayoutErrorName(LayoutError error) noexcept {
    switch (error) {
        case LayoutError::MissingSignature:
            return "no MBR signature";
        case LayoutError::WrongType:
            return "partition missing or not FAT32";
        case LayoutError::WrongStart:
            return "partition at the wrong start sector";
        case LayoutError::WrongSize:
            return "partition of the wrong size";
    }
    return "?";  // not reached: every enumerator is handled above
}

const char* VolumeErrorName(VolumeError error) noexcept {
    switch (error) {
        case VolumeError::MissingSignature:
            return "no boot sector signature";
        case VolumeError::BadSectorSize:
            return "unsupported sector size";
        case VolumeError::BadClusterSize:
            return "invalid cluster size";
        case VolumeError::BadGeometry:
            return "invalid geometry";
        case VolumeError::NotFat32:
            return "not FAT32";
        case VolumeError::SizeMismatch:
            return "file system does not fill the partition";
        case VolumeError::ReservedTooSmall:
            return "reserved region too small for the boot state";
    }
    return "?";  // not reached: every enumerator is handled above
}

}  // namespace pedal
