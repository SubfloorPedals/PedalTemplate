/*
 *  test_boot_state.cpp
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

// Included first to check that the header is self-contained.
#include <pedal/boot_state.h>

#include <pedal/crc32.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

using pedal::BootDecision;
using pedal::BootReason;
using pedal::BootState;
using pedal::BootStateCopy;
using pedal::BootStateRecord;
using pedal::DecodeBootState;
using pedal::DecodeError;
using pedal::EncodeBootState;
using pedal::ImageCheck;
using pedal::SelectedBootState;
using pedal::Slot;
using pedal::SlotImage;

namespace {

// Record offsets restated from design D3, independently of boot_state.cpp.
constexpr std::size_t kOffsetActive = 12;
constexpr std::size_t kOffsetPrevious = 13;
constexpr std::size_t kOffsetTrial = 14;
constexpr std::size_t kOffsetSizeB = 20;
constexpr std::size_t kOffsetLastTrial = 40;
constexpr std::size_t kOffsetReserved = 41;
constexpr std::size_t kCrcOffset = 60;
constexpr unsigned kBitsPerByte = 8;
constexpr std::uint8_t kErasedByte = 0xFF;       // erased flash
constexpr std::uint8_t kInvalidSlot = 0xFF;      // neither A (0) nor B (1)
constexpr std::uint8_t kInvalidFlag = 2;         // trial is 0 or 1
constexpr std::uint8_t kInvalidTrialResult = 3;  // lastTrial is 0, 1 or 2
constexpr std::uint32_t kSizeA = 0x0012'3456;
constexpr std::uint32_t kCrcA = 0xCAFE'BABE;
constexpr std::uint32_t kVersionA = 0x0001'0200;  // 1.2.0
constexpr std::uint32_t kSizeB = 0x0020'0000;
constexpr std::uint32_t kCrcB = 0xDEAD'BEEF;
constexpr std::uint32_t kVersionB = 0x0001'0300;  // 1.3.0

BootState ConfirmedOnA(std::uint32_t sequence = 7) {
    return BootState{
        .sequence = sequence,
        .active = Slot::A,
        .previous = Slot::B,
        .trial = false,
        .attemptsLeft = 0,
        .slots = {SlotImage{.size = kSizeA, .crc32 = kCrcA, .version = kVersionA},
                  SlotImage{.size = kSizeB, .crc32 = kCrcB, .version = kVersionB}},
        .lastTrial = pedal::TrialResult::Confirmed,
    };
}

BootState TrialOnB(std::uint8_t attempts, std::uint32_t sequence = 8) {
    BootState state = ConfirmedOnA(sequence);
    state.active = Slot::B;
    state.previous = Slot::A;
    state.trial = true;
    state.attemptsLeft = attempts;
    return state;
}

std::uint32_t ReadLe32(const BootStateRecord& record, std::size_t offset) {
    std::uint32_t value = 0;
    for (std::size_t i = 4; i > 0; --i) {
        value = (value << kBitsPerByte) | record.at(offset + i - 1);
    }
    return value;
}

// Recomputes the record CRC after a test changed a field on purpose.
void Reseal(BootStateRecord& record) {
    const std::uint32_t crc = pedal::ComputeCrc32(std::span{record}.first(kCrcOffset));
    for (std::size_t i = 0; i < 4; ++i) {
        record.at(kCrcOffset + i) = static_cast<std::uint8_t>(crc >> (kBitsPerByte * i));
    }
}

pedal::DecodeResult Valid(const BootState& state) {
    return state;
}

pedal::DecodeResult Invalid() {
    return std::unexpected(DecodeError::BadChecksum);
}

}  // namespace

// --- 4.1 encoding and decoding ----------------------------------------------

TEST_CASE("boot-state record round-trips every field") {
    BootState rolledBack = ConfirmedOnA();
    rolledBack.lastTrial = pedal::TrialResult::RolledBack;
    for (const BootState& state :
         {ConfirmedOnA(), TrialOnB(3), TrialOnB(0, 0xFFFF'FFFF), rolledBack}) {
        const BootStateRecord record = EncodeBootState(state);
        const auto decoded = DecodeBootState(record);
        REQUIRE(decoded.has_value());
        CHECK(*decoded == state);
    }
}

TEST_CASE("boot-state record has the documented little-endian layout") {
    const BootStateRecord record = EncodeBootState(TrialOnB(3, 0x0102'0304));
    REQUIRE(record.size() == 64);

    CHECK(record.at(0) == 'P');  // magic "PDBS" in byte order
    CHECK(record.at(1) == 'D');
    CHECK(record.at(2) == 'B');
    CHECK(record.at(3) == 'S');
    CHECK(record.at(4) == 1);  // format 1, little endian
    CHECK(record.at(5) == 0);
    CHECK(ReadLe32(record, 8) == 0x0102'0304U);  // sequence
    CHECK(record.at(12) == 1);                   // active = B
    CHECK(record.at(13) == 0);                   // previous = A
    CHECK(record.at(14) == 1);                   // trial
    CHECK(record.at(15) == 3);                   // attempts left
    CHECK(ReadLe32(record, 16) == kSizeA);
    CHECK(ReadLe32(record, 20) == kSizeB);
    CHECK(ReadLe32(record, 24) == kCrcA);
    CHECK(ReadLe32(record, 28) == kCrcB);
    CHECK(ReadLe32(record, 32) == kVersionA);
    CHECK(ReadLe32(record, 36) == kVersionB);
    CHECK(record.at(kOffsetLastTrial) == 1);  // confirmed (from ConfirmedOnA)
    for (std::size_t offset = kOffsetReserved; offset < kCrcOffset; ++offset) {
        CHECK(record.at(offset) == 0);  // reserved
    }
    CHECK(ReadLe32(record, kCrcOffset) == pedal::ComputeCrc32(std::span{record}.first(kCrcOffset)));
}

// --- 4.3 corrupted records --------------------------------------------------

TEST_CASE("boot-state record with a bad magic is rejected") {
    BootStateRecord record = EncodeBootState(ConfirmedOnA());
    record.at(0) = 'X';
    Reseal(record);
    CHECK(DecodeBootState(record).error() == DecodeError::BadMagic);
}

TEST_CASE("boot-state record with an unknown format is rejected") {
    BootStateRecord record = EncodeBootState(ConfirmedOnA());
    record.at(4) = 2;
    Reseal(record);
    CHECK(DecodeBootState(record).error() == DecodeError::BadFormat);
}

TEST_CASE("boot-state record with any single flipped bit is rejected") {
    const BootStateRecord original = EncodeBootState(TrialOnB(3));
    for (std::size_t byte = 0; byte < original.size(); ++byte) {
        for (unsigned bit = 0; bit < kBitsPerByte; ++bit) {
            CAPTURE(byte);
            CAPTURE(bit);
            BootStateRecord record = original;
            record.at(byte) ^= static_cast<std::uint8_t>(1U << bit);
            CHECK_FALSE(DecodeBootState(record).has_value());
        }
    }
}

TEST_CASE("boot-state record with a correct CRC but out-of-range fields is rejected") {
    SUBCASE("active slot") {
        BootStateRecord record = EncodeBootState(ConfirmedOnA());
        record.at(kOffsetActive) = kInvalidFlag;
        Reseal(record);
        CHECK(DecodeBootState(record).error() == DecodeError::BadField);
    }
    SUBCASE("previous slot") {
        BootStateRecord record = EncodeBootState(ConfirmedOnA());
        record.at(kOffsetPrevious) = kInvalidSlot;
        Reseal(record);
        CHECK(DecodeBootState(record).error() == DecodeError::BadField);
    }
    SUBCASE("trial flag") {
        BootStateRecord record = EncodeBootState(ConfirmedOnA());
        record.at(kOffsetTrial) = kInvalidFlag;
        Reseal(record);
        CHECK(DecodeBootState(record).error() == DecodeError::BadField);
    }
    SUBCASE("last trial result") {
        BootStateRecord record = EncodeBootState(ConfirmedOnA());
        record.at(kOffsetLastTrial) = kInvalidTrialResult;
        Reseal(record);
        CHECK(DecodeBootState(record).error() == DecodeError::BadField);
    }
}

TEST_CASE("a record written before byte 40 held the trial result reads as none") {
    BootStateRecord record = EncodeBootState(ConfirmedOnA());
    record.at(kOffsetLastTrial) = 0;  // reserved, written as zero
    Reseal(record);
    const auto decoded = DecodeBootState(record);
    REQUIRE(decoded.has_value());
    CHECK(decoded->lastTrial == pedal::TrialResult::None);
}

TEST_CASE("an erased or zeroed sector is not a boot state") {
    BootStateRecord record{};
    CHECK(DecodeBootState(record).error() == DecodeError::BadMagic);
    record.fill(kErasedByte);
    CHECK(DecodeBootState(record).error() == DecodeError::BadMagic);
}

// --- 4.4 copy selection -----------------------------------------------------

TEST_CASE("selection uses the valid copy with the higher sequence") {
    const auto selected = pedal::SelectBootState(Valid(ConfirmedOnA(7)), Valid(ConfirmedOnA(8)));
    REQUIRE(selected.has_value());
    CHECK(selected->copy == BootStateCopy::Second);
    CHECK(selected->state.sequence == 8);

    const auto reversed = pedal::SelectBootState(Valid(ConfirmedOnA(8)), Valid(ConfirmedOnA(7)));
    REQUIRE(reversed.has_value());
    CHECK(reversed->copy == BootStateCopy::First);
}

TEST_CASE("selection falls back to the older copy when the newer one is torn") {
    constexpr std::uint32_t kTornSequence = 9;
    constexpr std::uint8_t kFlippedBit = 0x10;
    BootStateRecord torn = EncodeBootState(TrialOnB(3, kTornSequence));
    torn.at(kOffsetSizeB) ^= kFlippedBit;  // power failed during the write of copy 1
    const auto selected = pedal::SelectBootState(DecodeBootState(EncodeBootState(ConfirmedOnA(8))),
                                                 DecodeBootState(torn));
    REQUIRE(selected.has_value());
    CHECK(selected->copy == BootStateCopy::First);
    CHECK(selected->state == ConfirmedOnA(8));
}

TEST_CASE("selection reports no boot state when both copies are invalid") {
    CHECK_FALSE(pedal::SelectBootState(Invalid(), Invalid()).has_value());
}

TEST_CASE("selection uses the only valid copy") {
    const auto onlySecond = pedal::SelectBootState(Invalid(), Valid(ConfirmedOnA(3)));
    REQUIRE(onlySecond.has_value());
    CHECK(onlySecond->copy == BootStateCopy::Second);
    const auto onlyFirst = pedal::SelectBootState(Valid(ConfirmedOnA(3)), Invalid());
    REQUIRE(onlyFirst.has_value());
    CHECK(onlyFirst->copy == BootStateCopy::First);
}

TEST_CASE("selection handles sequence wrap-around with serial-number arithmetic") {
    const auto selected =
        pedal::SelectBootState(Valid(ConfirmedOnA(0xFFFF'FFFF)), Valid(ConfirmedOnA(0)));
    REQUIRE(selected.has_value());
    CHECK(selected->copy == BootStateCopy::Second);  // 0 follows 0xFFFFFFFF

    const auto selected2 =
        pedal::SelectBootState(Valid(ConfirmedOnA(1)), Valid(ConfirmedOnA(0xFFFF'FFFE)));
    REQUIRE(selected2.has_value());
    CHECK(selected2->copy == BootStateCopy::First);
}

// --- 4.6 next write target --------------------------------------------------

TEST_CASE("the next write always goes to the stale copy with the next sequence") {
    const auto plan0 = pedal::PlanBootStateWrite(
        SelectedBootState{.state = ConfirmedOnA(7), .copy = BootStateCopy::First}, TrialOnB(3));
    CHECK(plan0.target == BootStateCopy::Second);
    CHECK(plan0.state.sequence == 8);
    CHECK(plan0.state.active == Slot::B);

    const auto plan1 = pedal::PlanBootStateWrite(
        SelectedBootState{.state = ConfirmedOnA(8), .copy = BootStateCopy::Second}, TrialOnB(3));
    CHECK(plan1.target == BootStateCopy::First);
    CHECK(plan1.state.sequence == 9);
}

TEST_CASE("the next write after a missing boot state goes to the first copy") {
    const auto plan = pedal::PlanBootStateWrite(std::nullopt, ConfirmedOnA(123));
    CHECK(plan.target == BootStateCopy::First);
    CHECK(plan.state.sequence == 1);
}

TEST_CASE("the next write wraps the sequence number") {
    const auto plan = pedal::PlanBootStateWrite(
        SelectedBootState{.state = ConfirmedOnA(0xFFFF'FFFF), .copy = BootStateCopy::First},
        ConfirmedOnA());
    CHECK(plan.state.sequence == 0);
    // ...and the wrapped record is still selected as the newer one.
    const auto selected =
        pedal::SelectBootState(Valid(ConfirmedOnA(0xFFFF'FFFF)), Valid(plan.state));
    REQUIRE(selected.has_value());
    CHECK(selected->copy == plan.target);
}

TEST_CASE("a torn write never loses the boot state") {
    // Copy 0 holds the confirmed state; an update writes its switch record to copy 1.
    const SelectedBootState current{.state = ConfirmedOnA(8), .copy = BootStateCopy::First};
    const auto plan = pedal::PlanBootStateWrite(
        current, pedal::BuildUpdateSwitch(current.state, SlotImage{.size = 1, .crc32 = 2}));
    const BootStateRecord untouched = EncodeBootState(current.state);
    const BootStateRecord written = EncodeBootState(plan.state);

    // Power fails after any number of bytes of copy 1 reached the card.
    for (std::size_t bytesWritten = 0; bytesWritten <= written.size(); ++bytesWritten) {
        CAPTURE(bytesWritten);
        BootStateRecord partial = EncodeBootState(TrialOnB(1, 3));  // stale old content
        std::copy_n(written.begin(), bytesWritten, partial.begin());
        const auto selected =
            pedal::SelectBootState(DecodeBootState(untouched), DecodeBootState(partial));
        REQUIRE(selected.has_value());
        const bool complete = bytesWritten == written.size();
        CHECK(selected->state == (complete ? plan.state : current.state));
    }
}

// --- 4.8 boot decision ------------------------------------------------------

TEST_CASE("boot decision for a confirmed state boots the active slot first") {
    const BootDecision decision =
        pedal::DecideBoot(SelectedBootState{.state = ConfirmedOnA(), .copy = BootStateCopy::First});
    CHECK(decision.reason == pedal::BootReason::Confirmed);
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    CHECK(decision.verifyAgainstRecord);
    CHECK_FALSE(decision.startWatchdog);
    CHECK_FALSE(decision.recordToWrite.has_value());
}

TEST_CASE("boot decision for a trial with attempts left uses one attempt") {
    const BootDecision decision =
        pedal::DecideBoot(SelectedBootState{.state = TrialOnB(3), .copy = BootStateCopy::First});
    CHECK(decision.reason == pedal::BootReason::Trial);
    CHECK(decision.order == std::array{Slot::B, Slot::A});
    CHECK(decision.verifyAgainstRecord);
    CHECK(decision.startWatchdog);
    REQUIRE(decision.recordToWrite.has_value());
    BootState expected = TrialOnB(2);
    CHECK(*decision.recordToWrite == expected);
}

TEST_CASE("boot decision for an exhausted trial rolls back to the previous slot") {
    const BootDecision decision =
        pedal::DecideBoot(SelectedBootState{.state = TrialOnB(0), .copy = BootStateCopy::First});
    CHECK(decision.reason == pedal::BootReason::RolledBack);
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    CHECK(decision.verifyAgainstRecord);
    CHECK_FALSE(decision.startWatchdog);
    REQUIRE(decision.recordToWrite.has_value());
    CHECK(decision.recordToWrite->active == Slot::A);
    CHECK(decision.recordToWrite->previous == Slot::B);
    CHECK_FALSE(decision.recordToWrite->trial);
    CHECK(decision.recordToWrite->attemptsLeft == 0);
    CHECK(decision.recordToWrite->slots == TrialOnB(0).slots);  // images unchanged
    CHECK(decision.recordToWrite->lastTrial == pedal::TrialResult::RolledBack);
}

TEST_CASE("boot decision without a boot state tries A then B with any image") {
    const BootDecision decision = pedal::DecideBoot(std::nullopt);
    CHECK(decision.reason == pedal::BootReason::NoBootState);
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    CHECK_FALSE(decision.verifyAgainstRecord);
    CHECK_FALSE(decision.startWatchdog);
    CHECK_FALSE(decision.recordToWrite.has_value());
}

TEST_CASE("boot decision falls back to the other slot when previous equals active") {
    BootState state = TrialOnB(0);
    state.previous = Slot::B;  // e.g. a record written by a buggy tool
    const BootDecision decision =
        pedal::DecideBoot(SelectedBootState{.state = state, .copy = BootStateCopy::First});
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    REQUIRE(decision.recordToWrite.has_value());
    CHECK(decision.recordToWrite->active == Slot::A);
}

// --- 4.10 record builders ---------------------------------------------------

TEST_CASE("update switch record activates the inactive slot on trial") {
    const SlotImage image{.size = 0x1000, .crc32 = 0x1234'5678, .version = 0x0002'0000};
    const BootState next = pedal::BuildUpdateSwitch(ConfirmedOnA(), image);
    CHECK(next.active == Slot::B);
    CHECK(next.previous == Slot::A);
    CHECK(next.trial);
    CHECK(next.attemptsLeft == pedal::kTrialAttempts);
    CHECK(next.slots.at(1) == image);
    CHECK(next.slots.at(0) == ConfirmedOnA().slots.at(0));  // old slot untouched
    CHECK(next.lastTrial == pedal::TrialResult::None);      // until the trial ends
}

TEST_CASE("update switch record without a boot state writes slot A") {
    const SlotImage image{.size = 0x1000, .crc32 = 0x1234'5678, .version = 1};
    const BootState next = pedal::BuildUpdateSwitch(std::nullopt, image);
    CHECK(next.active == Slot::A);
    CHECK(next.previous == Slot::B);
    CHECK(next.trial);
    CHECK(next.slots.at(0) == image);
    CHECK(next.slots.at(1) == SlotImage{});  // unknown image: never matches a real file
}

TEST_CASE("update switch targets the inactive slot even during a pending trial") {
    const SlotImage image{.size = 0x2000, .crc32 = 0x0BAD'F00D, .version = 3};
    const BootState next = pedal::BuildUpdateSwitch(TrialOnB(2), image);
    CHECK(next.active == Slot::A);
    CHECK(next.previous == Slot::B);
    CHECK(next.slots.at(0) == image);
}

TEST_CASE("update target slot is the inactive slot, slot A without a boot state") {
    static_assert(pedal::UpdateTargetSlot(std::nullopt) == Slot::A);
    CHECK(pedal::UpdateTargetSlot(ConfirmedOnA()) == Slot::B);
    CHECK(pedal::UpdateTargetSlot(TrialOnB(1)) == Slot::A);
    CHECK(pedal::UpdateTargetSlot(ConfirmedOnA()) ==
          pedal::BuildUpdateSwitch(ConfirmedOnA(), SlotImage{}).active);
}

TEST_CASE("trial confirmed record clears the trial and keeps everything else") {
    const auto confirmed = pedal::BuildTrialConfirmed(TrialOnB(2));
    REQUIRE(confirmed.has_value());
    CHECK_FALSE(confirmed->trial);
    CHECK(confirmed->attemptsLeft == 0);
    CHECK(confirmed->active == Slot::B);
    CHECK(confirmed->previous == Slot::A);
    CHECK(confirmed->slots == TrialOnB(2).slots);
    CHECK(confirmed->lastTrial == pedal::TrialResult::Confirmed);
}

TEST_CASE("trial confirmed record is not needed when no trial is pending") {
    CHECK_FALSE(pedal::BuildTrialConfirmed(ConfirmedOnA()).has_value());
}

// --- 10.7 image verification -------------------------------------------------

TEST_CASE("image size is checked against the limit and the record") {
    const SlotImage recorded{.size = kSizeA, .crc32 = kCrcA, .version = kVersionA};
    CHECK(pedal::CheckImageSize(kSizeA, recorded) == ImageCheck::Ok);
    CHECK(pedal::CheckImageSize(kSizeA + 1, recorded) == ImageCheck::SizeMismatch);
    CHECK(pedal::CheckImageSize(0, recorded) == ImageCheck::Empty);
    CHECK(pedal::CheckImageSize(std::uint64_t{pedal::kKernelMaxSize} + 1, recorded) ==
          ImageCheck::TooLarge);
}

TEST_CASE("without a record any image up to the limit passes") {
    CHECK(pedal::CheckImageSize(1, std::nullopt) == ImageCheck::Ok);
    CHECK(pedal::CheckImageSize(pedal::kKernelMaxSize, std::nullopt) == ImageCheck::Ok);
    CHECK(pedal::CheckImageSize(std::uint64_t{pedal::kKernelMaxSize} + 1, std::nullopt) ==
          ImageCheck::TooLarge);
    CHECK(pedal::CheckImageSize(0, std::nullopt) == ImageCheck::Empty);
    CHECK(pedal::CheckImageCrc(kCrcB, std::nullopt) == ImageCheck::Ok);
}

TEST_CASE("image CRC32 is checked against the record") {
    const SlotImage recorded{.size = kSizeA, .crc32 = kCrcA, .version = kVersionA};
    CHECK(pedal::CheckImageCrc(kCrcA, recorded) == ImageCheck::Ok);
    CHECK(pedal::CheckImageCrc(kCrcB, recorded) == ImageCheck::CrcMismatch);
}

TEST_CASE("a trial whose record cannot be written boots the previous slot") {
    const BootDecision decision = pedal::WithoutRecordWrite(
        pedal::DecideBoot(SelectedBootState{.state = TrialOnB(2), .copy = BootStateCopy::First}));
    CHECK(decision.reason == BootReason::Trial);
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    CHECK_FALSE(decision.startWatchdog);
    CHECK_FALSE(decision.recordToWrite.has_value());
}

TEST_CASE("a rollback whose record cannot be written still boots the previous slot") {
    const BootDecision decision = pedal::WithoutRecordWrite(
        pedal::DecideBoot(SelectedBootState{.state = TrialOnB(0), .copy = BootStateCopy::First}));
    CHECK(decision.reason == BootReason::RolledBack);
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    CHECK_FALSE(decision.recordToWrite.has_value());
}

TEST_CASE("a fresh card image boots slot A confirmed, with slot B as identical fallback") {
    constexpr SlotImage kImage{.size = 123456, .crc32 = 0xCAFE'F00DU, .version = 0};
    const BootState initial = pedal::BuildInitialBootState(kImage);
    CHECK(initial.sequence == 1);
    CHECK(initial.Image(Slot::A) == kImage);
    CHECK(initial.Image(Slot::B) == kImage);

    // Both copies hold the record; the bootloader then boots A without writing.
    const BootStateRecord record = EncodeBootState(initial);
    const auto selected = pedal::SelectBootState(DecodeBootState(record), DecodeBootState(record));
    REQUIRE(selected.has_value());
    CHECK(selected->state == initial);
    const BootDecision decision = pedal::DecideBoot(selected);
    CHECK(decision.reason == BootReason::Confirmed);
    CHECK(decision.order == std::array{Slot::A, Slot::B});
    CHECK(decision.verifyAgainstRecord);
    CHECK_FALSE(decision.startWatchdog);
    CHECK_FALSE(decision.recordToWrite.has_value());
}
