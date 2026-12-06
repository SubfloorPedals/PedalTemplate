/*
 *  settings_volume.h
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

// Partition 4 as FatFs volume "settings:" (design D2, D10): mounted at
// startup for the whole run; holds the settings files and the logs. File
// errors are FatFs's FRESULT codes, which the callers log.
//
// Core 0 only.

#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

#include "ff.h"

class CSettingsVolume {
public:
    CSettingsVolume() = default;
    ~CSettingsVolume();
    CSettingsVolume(const CSettingsVolume&) = delete;
    CSettingsVolume& operator=(const CSettingsVolume&) = delete;
    CSettingsVolume(CSettingsVolume&&) = delete;
    CSettingsVolume& operator=(CSettingsVolume&&) = delete;

    // Mounts the volume, checking its file system at once.
    FRESULT Mount();

    // The FatFs path of a file on the volume: "settings:/<name>".
    [[nodiscard]] static std::string Path(std::string_view name);

    // Reads up to maxSize bytes of the file.
    [[nodiscard]] std::expected<std::string, FRESULT> Read(std::string_view name,
                                                           std::size_t maxSize);

    // Replaces the file's content: create or truncate, write, f_sync, close.
    FRESULT Replace(std::string_view name, std::string_view text);

private:
    FATFS m_FileSystem{};
    bool m_Mounted = false;
};
