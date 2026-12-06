/*
 *  log_writer.h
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

// Log writer (settings-storage spec "Logs on partition 4"): core 0's main
// loop moves the RAM log into pedal.log on partition 4 and ends every flush
// with f_sync, so what was flushed survives a crash. Before the next chunk
// would take the file past pedal::kLogFileLimit, it becomes pedal.1.log
// (replacing the older one) and a new pedal.log starts. Text the RAM ring
// lost before a flush is marked in the file.
//
// After a file error the writer stops for the rest of the run; the RAM log
// and the UART keep the text.
//
// Core 0 only.

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "ff.h"
#include "storage/ram_log.h"
#include "storage/settings_volume.h"

// Bytes moved from the RAM ring per f_write.
inline constexpr std::size_t kLogChunkSize = 4096;

class CLogWriter {
public:
    // Partition 4 must be mounted (CSettingsVolume) before Start().
    explicit CLogWriter(CRamLogDevice& ramLog);
    ~CLogWriter();
    CLogWriter(const CLogWriter&) = delete;
    CLogWriter& operator=(const CLogWriter&) = delete;
    CLogWriter(CLogWriter&&) = delete;
    CLogWriter& operator=(CLogWriter&&) = delete;

    // After partition 4 is mounted: opens pedal.log for appending.
    bool Start();

    // Main loop: flushes when pedal::LogFlushDue says so.
    void Poll(std::chrono::milliseconds now);

    // Writes out everything pending, now (before a reboot).
    void Flush();

private:
    bool WriteChunk(std::span<const char> chunk);
    bool Rotate();
    void Stop(const char* what, FRESULT result);

    CRamLogDevice* m_pRamLog;
    std::string m_Path;
    std::string m_PreviousPath;
    FIL m_File{};
    bool m_Open = false;
    std::uint64_t m_Size = 0;
    std::optional<std::chrono::milliseconds> m_LastFlush;

    // One drain from the RAM ring; a member, not on the stack, of core 0.
    std::array<char, kLogChunkSize> m_Chunk{};
};
