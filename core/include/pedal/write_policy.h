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
//   Trial                partition 4 and the two boot-state sectors: new
//                        firmware on trial may confirm itself, but cannot touch
//                        the inactive slot, which holds its rollback target
//
// On partition 1 only the boot-state sectors themselves are ever writable.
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

enum class WriteMode : std::uint8_t { Normal, Update, Trial };

enum class WriteRejection : std::uint8_t {
    EmptyRange,            // count is zero
    BeyondPartition,       // the range ends past the end of the partition
    PartitionNotWritable,  // the partition is not writable in the current mode
    NotBootStateSector,    // partition 1 write that is not exactly a boot-state copy
};

class WritePolicy {
public:
    // Normal operation; the policy starts here. Also after the trial is
    // confirmed and after an aborted update.
    void EnterNormal() noexcept { m_mode = WriteMode::Normal; }

    // Firmware update into inactiveSlot, from begin until the boot state has
    // been switched or the update is aborted.
    void EnterUpdate(Slot inactiveSlot) noexcept {
        m_mode = WriteMode::Update;
        m_updateSlot = inactiveSlot;
    }

    // New firmware running on trial (boot state trial flag set), until it
    // writes the confirmed record.
    void EnterTrial() noexcept { m_mode = WriteMode::Trial; }

    [[nodiscard]] WriteMode Mode() const noexcept { return m_mode; }

    // The slot an update may write, in update mode only.
    [[nodiscard]] std::optional<Slot> UpdateSlot() const noexcept {
        return m_mode == WriteMode::Update ? std::optional{m_updateSlot} : std::nullopt;
    }

    [[nodiscard]] std::expected<void, WriteRejection> Check(Partition partition,
                                                            SectorRange range) const noexcept;

private:
    WriteMode m_mode = WriteMode::Normal;
    Slot m_updateSlot = Slot::A;  // meaningful in update mode only
};

// Name for the log.
[[nodiscard]] const char* WriteRejectionName(WriteRejection rejection) noexcept;

}  // namespace pedal
