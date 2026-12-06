/*
 *  diskio.cpp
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

// FatFs disk I/O of the bootloader: volume 0 is slot A (Circle device
// emmc1-2), volume 1 is slot B (emmc1-3). Read only; there is no disk_write
// (FF_FS_READONLY = 1).

#include <circle/devicenameservice.h>
#include <circle/types.h>
#include <circle/util.h>

#include <array>
#include <cstdint>

#include "ff.h"

// After ff.h, which defines its types.
#include "diskio.h"

namespace {

constexpr std::array<const char*, FF_VOLUMES> kVolumeDevices{"emmc1-2", "emmc1-3"};
constexpr std::uint64_t kSectorSize = FF_MIN_SS;
constexpr std::uintptr_t kWordAlignMask = 3;

std::array<CDevice*, FF_VOLUMES> s_devices{};

// The EMMC driver transfers whole words; FatFs may pass unaligned buffers
// (inside FIL/FATFS objects). One sector bounces through this buffer.
alignas(8) std::array<u8, FF_MIN_SS> s_bounce{};

CDevice* Device(BYTE pdrv) {
    return pdrv < FF_VOLUMES ? s_devices.at(pdrv) : nullptr;
}

bool ReadSectors(CDevice* device, u8* buffer, LBA_t sector, UINT count) {
    device->Seek(std::uint64_t{sector} * kSectorSize);
    const auto size = static_cast<size_t>(count * kSectorSize);
    return device->Read(buffer, size) == static_cast<int>(size);
}

}  // namespace

extern "C" {

DSTATUS disk_status(BYTE pdrv) {
    return Device(pdrv) != nullptr ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv >= FF_VOLUMES) {
        return STA_NOINIT;
    }
    s_devices.at(pdrv) = CDeviceNameService::Get()->GetDevice(kVolumeDevices.at(pdrv), TRUE);
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE* buff, LBA_t sector, UINT count) {
    CDevice* const device = Device(pdrv);
    if (device == nullptr) {
        return RES_NOTRDY;
    }
    if ((reinterpret_cast<std::uintptr_t>(buff) & kWordAlignMask) == 0) {
        return ReadSectors(device, buff, sector, count) ? RES_OK : RES_ERROR;
    }
    for (UINT i = 0; i < count; ++i) {
        if (!ReadSectors(device, s_bounce.data(), sector + i, 1)) {
            return RES_ERROR;
        }
        memcpy(buff + (i * kSectorSize), s_bounce.data(), kSectorSize);
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* /*buff*/) {
    if (Device(pdrv) == nullptr) {
        return RES_NOTRDY;
    }
    return cmd == CTRL_SYNC ? RES_OK : RES_PARERR;
}

}  // extern "C"
