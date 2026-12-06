/*
 *  kernel.cpp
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

#include "kernel.h"

#include <circle/bcmwatchdog.h>
#include <circle/chainboot.h>
#include <circle/sysconfig.h>

#ifdef ARM_ALLOW_MULTI_CORE
#error "The bootloader must be single core: EnableChainBoot does not support multi-core"
#endif

namespace {

constexpr const char* kFrom = "boot";
constexpr unsigned kBaudRate = 115200;
// The PL011 FIFO holds 32 bytes, about 2.8 ms at 115200 baud. Waiting lets the
// last log line out before the app or the halt takes over.
constexpr unsigned kUartDrainMs = 5;

const char* SlotName(pedal::Slot slot) {
    return slot == pedal::Slot::A ? "A" : "B";
}

const char* CopyName(pedal::BootStateCopy copy) {
    return copy == pedal::BootStateCopy::First ? "0" : "1";
}

const char* ReasonName(pedal::BootReason reason) {
    switch (reason) {
        case pedal::BootReason::Confirmed:
            return "confirmed";
        case pedal::BootReason::Trial:
            return "trial";
        case pedal::BootReason::RolledBack:
            return "rolled back";
        case pedal::BootReason::NoBootState:
            return "no boot state";
    }
    return "?";
}

const char* DecodeErrorName(pedal::DecodeError error) {
    switch (error) {
        case pedal::DecodeError::BadMagic:
            return "no record";
        case pedal::DecodeError::BadFormat:
            return "unknown format";
        case pedal::DecodeError::BadChecksum:
            return "bad CRC";
        case pedal::DecodeError::BadField:
            return "bad field";
    }
    return "?";
}

const char* ImageCheckName(pedal::ImageCheck check) {
    switch (check) {
        case pedal::ImageCheck::Ok:
            return "ok";
        case pedal::ImageCheck::Empty:
            return "empty";
        case pedal::ImageCheck::TooLarge:
            return "larger than KERNEL_MAX_SIZE";
        case pedal::ImageCheck::SizeMismatch:
            return "size differs from the record";
        case pedal::ImageCheck::CrcMismatch:
            return "CRC32 differs from the record";
    }
    return "?";
}

const char* LoadStepName(LoadStep step) {
    switch (step) {
        case LoadStep::Mount:
            return "mount";
        case LoadStep::Open:
            return "open app.bin";
        case LoadStep::Size:
            return "size check";
        case LoadStep::NoMemory:
            return "allocate";
        case LoadStep::Read:
            return "read";
        case LoadStep::Crc:
            return "CRC32 check";
    }
    return "?";
}

}  // namespace

CKernel::CKernel()
    : m_Timer(&m_Interrupt),
      m_Logger(LogDebug, &m_Timer),
      m_EMMC(&m_Interrupt, &m_Timer, nullptr) {}

bool CKernel::Initialize() {
    // The log always goes to the UART, whatever cmdline.txt says: the app
    // shares cmdline.txt and may log elsewhere.
    return m_Serial.Initialize(kBaudRate) && m_Logger.Initialize(&m_Serial) &&
           m_Interrupt.Initialize() && m_Timer.Initialize();
}

TShutdownMode CKernel::Run() {
    m_Logger.Write(kFrom, LogNotice, "PedalTemplate bootloader, built " __DATE__ " " __TIME__);

    if (!m_EMMC.Initialize()) {
        return Halt("SD card not readable");
    }
    if (!m_Media.Initialize()) {
        return Halt("partition 1 not found");
    }

    const std::optional<pedal::SelectedBootState> current = ReadBootState();
    const pedal::BootDecision decision = ApplyRecordWrite(current, pedal::DecideBoot(current));

    for (std::size_t i = 0; i < decision.order.size(); ++i) {
        const pedal::Slot slot = decision.order.at(i);
        const std::optional<pedal::SlotImage> recorded =
            decision.verifyAgainstRecord && current ? std::optional{current->state.Image(slot)}
                                                    : std::nullopt;
        // The watchdog guards the new firmware only, never the fallback.
        if (TryBoot(slot, recorded, decision.startWatchdog && i == 0)) {
            return ShutdownChainBoot;
        }
        if (i + 1 < decision.order.size()) {
            m_Logger.Write(kFrom, LogWarning, "falling back to slot %s",
                           SlotName(decision.order.at(i + 1)));
        }
    }
    return Halt("no slot holds a verified image");
}

std::optional<pedal::SelectedBootState> CKernel::ReadBootState() {
    std::array<pedal::DecodeResult, 2> copies{std::unexpected(pedal::DecodeError::BadMagic),
                                              std::unexpected(pedal::DecodeError::BadMagic)};
    for (const pedal::BootStateCopy copy :
         {pedal::BootStateCopy::First, pedal::BootStateCopy::Second}) {
        const std::optional<pedal::DecodeResult> result = m_Media.ReadCopy(copy);
        pedal::DecodeResult& slot = copies.at(static_cast<std::size_t>(copy));
        if (!result) {
            m_Logger.Write(kFrom, LogError, "boot state copy %s: read error", CopyName(copy));
            continue;
        }
        slot = *result;
        if (slot) {
            m_Logger.Write(kFrom, LogNotice,
                           "boot state copy %s: sequence %u, active %s, previous %s, trial %u, "
                           "attempts %u",
                           CopyName(copy), slot->sequence, SlotName(slot->active),
                           SlotName(slot->previous), slot->trial ? 1U : 0U,
                           static_cast<unsigned>(slot->attemptsLeft));
        } else {
            m_Logger.Write(kFrom, LogWarning, "boot state copy %s: %s", CopyName(copy),
                           DecodeErrorName(slot.error()));
        }
    }

    const std::optional<pedal::SelectedBootState> selected =
        pedal::SelectBootState(std::get<0>(copies), std::get<1>(copies));
    if (selected) {
        m_Logger.Write(kFrom, LogNotice, "using boot state copy %s", CopyName(selected->copy));
    } else {
        m_Logger.Write(kFrom, LogWarning, "boot state missing: trying slot A, then slot B");
    }
    return selected;
}

pedal::BootDecision CKernel::ApplyRecordWrite(
    const std::optional<pedal::SelectedBootState>& current, const pedal::BootDecision& decision) {
    m_Logger.Write(kFrom, LogNotice, "decision: %s, order %s then %s%s",
                   ReasonName(decision.reason), SlotName(decision.order.at(0)),
                   SlotName(decision.order.at(1)), decision.startWatchdog ? ", watchdog" : "");
    if (!decision.recordToWrite) {
        return decision;
    }

    // Always the stale copy: a power loss here leaves the current record intact.
    const pedal::BootStateWrite write = pedal::PlanBootStateWrite(current, *decision.recordToWrite);
    if (m_Media.WriteCopy(write)) {
        m_Logger.Write(kFrom, LogNotice,
                       "wrote boot state copy %s: sequence %u, active %s, trial %u, attempts %u",
                       CopyName(write.target), write.state.sequence, SlotName(write.state.active),
                       write.state.trial ? 1U : 0U,
                       static_cast<unsigned>(write.state.attemptsLeft));
        return decision;
    }

    const pedal::BootDecision fallback = pedal::WithoutRecordWrite(decision);
    m_Logger.Write(kFrom, LogError, "writing boot state copy %s failed: order %s then %s",
                   CopyName(write.target), SlotName(fallback.order.at(0)),
                   SlotName(fallback.order.at(1)));
    return fallback;
}

bool CKernel::TryBoot(pedal::Slot slot, const std::optional<pedal::SlotImage>& recorded,
                      bool startWatchdog) {
    const auto loaded = m_Media.LoadImage(slot, recorded);
    if (!loaded) {
        const LoadFailure& failure = loaded.error();
        if (failure.step == LoadStep::Size || failure.step == LoadStep::Crc) {
            m_Logger.Write(kFrom, LogError, "slot %s: %s failed (%llu bytes): %s", SlotName(slot),
                           LoadStepName(failure.step),
                           static_cast<unsigned long long>(failure.size),
                           ImageCheckName(failure.check));
        } else {
            m_Logger.Write(kFrom, LogError, "slot %s: %s failed (FatFs %u)", SlotName(slot),
                           LoadStepName(failure.step), failure.fatfsResult);
        }
        return false;
    }

    m_Logger.Write(kFrom, LogNotice, "slot %s: app.bin verified, %u bytes, CRC32 %08X%s",
                   SlotName(slot), static_cast<unsigned>(loaded->bytes.size()), loaded->crc32,
                   recorded ? "" : " (no record to compare)");
    if (startWatchdog) {
        CBcmWatchdog watchdog;
        watchdog.Start(pedal::kTrialWatchdogSeconds);
        m_Logger.Write(kFrom, LogNotice, "watchdog started: %u s", pedal::kTrialWatchdogSeconds);
    }
    m_Logger.Write(kFrom, LogNotice, "chainloading slot %s", SlotName(slot));
    CTimer::SimpleMsDelay(kUartDrainMs);
    EnableChainBoot(loaded->bytes.data(), loaded->bytes.size());
    return true;
}

TShutdownMode CKernel::Halt(const char* reason) {
    // No GPIO is touched on the way down: the relay stays unpowered (bypass).
    m_Logger.Write(kFrom, LogPanic, "halted: %s", reason);
    CTimer::SimpleMsDelay(kUartDrainMs);
    return ShutdownHalt;
}
