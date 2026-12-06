/*
 *  boot_media.cpp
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

#include "boot_media.h"

#include <pedal/crc32.h>
#include <pedal/limits.h>

#include <circle/devicenameservice.h>
#include <circle/new.h>
#include <circle/util.h>

#include "ff.h"

namespace {

constexpr const char* kBootPartitionDevice = "emmc1-1";

std::uint32_t CopySector(pedal::BootStateCopy copy) {
    return copy == pedal::BootStateCopy::First ? pedal::kBootStateSectorA.value
                                               : pedal::kBootStateSectorB.value;
}

// FatFs volume of a slot (ffconf.h, diskio.cpp).
const char* SlotVolume(pedal::Slot slot) {
    return slot == pedal::Slot::A ? "0:" : "1:";
}

const char* SlotImagePath(pedal::Slot slot) {
    return slot == pedal::Slot::A ? "0:/app.bin" : "1:/app.bin";
}

std::unexpected<LoadFailure> Fail(LoadStep step, std::uint64_t size = 0,
                                  pedal::ImageCheck check = pedal::ImageCheck::Ok,
                                  FRESULT result = FR_OK) {
    return std::unexpected(LoadFailure{
        .step = step, .check = check, .fatfsResult = static_cast<unsigned>(result), .size = size});
}

}  // namespace

bool BootMedia::Initialize() {
    m_bootPartition = CDeviceNameService::Get()->GetDevice(kBootPartitionDevice, TRUE);
    return m_bootPartition != nullptr;
}

bool BootMedia::ReadSector(std::uint32_t sector) {
    m_bootPartition->Seek(std::uint64_t{sector} * pedal::kSectorSize);
    return m_bootPartition->Read(m_sector, sizeof m_sector) == static_cast<int>(sizeof m_sector);
}

bool BootMedia::WriteSector(std::uint32_t sector) {
    m_bootPartition->Seek(std::uint64_t{sector} * pedal::kSectorSize);
    return m_bootPartition->Write(m_sector, sizeof m_sector) == static_cast<int>(sizeof m_sector);
}

std::optional<pedal::DecodeResult> BootMedia::ReadCopy(pedal::BootStateCopy copy) {
    if (!ReadSector(CopySector(copy))) {
        return std::nullopt;
    }
    return pedal::DecodeBootState(std::span<const std::uint8_t, pedal::kBootStateRecordSize>{
        m_sector, pedal::kBootStateRecordSize});
}

bool BootMedia::WriteCopy(const pedal::BootStateWrite& write) {
    // The two boot-state sectors lie in partition 1's reserved region, outside
    // every FAT structure (limits.h); nothing else is ever written.
    const pedal::BootStateRecord record = pedal::EncodeBootState(write.state);
    memset(m_sector, 0, sizeof m_sector);
    memcpy(m_sector, record.data(), record.size());
    if (!WriteSector(CopySector(write.target))) {
        return false;
    }
    const std::optional<pedal::DecodeResult> readBack = ReadCopy(write.target);
    return readBack && readBack->has_value() && **readBack == write.state;
}

std::expected<LoadedImage, LoadFailure> BootMedia::LoadImage(
    pedal::Slot slot, const std::optional<pedal::SlotImage>& recorded) {
    FATFS fileSystem{};
    FRESULT result = f_mount(&fileSystem, SlotVolume(slot), 1);
    if (result != FR_OK) {
        return Fail(LoadStep::Mount, 0, pedal::ImageCheck::Ok, result);
    }

    FIL file{};
    result = f_open(&file, SlotImagePath(slot), FA_READ);
    if (result != FR_OK) {
        f_mount(nullptr, SlotVolume(slot), 0);
        return Fail(LoadStep::Open, 0, pedal::ImageCheck::Ok, result);
    }
    const std::uint64_t size = f_size(&file);

    std::expected<LoadedImage, LoadFailure> loaded =
        [&]() -> std::expected<LoadedImage, LoadFailure> {
        const pedal::ImageCheck sizeCheck = pedal::CheckImageSize(size, recorded);
        if (sizeCheck != pedal::ImageCheck::Ok) {
            return Fail(LoadStep::Size, size, sizeCheck);
        }
        if (m_image == nullptr) {
            m_image = new (HEAP_DEFAULT_NEW) u8[pedal::kKernelMaxSize];
            if (m_image == nullptr) {
                return Fail(LoadStep::NoMemory, size);
            }
        }
        UINT read = 0;
        const FRESULT readResult = f_read(&file, m_image, static_cast<UINT>(size), &read);
        if (readResult != FR_OK || read != size) {
            return Fail(LoadStep::Read, size, pedal::ImageCheck::Ok, readResult);
        }
        const std::span<const u8> bytes{m_image, static_cast<std::size_t>(size)};
        const std::uint32_t crc = pedal::ComputeCrc32(bytes);
        const pedal::ImageCheck crcCheck = pedal::CheckImageCrc(crc, recorded);
        if (crcCheck != pedal::ImageCheck::Ok) {
            return Fail(LoadStep::Crc, size, crcCheck);
        }
        return LoadedImage{.bytes = bytes, .crc32 = crc};
    }();

    f_close(&file);
    f_mount(nullptr, SlotVolume(slot), 0);
    return loaded;
}
