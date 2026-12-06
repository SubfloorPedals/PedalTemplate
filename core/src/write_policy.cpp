/*
 *  write_policy.cpp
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

#include <pedal/write_policy.h>

namespace pedal {

namespace {

// True if [range.first, range.first + range.count) lies inside
// [first, first + count). 64-bit arithmetic, so first + count cannot wrap.
constexpr bool Within(SectorRange range, std::uint32_t first, std::uint32_t count) {
    const std::uint64_t rangeEnd = std::uint64_t{range.first.value} + range.count;
    const std::uint64_t end = std::uint64_t{first} + count;
    return range.first.value >= first && rangeEnd <= end;
}

constexpr bool IsBootStateCopy(SectorRange range) {
    return Within(range, kBootStateSectorA.value, kBootStateCopySectors) ||
           Within(range, kBootStateSectorB.value, kBootStateCopySectors);
}

}  // namespace

std::expected<void, WriteRejection> WritePolicy::Check(Partition partition,
                                                       SectorRange range) const noexcept {
    if (range.count == 0) {
        return std::unexpected(WriteRejection::EmptyRange);
    }
    if (!Within(range, 0, PartitionSectors(partition))) {
        return std::unexpected(WriteRejection::BeyondPartition);
    }

    if (partition == Partition::Settings) {
        return {};
    }
    if (m_mode == WriteMode::Normal) {
        return std::unexpected(WriteRejection::PartitionNotWritable);
    }
    if (partition == Partition::Boot) {
        // Only the raw boot-state sectors: FAT structures and files such as
        // config.txt and kernel8.img stay untouched even during an update.
        if (!IsBootStateCopy(range)) {
            return std::unexpected(WriteRejection::NotBootStateSector);
        }
        return {};
    }
    // A slot partition: only the update target, and never during a trial.
    if (m_mode != WriteMode::Update || partition != SlotPartition(m_updateSlot)) {
        return std::unexpected(WriteRejection::PartitionNotWritable);
    }
    return {};
}

const char* WriteRejectionName(WriteRejection rejection) noexcept {
    switch (rejection) {
        case WriteRejection::EmptyRange:
            return "empty range";
        case WriteRejection::BeyondPartition:
            return "beyond the partition";
        case WriteRejection::PartitionNotWritable:
            return "partition not writable";
        case WriteRejection::NotBootStateSector:
            return "not a boot-state sector";
    }
    return "?";  // not reached: every enumerator is handled above
}

}  // namespace pedal
