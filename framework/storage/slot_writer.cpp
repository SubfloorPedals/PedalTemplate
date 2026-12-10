/*
 *  slot_writer.cpp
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

#include "storage/slot_writer.h"

#include <circle/logger.h>

#include <string>

namespace {

constexpr const char* kFrom = "update";
constexpr const char* kAppFile = "app.bin";

}  // namespace

CSlotWriter::~CSlotWriter() {
    Release();
}

const char* CSlotWriter::Volume() const {
    return m_Slot == pedal::Slot::A ? "slota:" : "slotb:";
}

pedal::StorageResult CSlotWriter::Fail(const char* step, FRESULT result) {
    CLogger::Get()->Write(kFrom, LogError, "%s%s: %s failed (FatFs error %u)", Volume(), kAppFile,
                          step, static_cast<unsigned>(result));
    return std::unexpected(pedal::StorageError::Io);
}

pedal::StorageResult CSlotWriter::Open(pedal::Slot slot) {
    Release();
    m_Slot = slot;
    const FRESULT mounted = f_mount(&m_FileSystem, Volume(), 1);
    // FatFs keeps the volume registered even when mounting failed.
    m_Mounted = true;
    if (mounted != FR_OK) {
        return Fail("mount", mounted);
    }
    const std::string path = std::string{Volume()} + "/" + kAppFile;
    const FRESULT opened = f_open(&m_File, path.c_str(), FA_CREATE_ALWAYS | FA_WRITE);
    if (opened != FR_OK) {
        return Fail("create", opened);
    }
    m_Writing = true;
    return {};
}

pedal::StorageResult CSlotWriter::Write(std::span<const std::uint8_t> data) {
    if (!m_Writing) {
        return std::unexpected(pedal::StorageError::Io);
    }
    UINT written = 0;
    const FRESULT result = f_write(&m_File, data.data(), static_cast<UINT>(data.size()), &written);
    if (result != FR_OK) {
        return Fail("write", result);
    }
    if (written != data.size()) {
        return Fail("write (partition full)", FR_DENIED);
    }
    return {};
}

pedal::StorageResult CSlotWriter::Close() {
    if (!m_Writing) {
        return std::unexpected(pedal::StorageError::Io);
    }
    m_Writing = false;
    const FRESULT synced = f_sync(&m_File);
    const FRESULT closed = f_close(&m_File);
    if (synced != FR_OK) {
        return Fail("sync", synced);
    }
    if (closed != FR_OK) {
        return Fail("close", closed);
    }
    return {};
}

std::expected<std::size_t, pedal::StorageError> CSlotWriter::ReadBack(
    std::uint32_t offset, std::span<std::uint8_t> buffer) {
    if (!m_Mounted || m_Writing) {
        return std::unexpected(pedal::StorageError::Io);
    }
    if (!m_Reading) {
        const std::string path = std::string{Volume()} + "/" + kAppFile;
        const FRESULT opened = f_open(&m_File, path.c_str(), FA_READ);
        if (opened != FR_OK) {
            return std::unexpected(Fail("open for read-back", opened).error());
        }
        m_Reading = true;
    }
    if (f_tell(&m_File) != offset) {
        if (const FRESULT sought = f_lseek(&m_File, offset); sought != FR_OK) {
            return std::unexpected(Fail("seek", sought).error());
        }
    }
    UINT read = 0;
    const FRESULT result = f_read(&m_File, buffer.data(), static_cast<UINT>(buffer.size()), &read);
    if (result != FR_OK) {
        return std::unexpected(Fail("read-back", result).error());
    }
    return static_cast<std::size_t>(read);
}

void CSlotWriter::Discard() {
    // What was written stays on the slot; the boot state never points at it.
    Release();
}

void CSlotWriter::Release() {
    if (m_Writing || m_Reading) {
        static_cast<void>(f_close(&m_File));
        m_Writing = false;
        m_Reading = false;
    }
    if (m_Mounted) {
        static_cast<void>(f_unmount(Volume()));
        m_Mounted = false;
    }
}
