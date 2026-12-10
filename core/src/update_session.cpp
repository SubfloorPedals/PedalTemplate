/*
 *  update_session.cpp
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

#include <pedal/update_session.h>

#include <pedal/crc32.h>

#include <algorithm>

namespace pedal {

const char* UpdateErrorName(UpdateError error) noexcept {
    switch (error) {
        case UpdateError::AlreadyActive:
            return "already_active";
        case UpdateError::RebootPending:
            return "reboot_pending";
        case UpdateError::TrialPending:
            return "trial_pending";
        case UpdateError::InvalidSize:
            return "invalid_size";
        case UpdateError::NoSession:
            return "no_session";
        case UpdateError::UnexpectedOffset:
            return "unexpected_offset";
        case UpdateError::PastEnd:
            return "past_end";
        case UpdateError::Incomplete:
            return "incomplete";
        case UpdateError::Storage:
            return "storage";
        case UpdateError::VerifyFailed:
            return "verify_failed";
        case UpdateError::Unavailable:
            return "unavailable";
    }
    return "?";
}

std::optional<UpdateProgress> UpdateSession::Progress() const noexcept {
    if (m_state != State::Receiving) {
        return std::nullopt;
    }
    return UpdateProgress{.slot = m_target, .received = m_received, .size = m_request.size};
}

std::expected<Slot, UpdateFailure> UpdateSession::Begin(const UpdateRequest& request,
                                                        std::chrono::milliseconds now) noexcept {
    if (m_state == State::Receiving) {
        return Fail(UpdateError::AlreadyActive);
    }
    if (m_state == State::Switched) {
        return Fail(UpdateError::RebootPending);
    }
    if (request.size == 0 || request.size > kKernelMaxSize) {
        return Fail(UpdateError::InvalidSize);
    }
    const std::optional<SelectedBootState> current = m_bootState->Load();
    if (current && current->state.trial) {
        return Fail(UpdateError::TrialPending);
    }
    const Slot target = UpdateTargetSlot(current ? std::optional{current->state} : std::nullopt);

    // Before Open: creating app.bin is already a write to the slot.
    m_policy->EnterUpdate(target);
    if (!m_writer->Open(target)) {
        m_policy->EnterNormal();
        m_lastOutcome = UpdateOutcome::StorageFailed;
        return Fail(UpdateError::Storage);
    }
    m_state = State::Receiving;
    m_request = request;
    m_current = current;
    m_target = target;
    m_received = 0;
    m_lastActivity = now;
    return target;
}

std::expected<std::uint32_t, UpdateFailure> UpdateSession::Chunk(
    std::uint32_t offset, std::span<const std::uint8_t> data,
    std::chrono::milliseconds now) noexcept {
    if (m_state != State::Receiving) {
        return Fail(UpdateError::NoSession);
    }
    m_lastActivity = now;
    if (offset != m_received) {
        return Fail(UpdateError::UnexpectedOffset);
    }
    // 64-bit sum: offset + size cannot wrap.
    if (std::uint64_t{offset} + data.size() > m_request.size) {
        return Fail(UpdateError::PastEnd);
    }
    if (data.empty()) {
        return m_received;
    }
    if (!m_writer->Write(data)) {
        End(UpdateOutcome::StorageFailed);
        return Fail(UpdateError::Storage);
    }
    // Fits: the sum is at most m_request.size.
    m_received += static_cast<std::uint32_t>(data.size());
    return m_received;
}

std::expected<UpdateSwitched, UpdateFailure> UpdateSession::Commit(
    std::chrono::milliseconds now) noexcept {
    if (m_state != State::Receiving) {
        return Fail(UpdateError::NoSession);
    }
    m_lastActivity = now;
    if (m_received != m_request.size) {
        return Fail(UpdateError::Incomplete);
    }
    if (!m_writer->Close()) {
        End(UpdateOutcome::StorageFailed);
        return Fail(UpdateError::Storage);
    }
    const std::expected<std::uint32_t, UpdateError> crc = VerifyReadBack();
    if (!crc) {
        End(crc.error() == UpdateError::VerifyFailed ? UpdateOutcome::VerifyFailed
                                                     : UpdateOutcome::StorageFailed);
        return Fail(crc.error());
    }

    const SlotImage image{.size = m_request.size, .crc32 = *crc, .version = m_request.version};
    const BootState next =
        BuildUpdateSwitch(m_current ? std::optional{m_current->state} : std::nullopt, image);
    // Goes to the stale copy: a power loss here leaves the old record in force.
    if (!m_bootState->Write(PlanBootStateWrite(m_current, next))) {
        End(UpdateOutcome::StorageFailed);
        return Fail(UpdateError::Storage);
    }
    m_policy->EnterNormal();
    m_state = State::Switched;
    m_lastOutcome = UpdateOutcome::Switched;
    return UpdateSwitched{.slot = m_target, .image = image};
}

std::expected<void, UpdateFailure> UpdateSession::Abort() noexcept {
    if (m_state != State::Receiving) {
        return Fail(UpdateError::NoSession);
    }
    End(UpdateOutcome::AbortedByHost);
    return {};
}

void UpdateSession::OnLinkLost() noexcept {
    if (m_state == State::Receiving) {
        End(UpdateOutcome::LinkLost);
    }
}

bool UpdateSession::Poll(std::chrono::milliseconds now) noexcept {
    if (m_state != State::Receiving || now - m_lastActivity < kUpdateInactivityTimeout) {
        return false;
    }
    End(UpdateOutcome::TimedOut);
    return true;
}

std::unexpected<UpdateFailure> UpdateSession::Fail(UpdateError error) const noexcept {
    return std::unexpected(
        UpdateFailure{.error = error, .nextOffset = m_state == State::Receiving ? m_received : 0});
}

void UpdateSession::End(UpdateOutcome outcome) noexcept {
    m_writer->Discard();
    m_policy->EnterNormal();
    m_state = State::Idle;
    m_lastOutcome = outcome;
}

std::expected<std::uint32_t, UpdateError> UpdateSession::VerifyReadBack() noexcept {
    Sha256 sha;
    Crc32 crc;
    std::uint32_t offset = 0;
    while (offset < m_request.size) {
        const std::size_t wanted =
            std::min<std::size_t>(m_readBack.size(), m_request.size - offset);
        const std::span<std::uint8_t> block = std::span{m_readBack}.first(wanted);
        const std::expected<std::size_t, StorageError> read = m_writer->ReadBack(offset, block);
        if (!read) {
            return std::unexpected(UpdateError::Storage);
        }
        if (*read != wanted) {
            return std::unexpected(UpdateError::VerifyFailed);  // the file is shorter
        }
        sha.Update(block);
        crc.Update(block);
        offset += static_cast<std::uint32_t>(wanted);
    }
    if (sha.Final() != m_request.sha256) {
        return std::unexpected(UpdateError::VerifyFailed);
    }
    return crc.Final();
}

}  // namespace pedal
