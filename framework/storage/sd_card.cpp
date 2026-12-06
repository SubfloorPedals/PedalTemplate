/*
 *  sd_card.cpp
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

#include "storage/sd_card.h"

#include <circle/devicenameservice.h>
#include <circle/logger.h>
#include <circle/util.h>

#include <cstddef>
#include <expected>

using pedal::Partition;
using pedal::PartitionSector;

namespace {

constexpr const char* kFrom = "sdcard";
constexpr const char* kDiskDevice = "emmc1";
constexpr std::array<const char*, pedal::kPartitionCount> kPartitionDevices{"emmc1-1", "emmc1-2",
                                                                            "emmc1-3", "emmc1-4"};
constexpr std::uintptr_t kWordAlignMask = 3;

std::size_t Index(Partition partition) {
    return static_cast<std::size_t>(partition) - 1;
}

unsigned Number(Partition partition) {
    return static_cast<unsigned>(partition);
}

bool Aligned(const void* buffer) {
    return (reinterpret_cast<std::uintptr_t>(buffer) & kWordAlignMask) == 0;
}

constexpr std::array<Partition, pedal::kPartitionCount> kPartitions{
    Partition::Boot, Partition::SlotA, Partition::SlotB, Partition::Settings};

}  // namespace

CSdCard* CSdCard::s_pThis = nullptr;

CSdCard::CSdCard() {
    s_pThis = this;
}

CSdCard::~CSdCard() {
    s_pThis = nullptr;
}

bool CSdCard::Initialize() {
    CDeviceNameService* const names = CDeviceNameService::Get();
    CDevice* const disk = names->GetDevice(kDiskDevice, TRUE);
    if (disk == nullptr) {
        CLogger::Get()->Write(kFrom, LogError, "no SD card");
        return false;
    }
    for (const Partition partition : kPartitions) {
        m_Devices.at(Index(partition)) =
            names->GetDevice(kPartitionDevices.at(Index(partition)), TRUE);
    }
    if (!CheckLayout(disk)) {
        return false;
    }
    return Usable(Partition::Settings);
}

bool CSdCard::CheckLayout(CDevice* disk) {
    const std::span<std::uint8_t> sector{m_Bounce};
    if (!ReadSectors(disk, 0, sector)) {
        CLogger::Get()->Write(kFrom, LogError, "MBR not readable; the card stays read-only");
        return false;
    }
    const std::expected<void, pedal::LayoutFault> table =
        pedal::CheckPartitionTable(pedal::ConstSectorSpan{m_Bounce});
    if (!table.has_value()) {
        const pedal::LayoutFault& fault = table.error();
        CLogger::Get()->Write(kFrom, LogError,
                              "unexpected card layout: %s (partition %u); the card stays read-only",
                              pedal::LayoutErrorName(fault.error),
                              fault.partition.has_value() ? Number(*fault.partition) : 0U);
        return false;
    }
    for (const Partition partition : kPartitions) {
        CDevice* const device = Device(partition);
        if (device == nullptr) {
            CLogger::Get()->Write(kFrom, LogError, "partition %u: no device", Number(partition));
            continue;
        }
        if (!ReadSectors(device, 0, sector)) {
            CLogger::Get()->Write(kFrom, LogError, "partition %u: boot sector not readable",
                                  Number(partition));
            continue;
        }
        const auto volume =
            pedal::CheckPartitionVolume(partition, pedal::ConstSectorSpan{m_Bounce});
        if (!volume.has_value()) {
            CLogger::Get()->Write(kFrom, LogError, "partition %u: %s; it stays read-only",
                                  Number(partition), pedal::VolumeErrorName(volume.error()));
            continue;
        }
        m_Usable.at(Index(partition)) = true;
    }
    return true;
}

bool CSdCard::Usable(Partition partition) const {
    return m_Usable.at(Index(partition));
}

CDevice* CSdCard::Device(Partition partition) const {
    return m_Devices.at(Index(partition));
}

bool CSdCard::Read(Partition partition, PartitionSector first, std::span<std::uint8_t> buffer) {
    CDevice* const device = Device(partition);
    return device != nullptr && buffer.size() % pedal::kSectorSize == 0 &&
           ReadSectors(device, first.value, buffer);
}

pedal::StorageResult CSdCard::Write(Partition partition, PartitionSector first,
                                    std::span<const std::uint8_t> data) {
    const auto count = static_cast<std::uint32_t>(data.size() / pedal::kSectorSize);
    if (!Usable(partition)) {
        CLogger::Get()->Write(kFrom, LogError,
                              "write rejected: partition %u, sectors %u+%u: layout not confirmed",
                              Number(partition), first.value, count);
        return std::unexpected(pedal::StorageError::NotPermitted);
    }
    const auto allowed =
        m_Policy.Check(partition, pedal::SectorRange{.first = first, .count = count});
    if (!allowed.has_value() || data.size() % pedal::kSectorSize != 0) {
        CLogger::Get()->Write(
            kFrom, LogError, "write rejected: partition %u, sectors %u+%u: %s", Number(partition),
            first.value, count,
            allowed.has_value() ? "partial sector" : pedal::WriteRejectionName(allowed.error()));
        return std::unexpected(pedal::StorageError::NotPermitted);
    }
    if (!WriteSectors(Device(partition), first.value, data)) {
        CLogger::Get()->Write(kFrom, LogError, "write failed: partition %u, sectors %u+%u",
                              Number(partition), first.value, count);
        return std::unexpected(pedal::StorageError::Io);
    }
    return {};
}

bool CSdCard::ReadSectors(CDevice* device, std::uint32_t sector, std::span<std::uint8_t> buffer) {
    if (Aligned(buffer.data())) {
        device->Seek(std::uint64_t{sector} * pedal::kSectorSize);
        return device->Read(buffer.data(), buffer.size()) == static_cast<int>(buffer.size());
    }
    for (std::size_t offset = 0; offset < buffer.size(); offset += pedal::kSectorSize) {
        device->Seek((std::uint64_t{sector} * pedal::kSectorSize) + offset);
        if (device->Read(m_Bounce.data(), m_Bounce.size()) != static_cast<int>(m_Bounce.size())) {
            return false;
        }
        memcpy(buffer.subspan(offset, pedal::kSectorSize).data(), m_Bounce.data(), m_Bounce.size());
    }
    return true;
}

bool CSdCard::WriteSectors(CDevice* device, std::uint32_t sector,
                           std::span<const std::uint8_t> data) {
    if (Aligned(data.data())) {
        device->Seek(std::uint64_t{sector} * pedal::kSectorSize);
        return device->Write(data.data(), data.size()) == static_cast<int>(data.size());
    }
    for (std::size_t offset = 0; offset < data.size(); offset += pedal::kSectorSize) {
        memcpy(m_Bounce.data(), data.subspan(offset, pedal::kSectorSize).data(), m_Bounce.size());
        device->Seek((std::uint64_t{sector} * pedal::kSectorSize) + offset);
        if (device->Write(m_Bounce.data(), m_Bounce.size()) != static_cast<int>(m_Bounce.size())) {
            return false;
        }
    }
    return true;
}
