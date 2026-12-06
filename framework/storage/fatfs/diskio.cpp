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

// FatFs disk I/O of the app (ffconf.h): physical drive n is MBR partition
// n + 1, reached through CSdCard, so every write passes the layout check and
// the write policy. A rejected write reaches FatFs as write-protected.

#include <pedal/limits.h>

#include <cstddef>
#include <cstdint>
#include <span>

#include "ff.h"
#include "storage/sd_card.h"

// After ff.h, which defines its types.
#include "diskio.h"

namespace {

constexpr std::size_t kSectorSize = FF_MIN_SS;
static_assert(kSectorSize == pedal::kSectorSize, "FatFs and the card must agree on sectors");

// Physical drive → partition; nothing for an unknown drive or before the
// card is set up.
CSdCard* Card(BYTE pdrv) {
    return pdrv < FF_VOLUMES ? CSdCard::Get() : nullptr;
}

pedal::Partition PartitionOf(BYTE pdrv) {
    return static_cast<pedal::Partition>(pdrv + 1);
}

}  // namespace

extern "C" {

DSTATUS disk_status(BYTE pdrv) {
    CSdCard* const card = Card(pdrv);
    return card != nullptr && card->Usable(PartitionOf(pdrv)) ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE* buff, LBA_t sector, UINT count) {
    CSdCard* const card = Card(pdrv);
    if (card == nullptr) {
        return RES_NOTRDY;
    }
    const std::span<std::uint8_t> buffer{buff, static_cast<std::size_t>(count) * kSectorSize};
    return card->Read(PartitionOf(pdrv), pedal::PartitionSector{.value = sector}, buffer)
               ? RES_OK
               : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE* buff, LBA_t sector, UINT count) {
    CSdCard* const card = Card(pdrv);
    if (card == nullptr) {
        return RES_NOTRDY;
    }
    const std::span<const std::uint8_t> data{buff, static_cast<std::size_t>(count) * kSectorSize};
    const pedal::StorageResult result =
        card->Write(PartitionOf(pdrv), pedal::PartitionSector{.value = sector}, data);
    if (result.has_value()) {
        return RES_OK;
    }
    return result.error() == pedal::StorageError::NotPermitted ? RES_WRPRT : RES_ERROR;
}

// The EMMC driver completes every write before it returns, so CTRL_SYNC has
// nothing left to do. Nothing else is needed without f_mkfs and f_expand.
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* /*buff*/) {
    if (Card(pdrv) == nullptr) {
        return RES_NOTRDY;
    }
    return cmd == CTRL_SYNC ? RES_OK : RES_PARERR;
}

}  // extern "C"
