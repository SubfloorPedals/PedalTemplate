/*
 *  limits.h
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

// Limits and fixed locations shared by the bootloader, the framework, the
// image tool and the host tests. Freestanding: no allocation, no Circle.

#pragma once

#include <cstdint>

namespace pedal {

inline constexpr std::uint32_t kKiB = 1024;
inline constexpr std::uint32_t kMiB = 1024 * kKiB;

// Maximum size of app.bin (and kernel8.img) in MiB: bootloader load buffer and
// update size check (design D3, D5). This line is the single source of truth:
// the top-level Makefile reads it and passes it to circle-stdlib's configure
// (--kernel-max-size), which compiles Circle with -DKERNEL_MAX_SIZE.
inline constexpr std::uint32_t kKernelMaxSizeMb = 4;

inline constexpr std::uint32_t kKernelMaxSize = kKernelMaxSizeMb * kMiB;

// Circle requires the kernel size limit to be a multiple of 16 KiB.
inline constexpr std::uint32_t kKernelSizeGranularity = 16 * kKiB;
static_assert(kKernelMaxSize % kKernelSizeGranularity == 0,
              "KERNEL_MAX_SIZE must be a multiple of 16 KiB");

// Circle defines KERNEL_MAX_SIZE as a macro on the compiler command line; it
// must match, or the bootloader and the app disagree on the image size limit.
#ifdef KERNEL_MAX_SIZE
static_assert(KERNEL_MAX_SIZE == kKernelMaxSize,
              "Circle was configured with a different KERNEL_MAX_SIZE than "
              "pedal::kKernelMaxSizeMb; rerun `make circle-stdlib`");
#endif

inline constexpr std::uint32_t kSectorSize = 512;

// MBR partitions; the value is the 1-based partition number (design D2).
enum class Partition : std::uint8_t {
    Boot = 1,
    SlotA = 2,
    SlotB = 3,
    Settings = 4,
};

// Fixed partition sizes (sd-card-layout spec); partition 4 is never grown.
inline constexpr std::uint32_t kBootPartitionSize = 64 * kMiB;
inline constexpr std::uint32_t kSlotPartitionSize = 64 * kMiB;
inline constexpr std::uint32_t kSettingsPartitionSize = 256 * kMiB;

// Size of a partition in sectors. Partition-relative sectors at or beyond this
// lie in the next partition (or unallocated space) on the card.
constexpr std::uint32_t PartitionSectors(Partition partition) {
    switch (partition) {
        case Partition::Boot:
            return kBootPartitionSize / kSectorSize;
        case Partition::SlotA:
        case Partition::SlotB:
            return kSlotPartitionSize / kSectorSize;
        case Partition::Settings:
            return kSettingsPartitionSize / kSectorSize;
    }
    return 0;  // not reached: every enumerator is handled above
}

static_assert(kKernelMaxSize <= kSlotPartitionSize, "app.bin must fit into a slot partition");

// Sector number relative to the start of a partition.
struct PartitionSector {
    std::uint32_t value;

    friend constexpr bool operator==(PartitionSector, PartitionSector) = default;
};

// Partition 1 is formatted with an enlarged FAT32 reserved region. The two
// boot-state copies lie inside it, 4 MiB apart (different SD allocation units)
// and outside every FAT structure (boot sector, FSInfo and backups use 0, 1, 6, 7).
inline constexpr std::uint32_t kBootReservedSectors = 8 * kMiB / kSectorSize;
inline constexpr PartitionSector kBootStateSectorA{.value = 1 * kMiB / kSectorSize};
inline constexpr PartitionSector kBootStateSectorB{.value = 5 * kMiB / kSectorSize};

// Highest sector used by the FAT32 boot structures (boot sector, FSInfo, backups).
inline constexpr std::uint32_t kLastFat32BootSector = 7;
// Distance between the copies, so that they lie in different SD allocation units.
inline constexpr std::uint32_t kBootStateCopyDistance = 4 * kMiB;

static_assert(kBootStateSectorA.value > kLastFat32BootSector &&
                  kBootStateSectorB.value > kLastFat32BootSector,
              "boot-state copies must not overlap the FAT32 boot sectors");
static_assert(kBootStateSectorA.value < kBootReservedSectors &&
                  kBootStateSectorB.value < kBootReservedSectors,
              "boot-state copies must lie inside the reserved region");
static_assert((kBootStateSectorB.value - kBootStateSectorA.value) * kSectorSize ==
                  kBootStateCopyDistance,
              "boot-state copies must be 4 MiB apart");

// Each boot-state copy occupies one sector (the 64-byte record, zero padded).
inline constexpr std::uint32_t kBootStateCopySectors = 1;

static_assert(kBootReservedSectors <= kBootPartitionSize / kSectorSize,
              "the reserved region must fit into partition 1");

// Settings document limits on partition 4 (settings-storage spec, design D14).
// Build-time settings: a save that would exceed either is rejected.
inline constexpr std::uint32_t kMaxPresets = 32;
inline constexpr std::uint32_t kMaxSettingsDocumentSize = 64 * kKiB;
// Longest preset name in bytes (UTF-8); a preset needs a name.
inline constexpr std::uint32_t kMaxPresetNameLength = 64;

}  // namespace pedal
