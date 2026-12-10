/*
 *  settings_store.cpp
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

#include "storage/settings_store.h"

#include <circle/logger.h>
#include <pedal/limits.h>

#include <expected>
#include <string>
#include <string_view>
#include <utility>

using pedal::LoadResult;
using pedal::SettingsFile;

namespace {

constexpr const char* kFrom = "settings";

// One byte more than allowed, so an oversized file reads as TooLarge.
constexpr std::size_t kReadLimit = pedal::kMaxSettingsDocumentSize + 1;

const char* Name(SettingsFile file) {
    return pedal::SettingsFileName(file).data();  // string literals: null-terminated
}

}  // namespace

CSettingsStore::CSettingsStore(CSettingsVolume& volume) : m_pVolume(&volume) {}

void CSettingsStore::Load(bool storageAvailable) {
    m_Available = storageAvailable;
    if (!m_Available) {
        CLogger::Get()->Write(kFrom, LogWarning, "no storage: using defaults, not saving");
        return;
    }
    LoadResult first = LoadFile(SettingsFile::First);
    LoadResult second = LoadFile(SettingsFile::Second);
    m_Newest = pedal::SelectSettingsDocument(first, second);
    if (!m_Newest.has_value()) {
        CLogger::Get()->Write(kFrom, LogWarning, "no valid settings found: using defaults");
        return;
    }
    LoadResult& chosen = m_Newest->file == SettingsFile::First ? first : second;
    m_Payload = std::move(chosen->payload);
    CLogger::Get()->Write(kFrom, LogNotice, "loaded %s, generation %llu", Name(m_Newest->file),
                          static_cast<unsigned long long>(m_Newest->generation));
}

LoadResult CSettingsStore::LoadFile(SettingsFile file) {
    const std::expected<std::string, FRESULT> text =
        m_pVolume->Read(pedal::SettingsFileName(file), kReadLimit);
    if (!text.has_value()) {
        if (text.error() == FR_NO_FILE) {
            CLogger::Get()->Write(kFrom, LogNotice, "%s: not found", Name(file));
        } else {
            CLogger::Get()->Write(kFrom, LogError, "%s: read error %u", Name(file),
                                  static_cast<unsigned>(text.error()));
        }
        // Counts as no valid document; the log above says why.
        return std::unexpected(pedal::LoadError::Malformed);
    }
    LoadResult result = pedal::ReadSettingsDocument(*text);
    if (!result.has_value()) {
        CLogger::Get()->Write(kFrom, LogWarning, "%s: %s", Name(file),
                              pedal::LoadErrorName(result.error()));
    }
    return result;
}

pedal::SettingsPayload& CSettingsStore::Change() {
    m_Scheduler.MarkChanged();
    return m_Payload;
}

void CSettingsStore::HoldSaves(bool hold) {
    if (hold != m_Held) {
        CLogger::Get()->Write(kFrom, LogNotice,
                              hold ? "saves held back during the firmware trial" : "saves resumed");
    }
    m_Held = hold;
}

void CSettingsStore::Poll(std::chrono::milliseconds now) {
    if (m_Available && !m_Held && m_Scheduler.Due(now)) {
        Save(now);
    }
}

bool CSettingsStore::Flush(std::chrono::milliseconds now) {
    if (m_Available && !m_Held && m_Scheduler.Pending()) {
        Save(now);
    }
    return !m_Scheduler.Pending();
}

void CSettingsStore::Save(std::chrono::milliseconds now) {
    const pedal::SettingsLocation target = pedal::PlanSettingsSave(m_Newest);
    const std::expected<std::string, pedal::SaveError> document =
        pedal::WriteSettingsDocument(m_Payload, target.generation);
    if (!document.has_value()) {
        // The same payload would fail again: drop this save, keep the card as it is.
        CLogger::Get()->Write(kFrom, LogError, "not saved: %s",
                              pedal::SaveErrorName(document.error()));
        m_Scheduler.Done(now);
        return;
    }
    const FRESULT result = m_pVolume->Replace(pedal::SettingsFileName(target.file), *document);
    if (result != FR_OK) {
        CLogger::Get()->Write(kFrom, LogError, "%s: write error %u, retrying", Name(target.file),
                              static_cast<unsigned>(result));
        m_Scheduler.Retry(now);
        return;
    }
    m_Newest = target;
    m_Scheduler.Done(now);
    CLogger::Get()->Write(kFrom, LogDebug, "saved %s, generation %llu", Name(target.file),
                          static_cast<unsigned long long>(target.generation));
}
