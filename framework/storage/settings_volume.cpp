/*
 *  settings_volume.cpp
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

#include "storage/settings_volume.h"

#include <algorithm>

namespace {

constexpr std::string_view kVolume = "settings:";

}  // namespace

CSettingsVolume::~CSettingsVolume() {
    if (m_Mounted) {
        f_unmount(kVolume.data());
    }
}

FRESULT CSettingsVolume::Mount() {
    const FRESULT result = f_mount(&m_FileSystem, kVolume.data(), 1);
    m_Mounted = result == FR_OK;
    return result;
}

std::string CSettingsVolume::Path(std::string_view name) {
    std::string path{kVolume};
    path += '/';
    path += name;
    return path;
}

std::expected<std::string, FRESULT> CSettingsVolume::Read(std::string_view name,
                                                          std::size_t maxSize) {
    FIL file{};
    const FRESULT opened = f_open(&file, Path(name).c_str(), FA_READ);
    if (opened != FR_OK) {
        return std::unexpected(opened);
    }
    std::string text(std::min<std::size_t>(f_size(&file), maxSize), '\0');
    UINT read = 0;
    const FRESULT result = f_read(&file, text.data(), static_cast<UINT>(text.size()), &read);
    f_close(&file);
    if (result != FR_OK) {
        return std::unexpected(result);
    }
    text.resize(read);
    return text;
}

FRESULT CSettingsVolume::Replace(std::string_view name, std::string_view text) {
    FIL file{};
    FRESULT result = f_open(&file, Path(name).c_str(), FA_CREATE_ALWAYS | FA_WRITE);
    if (result != FR_OK) {
        return result;
    }
    UINT written = 0;
    result = f_write(&file, text.data(), static_cast<UINT>(text.size()), &written);
    if (result == FR_OK && written != text.size()) {
        result = FR_DENIED;  // the volume is full
    }
    if (result == FR_OK) {
        result = f_sync(&file);
    }
    const FRESULT closed = f_close(&file);
    return result != FR_OK ? result : closed;
}
