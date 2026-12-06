/*
 *  boot_state_store.cpp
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

#include "storage/boot_state_store.h"

#include <algorithm>
#include <expected>
#include <span>

using pedal::BootStateCopy;
using pedal::Partition;

namespace {

pedal::PartitionSector CopySector(BootStateCopy copy) {
    return copy == BootStateCopy::First ? pedal::kBootStateSectorA : pedal::kBootStateSectorB;
}

}  // namespace

CBootStateStore::CBootStateStore(CSdCard& card) : m_pCard(&card) {}

pedal::DecodeResult CBootStateStore::ReadCopy(BootStateCopy copy) {
    if (!m_pCard->Read(Partition::Boot, CopySector(copy), m_Sector)) {
        // An unreadable copy is treated like an erased one: not a record.
        return std::unexpected(pedal::DecodeError::BadMagic);
    }
    return pedal::DecodeBootState(std::span<const std::uint8_t, pedal::kBootStateRecordSize>{
        m_Sector.data(), pedal::kBootStateRecordSize});
}

std::optional<pedal::SelectedBootState> CBootStateStore::Load() {
    const pedal::DecodeResult first = ReadCopy(BootStateCopy::First);
    const pedal::DecodeResult second = ReadCopy(BootStateCopy::Second);
    return pedal::SelectBootState(first, second);
}

pedal::StorageResult CBootStateStore::Write(const pedal::BootStateWrite& write) {
    const pedal::BootStateRecord record = pedal::EncodeBootState(write.state);
    m_Sector.fill(0);
    std::ranges::copy(record, m_Sector.begin());
    const pedal::StorageResult written =
        m_pCard->Write(Partition::Boot, CopySector(write.target), m_Sector);
    if (!written.has_value()) {
        return written;
    }
    const pedal::DecodeResult readBack = ReadCopy(write.target);
    if (!readBack.has_value() || *readBack != write.state) {
        return std::unexpected(pedal::StorageError::Io);
    }
    return {};
}
