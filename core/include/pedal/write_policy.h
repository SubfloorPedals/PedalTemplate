/*
 *  write_policy.h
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

// Central SD write policy (design D9). Every write to the card is checked here
// before it reaches the EMMC driver, so a bug in any caller cannot write the
// active slot or a file on partition 1:
//
//   Normal               partition 4 only
//   Update(inactiveSlot) partition 4, the inactive slot partition and the two
//                        boot-state sectors of partition 1
//
// Every range must also lie inside its partition: partition-relative sectors
// past the end would land in the next partition on the card.
//
// Pure logic, no I/O; the caller logs rejections. Used on core 0 only.

#pragma once

#include <pedal/boot_state.h>
#include <pedal/limits.h>

#include <cstdint>
#include <expected>
#include <optional>

namespace pedal {

[[nodiscard]] constexpr Partition SlotPartition(Slot slot) {
    return slot == Slot::A ? Partition::SlotA : Partition::SlotB;
}

// Sectors [first, first + count) of one partition.
struct SectorRange {
    PartitionSector first{};
    std::uint32_t count = 0;
};

enum class WriteMode : std::uint8_t { Normal, Update };

enum class WriteRejection : std::uint8_t {
    EmptyRange,            // count is zero
    BeyondPartition,       // the range ends past the end of the partition
    PartitionNotWritable,  // the partition is not writable in the current mode
    NotBootStateSector,    // partition 1 write that is not exactly a boot-state copy
};

class WritePolicy {
public:
    // Normal operation; the policy starts here.
    void EnterNormal() noexcept { m_updateSlot.reset(); }

    // Firmware update into inactiveSlot, until the new firmware is confirmed,
    // the update is aborted or the trial rolls back.
    void EnterUpdate(Slot inactiveSlot) noexcept { m_updateSlot = inactiveSlot; }

    [[nodiscard]] WriteMode Mode() const noexcept {
        return m_updateSlot ? WriteMode::Update : WriteMode::Normal;
    }

    // The slot an update may write, in update mode only.
    [[nodiscard]] std::optional<Slot> UpdateSlot() const noexcept { return m_updateSlot; }

    [[nodiscard]] std::expected<void, WriteRejection> Check(Partition partition,
                                                            SectorRange range) const noexcept;

private:
    std::optional<Slot> m_updateSlot;  // set in update mode
};

}  // namespace pedal
