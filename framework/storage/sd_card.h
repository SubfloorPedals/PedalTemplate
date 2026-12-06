/*
 *  sd_card.h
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

// The SD card of the app (design D2, D9): the one way to its sectors. FatFs
// (storage/fatfs/diskio.cpp) and the boot-state store both read and write
// through it, so every write passes two gates:
//   1. the card layout, checked once at startup: the MBR must describe the
//      four expected partitions (sd-card-layout spec, "unexpected layout"),
//      and the partition's FAT32 boot sector must match it; otherwise nothing
//      is ever written to that partition (to none, for a wrong MBR);
//   2. pedal::WritePolicy for the current mode.
// Rejected writes are logged.
//
// Core 0 only; not reentrant.

#pragma once

#include <circle/device.h>
#include <circle/types.h>
#include <pedal/limits.h>
#include <pedal/sd_layout.h>
#include <pedal/update_session.h>
#include <pedal/write_policy.h>

#include <array>
#include <cstdint>
#include <span>

class CSdCard {
public:
    CSdCard();
    ~CSdCard();
    CSdCard(const CSdCard&) = delete;
    CSdCard& operator=(const CSdCard&) = delete;
    CSdCard(CSdCard&&) = delete;
    CSdCard& operator=(CSdCard&&) = delete;

    // Call after the EMMC device has been initialized. Finds the partition
    // devices and checks the layout; logs every fault. False when partition 4
    // cannot be used.
    bool Initialize();

    // The partition's device exists and its layout was confirmed.
    [[nodiscard]] bool Usable(pedal::Partition partition) const;

    // Reads whole sectors, partition-relative.
    bool Read(pedal::Partition partition, pedal::PartitionSector first,
              std::span<std::uint8_t> buffer);

    // Writes whole sectors, partition-relative, if the layout and the write
    // policy allow it.
    pedal::StorageResult Write(pedal::Partition partition, pedal::PartitionSector first,
                               std::span<const std::uint8_t> data);

    // The write mode; the update and trial code switch it.
    [[nodiscard]] pedal::WritePolicy& Policy() { return m_Policy; }

    // The instance, for FatFs's C callbacks.
    [[nodiscard]] static CSdCard* Get() { return s_pThis; }

private:
    bool CheckLayout(CDevice* disk);
    [[nodiscard]] CDevice* Device(pedal::Partition partition) const;
    bool ReadSectors(CDevice* device, std::uint32_t sector, std::span<std::uint8_t> buffer);
    bool WriteSectors(CDevice* device, std::uint32_t sector, std::span<const std::uint8_t> data);

    std::array<CDevice*, pedal::kPartitionCount> m_Devices{};
    std::array<bool, pedal::kPartitionCount> m_Usable{};
    pedal::WritePolicy m_Policy;

    // The EMMC driver transfers whole words; FatFs may pass unaligned buffers
    // (inside FIL and FATFS objects). Such transfers bounce through here.
    alignas(8) std::array<u8, pedal::kSectorSize> m_Bounce{};

    static CSdCard* s_pThis;
};
