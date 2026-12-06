/*
 *  sd_layout.h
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

// SD card layout (sd-card-layout spec, design D2): where the four partitions
// lie, the MBR that describes them, and the checks of the MBR and of each
// partition's FAT32 boot sector. The image tool writes and checks the layout
// with these; the firmware can use the same checks before it writes anything.
//
// Freestanding: fixed-width integers and freestanding headers only, no
// allocation, no exceptions. Sector I/O stays with the caller.

#pragma once

#include <pedal/limits.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace pedal {

inline constexpr std::size_t kPartitionCount = 4;

// Every partition starts on a 4 MiB boundary (SD allocation unit).
inline constexpr std::uint32_t kPartitionAlignment = 4 * kMiB;
inline constexpr std::uint32_t kPartitionAlignmentSectors = kPartitionAlignment / kSectorSize;

// Absolute sectors of one partition on the card.
struct PartitionExtent {
    std::uint32_t firstSector = 0;
    std::uint32_t sectors = 0;

    [[nodiscard]] constexpr std::uint32_t EndSector() const { return firstSector + sectors; }

    friend constexpr bool operator==(const PartitionExtent&, const PartitionExtent&) = default;
};

// The partitions follow each other in MBR order, each at the first 4 MiB
// boundary after the previous one; partition 1 starts at the first boundary
// after the MBR.
constexpr PartitionExtent ExpectedExtent(Partition partition) {
    std::uint32_t first = kPartitionAlignmentSectors;
    for (std::uint8_t number = 1; number < static_cast<std::uint8_t>(partition); ++number) {
        const std::uint32_t end = first + PartitionSectors(static_cast<Partition>(number));
        first = (end + kPartitionAlignmentSectors - 1) / kPartitionAlignmentSectors *
                kPartitionAlignmentSectors;
    }
    return PartitionExtent{.firstSector = first, .sectors = PartitionSectors(partition)};
}

// Size of a card image: up to the end of partition 4. The rest of a larger
// card stays unallocated.
inline constexpr std::uint32_t kImageSectors = ExpectedExtent(Partition::Settings).EndSector();

static_assert(ExpectedExtent(Partition::Boot).firstSector % kPartitionAlignmentSectors == 0 &&
                  ExpectedExtent(Partition::SlotA).firstSector % kPartitionAlignmentSectors == 0 &&
                  ExpectedExtent(Partition::SlotB).firstSector % kPartitionAlignmentSectors == 0 &&
                  ExpectedExtent(Partition::Settings).firstSector % kPartitionAlignmentSectors == 0,
              "every partition must start on a 4 MiB boundary");

// --- MBR ----------------------------------------------------------------------

using Sector = std::array<std::uint8_t, kSectorSize>;
using ConstSectorSpan = std::span<const std::uint8_t, kSectorSize>;

// Partition types the layout accepts: FAT32 with LBA addressing (written by
// the image tool) and FAT32 with CHS addressing (written by some host tools).
inline constexpr std::uint8_t kMbrTypeFat32Lba = 0x0C;
inline constexpr std::uint8_t kMbrTypeFat32Chs = 0x0B;

// The MBR of a card image: no boot code, the given disk signature, and the
// four partitions of ExpectedExtent as type kMbrTypeFat32Lba.
[[nodiscard]] Sector EncodeMbr(std::uint32_t diskSignature) noexcept;

enum class LayoutError : std::uint8_t {
    MissingSignature,  // no 0x55AA at the end of the sector: not an MBR
    WrongType,         // a partition is missing or not FAT32
    WrongStart,        // a partition does not start where ExpectedExtent says
    WrongSize,         // a partition is not exactly its fixed size
};

struct LayoutFault {
    LayoutError error = LayoutError::MissingSignature;
    std::optional<Partition> partition;  // nothing for MissingSignature

    friend constexpr bool operator==(const LayoutFault&, const LayoutFault&) = default;
};

// Checks that the MBR describes exactly the expected four FAT32 partitions;
// reports the first difference.
[[nodiscard]] std::expected<void, LayoutFault> CheckPartitionTable(ConstSectorSpan mbr) noexcept;

// --- FAT32 volumes --------------------------------------------------------------

// FatFs, the Pi firmware and Microsoft's specification decide the FAT type by
// the cluster count alone: up to 65525 clusters is FAT16, whatever the boot
// sector claims.
inline constexpr std::uint32_t kMinFat32Clusters = 65526;

struct Fat32Volume {
    std::uint32_t reservedSectors = 0;
    std::uint32_t fatCount = 0;
    std::uint32_t fatSectors = 0;  // per FAT
    std::uint32_t sectorsPerCluster = 0;
    std::uint32_t totalSectors = 0;
    std::uint32_t clusterCount = 0;

    // First sector of the data region (cluster 2), relative to the partition.
    [[nodiscard]] constexpr std::uint32_t FirstDataSector() const {
        return reservedSectors + (fatCount * fatSectors);
    }
};

enum class VolumeError : std::uint8_t {
    MissingSignature,  // no 0x55AA at the end of the boot sector
    BadSectorSize,     // bytes per sector other than kSectorSize
    BadClusterSize,    // sectors per cluster not a power of two
    BadGeometry,       // no reserved sectors, no FAT, or no room for data
    NotFat32,          // FAT12/16 fields set, or too few clusters for FAT32
    SizeMismatch,      // the file system does not fill exactly its partition
    ReservedTooSmall,  // partition 1: the boot-state copies would not be reserved
};

// Decodes a partition's boot sector and checks it against the partition: a
// FAT32 volume of exactly the partition's size; on partition 1 with at least
// kBootReservedSectors reserved sectors, so the boot-state copies belong to
// no FAT structure and no file.
[[nodiscard]] std::expected<Fat32Volume, VolumeError> CheckPartitionVolume(
    Partition partition, ConstSectorSpan bootSector) noexcept;

// Partition 1's reserved region holds only the FAT32 boot sectors (0 to
// kLastFat32BootSector) and the two boot-state copies. Given the region's
// bytes (whole sectors from sector 0), returns the first other sector that is
// not all zero, or nothing.
[[nodiscard]] std::optional<PartitionSector> FindForeignReservedData(
    std::span<const std::uint8_t> reservedRegion) noexcept;

// Names for the log.
[[nodiscard]] const char* LayoutErrorName(LayoutError error) noexcept;
[[nodiscard]] const char* VolumeErrorName(VolumeError error) noexcept;

}  // namespace pedal
