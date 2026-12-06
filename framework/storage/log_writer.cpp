/*
 *  log_writer.cpp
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

#include "storage/log_writer.h"

#include <circle/logger.h>
#include <pedal/log_file.h>

#include <algorithm>

namespace {

constexpr const char* kFrom = "logwriter";

}  // namespace

CLogWriter::CLogWriter(CRamLogDevice& ramLog)
    : m_pRamLog(&ramLog),
      m_Path(CSettingsVolume::Path(pedal::kLogFileName)),
      m_PreviousPath(CSettingsVolume::Path(pedal::kPreviousLogFileName)) {}

CLogWriter::~CLogWriter() {
    if (m_Open) {
        f_close(&m_File);
    }
}

bool CLogWriter::Start() {
    const FRESULT result = f_open(&m_File, m_Path.c_str(), FA_OPEN_APPEND | FA_WRITE);
    if (result != FR_OK) {
        Stop("open", result);
        return false;
    }
    m_Open = true;
    m_Size = f_size(&m_File);
    return true;
}

void CLogWriter::Poll(std::chrono::milliseconds now) {
    if (m_Open &&
        pedal::LogFlushDue(m_LastFlush, now, m_pRamLog->Pending(), m_pRamLog->Capacity())) {
        m_LastFlush = now;
        Flush();
    }
}

void CLogWriter::Flush() {
    if (!m_Open) {
        return;
    }
    const std::uint64_t lost = m_pRamLog->TakeLostBytes();
    if (lost > 0) {
        const std::size_t length = pedal::FormatLostLogMarker(lost, m_Chunk);
        if (!WriteChunk(std::span<const char>{m_Chunk}.first(length))) {
            return;
        }
    }
    // Text logged while this runs (by FatFs errors, say) waits for the next flush.
    std::size_t pending = m_pRamLog->Pending();
    while (pending > 0) {
        const std::size_t count = m_pRamLog->Drain(m_Chunk);
        if (count == 0 || !WriteChunk(std::span<const char>{m_Chunk}.first(count))) {
            return;
        }
        pending -= std::min(pending, count);
    }
    const FRESULT result = f_sync(&m_File);
    if (result != FR_OK) {
        Stop("sync", result);
    }
}

bool CLogWriter::WriteChunk(std::span<const char> chunk) {
    if (pedal::LogNeedsRotation(m_Size, chunk.size()) && !Rotate()) {
        return false;
    }
    UINT written = 0;
    const FRESULT result =
        f_write(&m_File, chunk.data(), static_cast<UINT>(chunk.size()), &written);
    if (result != FR_OK || written != chunk.size()) {
        Stop("write", result != FR_OK ? result : FR_DENIED);
        return false;
    }
    m_Size += written;
    return true;
}

bool CLogWriter::Rotate() {
    FRESULT result = f_close(&m_File);
    m_Open = false;
    if (result != FR_OK) {
        Stop("close", result);
        return false;
    }
    result = f_unlink(m_PreviousPath.c_str());
    if (result != FR_OK && result != FR_NO_FILE) {
        Stop("remove previous", result);
        return false;
    }
    result = f_rename(m_Path.c_str(), m_PreviousPath.c_str());
    if (result != FR_OK) {
        Stop("rename", result);
        return false;
    }
    result = f_open(&m_File, m_Path.c_str(), FA_CREATE_ALWAYS | FA_WRITE);
    if (result != FR_OK) {
        Stop("open", result);
        return false;
    }
    m_Open = true;
    m_Size = 0;
    return true;
}

void CLogWriter::Stop(const char* what, FRESULT result) {
    if (m_Open) {
        f_close(&m_File);
        m_Open = false;
    }
    CLogger::Get()->Write(kFrom, LogError, "%s failed (FatFs error %u): log file writing stopped",
                          what, static_cast<unsigned>(result));
}
