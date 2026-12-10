/*
 *  boot_state.cpp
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

#include <pedal/boot_state.h>

#include <pedal/crc32.h>

namespace pedal {

namespace {

// Record layout (design D3). Offsets are bytes from the start of the record.
constexpr std::size_t kOffsetMagic = 0;
constexpr std::size_t kOffsetFormat = 4;
constexpr std::size_t kOffsetSequence = 8;
constexpr std::size_t kOffsetActive = 12;
constexpr std::size_t kOffsetPrevious = 13;
constexpr std::size_t kOffsetTrial = 14;
constexpr std::size_t kOffsetAttempts = 15;
constexpr std::size_t kOffsetSizeA = 16;
constexpr std::size_t kOffsetSizeB = 20;
constexpr std::size_t kOffsetCrcA = 24;
constexpr std::size_t kOffsetCrcB = 28;
constexpr std::size_t kOffsetVersionA = 32;
constexpr std::size_t kOffsetVersionB = 36;
constexpr std::size_t kOffsetLastTrial = 40;
// Bytes 41 to 59 are reserved: written as zero, covered by the CRC. Byte 40
// was reserved before it held lastTrial: older records read as None.
constexpr std::size_t kOffsetCrc = 60;

constexpr std::uint32_t kMagic = 0x5342'4450U;  // "PDBS" in byte order, little endian
constexpr std::uint16_t kFormat = 1;
constexpr unsigned kBitsPerByte = 8;

using Record = std::span<std::uint8_t, kBootStateRecordSize>;
using ConstRecord = std::span<const std::uint8_t, kBootStateRecordSize>;

template <std::size_t Offset, typename T>
constexpr void Store(Record record, T value) {
    for (std::uint8_t& byte : record.subspan<Offset, sizeof(T)>()) {
        byte = static_cast<std::uint8_t>(value);
        value = static_cast<T>(value >> kBitsPerByte);
    }
}

template <std::size_t Offset, typename T>
constexpr T Load(ConstRecord record) {
    const auto bytes = record.subspan<Offset, sizeof(T)>();
    T value = 0;
    for (auto it = bytes.rbegin(); it != bytes.rend(); ++it) {
        value = static_cast<T>((value << kBitsPerByte) | *it);
    }
    return value;
}

constexpr std::uint32_t RecordCrc(ConstRecord record) {
    return ComputeCrc32(record.first<kOffsetCrc>());
}

constexpr std::optional<Slot> ToSlot(std::uint8_t value) {
    switch (value) {
        case static_cast<std::uint8_t>(Slot::A):
            return Slot::A;
        case static_cast<std::uint8_t>(Slot::B):
            return Slot::B;
        default:
            return std::nullopt;
    }
}

// Serial-number arithmetic (RFC 1982 style): true if a was written after b.
constexpr bool IsNewer(std::uint32_t a, std::uint32_t b) {
    return static_cast<std::int32_t>(a - b) > 0;
}

// Slot to fall back to: the previous slot, or the other slot if a record
// names the active slot as its own previous one.
constexpr Slot FallbackSlot(const BootState& state) {
    return state.previous != state.active ? state.previous : OtherSlot(state.active);
}

}  // namespace

BootStateRecord EncodeBootState(const BootState& state) noexcept {
    BootStateRecord record{};
    const Record out{record};
    Store<kOffsetMagic>(out, kMagic);
    Store<kOffsetFormat>(out, kFormat);
    Store<kOffsetSequence>(out, state.sequence);
    Store<kOffsetActive>(out, static_cast<std::uint8_t>(state.active));
    Store<kOffsetPrevious>(out, static_cast<std::uint8_t>(state.previous));
    Store<kOffsetTrial>(out, static_cast<std::uint8_t>(state.trial ? 1 : 0));
    Store<kOffsetAttempts>(out, state.attemptsLeft);
    Store<kOffsetSizeA>(out, state.Image(Slot::A).size);
    Store<kOffsetSizeB>(out, state.Image(Slot::B).size);
    Store<kOffsetCrcA>(out, state.Image(Slot::A).crc32);
    Store<kOffsetCrcB>(out, state.Image(Slot::B).crc32);
    Store<kOffsetVersionA>(out, state.Image(Slot::A).version);
    Store<kOffsetVersionB>(out, state.Image(Slot::B).version);
    Store<kOffsetLastTrial>(out, static_cast<std::uint8_t>(state.lastTrial));
    Store<kOffsetCrc>(out, RecordCrc(record));
    return record;
}

DecodeResult DecodeBootState(ConstRecord record) noexcept {
    // Magic and format first: a record of another format may keep its CRC
    // elsewhere, so its CRC is only checked once the layout is known.
    if (Load<kOffsetMagic, std::uint32_t>(record) != kMagic) {
        return std::unexpected(DecodeError::BadMagic);
    }
    if (Load<kOffsetFormat, std::uint16_t>(record) != kFormat) {
        return std::unexpected(DecodeError::BadFormat);
    }
    if (Load<kOffsetCrc, std::uint32_t>(record) != RecordCrc(record)) {
        return std::unexpected(DecodeError::BadChecksum);
    }

    const auto active = ToSlot(Load<kOffsetActive, std::uint8_t>(record));
    const auto previous = ToSlot(Load<kOffsetPrevious, std::uint8_t>(record));
    const auto trial = Load<kOffsetTrial, std::uint8_t>(record);
    const auto lastTrial = Load<kOffsetLastTrial, std::uint8_t>(record);
    if (!active || !previous || trial > 1 ||
        lastTrial > static_cast<std::uint8_t>(TrialResult::RolledBack)) {
        return std::unexpected(DecodeError::BadField);
    }

    BootState state{
        .sequence = Load<kOffsetSequence, std::uint32_t>(record),
        .active = *active,
        .previous = *previous,
        .trial = trial == 1,
        .attemptsLeft = Load<kOffsetAttempts, std::uint8_t>(record),
        .slots = {},
        .lastTrial = static_cast<TrialResult>(lastTrial),
    };
    state.Image(Slot::A) = SlotImage{.size = Load<kOffsetSizeA, std::uint32_t>(record),
                                     .crc32 = Load<kOffsetCrcA, std::uint32_t>(record),
                                     .version = Load<kOffsetVersionA, std::uint32_t>(record)};
    state.Image(Slot::B) = SlotImage{.size = Load<kOffsetSizeB, std::uint32_t>(record),
                                     .crc32 = Load<kOffsetCrcB, std::uint32_t>(record),
                                     .version = Load<kOffsetVersionB, std::uint32_t>(record)};
    return state;
}

std::optional<SelectedBootState> SelectBootState(const DecodeResult& first,
                                                 const DecodeResult& second) noexcept {
    if (first && (!second || !IsNewer(second->sequence, first->sequence))) {
        return SelectedBootState{.state = *first, .copy = BootStateCopy::First};
    }
    if (second) {
        return SelectedBootState{.state = *second, .copy = BootStateCopy::Second};
    }
    return std::nullopt;
}

BootStateWrite PlanBootStateWrite(const std::optional<SelectedBootState>& current,
                                  BootState next) noexcept {
    if (!current) {
        next.sequence = 1;
        return BootStateWrite{.target = BootStateCopy::First, .state = next};
    }
    next.sequence = current->state.sequence + 1;  // wraps to 0 by design
    const BootStateCopy target =
        current->copy == BootStateCopy::First ? BootStateCopy::Second : BootStateCopy::First;
    return BootStateWrite{.target = target, .state = next};
}

BootDecision DecideBoot(const std::optional<SelectedBootState>& current) noexcept {
    if (!current) {
        return BootDecision{.reason = BootReason::NoBootState,
                            .order = {Slot::A, Slot::B},
                            .verifyAgainstRecord = false,
                            .startWatchdog = false,
                            .recordToWrite = std::nullopt};
    }

    const BootState& state = current->state;
    const Slot fallback = FallbackSlot(state);

    if (!state.trial) {
        return BootDecision{.reason = BootReason::Confirmed,
                            .order = {state.active, fallback},
                            .verifyAgainstRecord = true,
                            .startWatchdog = false,
                            .recordToWrite = std::nullopt};
    }

    if (state.attemptsLeft > 0) {
        BootState next = state;
        --next.attemptsLeft;
        return BootDecision{.reason = BootReason::Trial,
                            .order = {state.active, fallback},
                            .verifyAgainstRecord = true,
                            .startWatchdog = true,
                            .recordToWrite = next};
    }

    BootState rolledBack = state;
    rolledBack.active = fallback;
    rolledBack.previous = state.active;
    rolledBack.trial = false;
    rolledBack.attemptsLeft = 0;
    rolledBack.lastTrial = TrialResult::RolledBack;
    return BootDecision{.reason = BootReason::RolledBack,
                        .order = {fallback, state.active},
                        .verifyAgainstRecord = true,
                        .startWatchdog = false,
                        .recordToWrite = rolledBack};
}

BootDecision WithoutRecordWrite(BootDecision decision) noexcept {
    if (decision.reason == BootReason::Trial) {
        decision.order = {std::get<1>(decision.order), std::get<0>(decision.order)};
        decision.startWatchdog = false;
    }
    decision.recordToWrite = std::nullopt;
    return decision;
}

ImageCheck CheckImageSize(std::uint64_t size, const std::optional<SlotImage>& recorded) noexcept {
    if (size == 0) {
        return ImageCheck::Empty;
    }
    if (size > kKernelMaxSize) {
        return ImageCheck::TooLarge;
    }
    if (recorded && size != recorded->size) {
        return ImageCheck::SizeMismatch;
    }
    return ImageCheck::Ok;
}

ImageCheck CheckImageCrc(std::uint32_t crc, const std::optional<SlotImage>& recorded) noexcept {
    return recorded && crc != recorded->crc32 ? ImageCheck::CrcMismatch : ImageCheck::Ok;
}

BootState BuildInitialBootState(const SlotImage& image) noexcept {
    return BootState{.sequence = 1,
                     .active = Slot::A,
                     .previous = Slot::B,
                     .trial = false,
                     .attemptsLeft = 0,
                     .slots = {image, image},
                     .lastTrial = TrialResult::None};
}

BootState BuildUpdateSwitch(const std::optional<BootState>& current,
                            const SlotImage& newImage) noexcept {
    const Slot target = UpdateTargetSlot(current);
    BootState next = current.value_or(BootState{.active = OtherSlot(target)});
    next.previous = next.active;
    next.active = target;
    next.trial = true;
    next.attemptsLeft = kTrialAttempts;
    next.lastTrial = TrialResult::None;
    next.Image(target) = newImage;
    return next;
}

std::optional<BootState> BuildTrialConfirmed(const BootState& current) noexcept {
    if (!current.trial) {
        return std::nullopt;
    }
    BootState next = current;
    next.trial = false;
    next.attemptsLeft = 0;
    next.lastTrial = TrialResult::Confirmed;
    return next;
}

}  // namespace pedal
