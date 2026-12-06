/*
 *  boot_media.h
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

// SD card access of the bootloader (design D2, D4):
//
//   - the two raw boot-state sectors on partition 1 (Circle device emmc1-1),
//     the only sectors the bootloader ever writes;
//   - app.bin on slot A or B through the read-only FatFs (fatfs/ffconf.h).
//
// The image buffer is allocated once and never freed: Circle copies the image
// over the bootloader only after main() has returned and every destructor has
// run, and a freed heap block would be partly overwritten by the allocator.

#pragma once

#include <pedal/boot_state.h>

#include <circle/device.h>
#include <circle/types.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

enum class LoadStep : std::uint8_t {
    Mount,     // the slot partition has no readable FAT file system
    Open,      // app.bin is missing
    Size,      // see ImageCheck
    NoMemory,  // the image buffer could not be allocated
    Read,      // reading app.bin failed or returned fewer bytes
    Crc,       // see ImageCheck
};

struct LoadFailure {
    LoadStep step = LoadStep::Mount;
    pedal::ImageCheck check = pedal::ImageCheck::Ok;  // for Size and Crc
    unsigned fatfsResult = 0;                         // FRESULT for Mount, Open, Read
    std::uint64_t size = 0;                           // size of app.bin, once known
};

struct LoadedImage {
    std::span<const u8> bytes;
    std::uint32_t crc32 = 0;
};

class BootMedia {
public:
    // Call after the EMMC device has been initialized; false if partition 1
    // is not there.
    bool Initialize();

    // Nothing if the sector cannot be read.
    [[nodiscard]] std::optional<pedal::DecodeResult> ReadCopy(pedal::BootStateCopy copy);

    // Writes the record to its copy's sector and reads it back; true if the
    // read-back decodes to the same record.
    [[nodiscard]] bool WriteCopy(const pedal::BootStateWrite& write);

    // Loads app.bin of slot and checks it against recorded (no record: only
    // the size limit). The returned bytes stay valid for the chainload.
    [[nodiscard]] std::expected<LoadedImage, LoadFailure> LoadImage(
        pedal::Slot slot, const std::optional<pedal::SlotImage>& recorded);

private:
    bool ReadSector(std::uint32_t sector);
    bool WriteSector(std::uint32_t sector);

    CDevice* m_bootPartition = nullptr;
    alignas(8) u8 m_sector[pedal::kSectorSize] = {};
    u8* m_image = nullptr;  // kKernelMaxSize bytes, never freed (see above)
};
