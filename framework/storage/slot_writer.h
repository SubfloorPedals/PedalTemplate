/*
 *  slot_writer.h
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-08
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

// app.bin on a slot partition for the update session (design D5, task 20.1):
// pedal::ISlotWriter on FatFs. The slot's volume ("slota:" or "slotb:") is
// mounted by Open and unmounted when the session ends, so outside an update
// no slot is mounted at all. Every sector write still passes CSdCard, whose
// WritePolicy allows the slot only in Update mode for that slot: the session
// switches the mode before Open.
//
// Core 0 only; one instance (the FATFS and FIL objects are about 1 KiB).

#pragma once

#include <pedal/boot_state.h>
#include <pedal/update_session.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

#include "ff.h"

class CSlotWriter final : public pedal::ISlotWriter {
public:
    CSlotWriter() = default;
    ~CSlotWriter() override;
    CSlotWriter(const CSlotWriter&) = delete;
    CSlotWriter& operator=(const CSlotWriter&) = delete;
    CSlotWriter(CSlotWriter&&) = delete;
    CSlotWriter& operator=(CSlotWriter&&) = delete;

    // Mounts the slot's volume and creates or truncates app.bin.
    pedal::StorageResult Open(pedal::Slot slot) override;
    pedal::StorageResult Write(std::span<const std::uint8_t> data) override;
    // f_sync, then f_close.
    pedal::StorageResult Close() override;
    // Reads sequentially through one read handle; seeks when offset jumps.
    std::expected<std::size_t, pedal::StorageError> ReadBack(
        std::uint32_t offset, std::span<std::uint8_t> buffer) override;
    void Discard() override;

    // After the boot state was switched: closes the read handle and unmounts.
    void Release();

private:
    pedal::StorageResult Fail(const char* step, FRESULT result);
    [[nodiscard]] const char* Volume() const;

    FATFS m_FileSystem{};
    FIL m_File{};
    pedal::Slot m_Slot = pedal::Slot::A;
    bool m_Mounted = false;
    bool m_Writing = false;
    bool m_Reading = false;
};
