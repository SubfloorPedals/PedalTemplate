/*
 *  test_update_session.cpp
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
#include <pedal/update_session.h>

#include <pedal/boot_state.h>
#include <pedal/crc32.h>
#include <pedal/limits.h>
#include <pedal/sha256.h>
#include <pedal/write_policy.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

using pedal::BootState;
using pedal::BootStateCopy;
using pedal::BootStateWrite;
using pedal::IBootStateStore;
using pedal::ISlotWriter;
using pedal::Partition;
using pedal::SelectedBootState;
using pedal::Slot;
using pedal::SlotImage;
using pedal::StorageError;
using pedal::StorageResult;
using pedal::UpdateError;
using pedal::UpdateOutcome;
using pedal::UpdateRequest;
using pedal::UpdateSession;
using pedal::WriteMode;
using pedal::WritePolicy;
using std::chrono::milliseconds;

namespace {

constexpr std::uint32_t kImageSize = 10'000;  // not a multiple of the chunk or read-back size
constexpr std::size_t kChunkSize = 4 * pedal::kKiB;
constexpr std::uint32_t kVersion = 0x0001'0200;
constexpr std::uint32_t kOldSequence = 7;
constexpr std::uint32_t kOldSizeA = 0x1000;
constexpr std::uint32_t kOldCrcA = 0xAAAA'0001;
constexpr std::uint32_t kOldSizeB = 0x2000;
constexpr std::uint32_t kOldCrcB = 0xBBBB'0002;
constexpr std::uint8_t kPatternStep = 31;
constexpr std::uint8_t kPatternStart = 7;
constexpr std::size_t kCorruptAt = 5'000;
constexpr std::size_t kMissingTail = 10;
constexpr int kSpecTimeoutSeconds = 30;  // firmware-update spec
constexpr milliseconds kStart{1'000};
constexpr milliseconds kTimeout = pedal::kUpdateInactivityTimeout;
constexpr milliseconds kMidway = kTimeout / 2;

std::vector<std::uint8_t> MakeImage(std::uint32_t size = kImageSize) {
    std::vector<std::uint8_t> image(size);
    std::uint8_t value = kPatternStart;
    for (std::uint8_t& byte : image) {
        byte = value;
        value = static_cast<std::uint8_t>(value + kPatternStep);
    }
    return image;
}

UpdateRequest RequestFor(const std::vector<std::uint8_t>& image) {
    return UpdateRequest{.size = static_cast<std::uint32_t>(image.size()),
                         .sha256 = pedal::ComputeSha256(image),
                         .version = kVersion};
}

BootState Confirmed(Slot active) {
    return BootState{
        .sequence = kOldSequence,
        .active = active,
        .previous = pedal::OtherSlot(active),
        .trial = false,
        .attemptsLeft = 0,
        .slots = {SlotImage{.size = kOldSizeA, .crc32 = kOldCrcA, .version = 1},
                  SlotImage{.size = kOldSizeB, .crc32 = kOldCrcB, .version = 1}},
        .lastTrial = pedal::TrialResult::None,
    };
}

// app.bin in memory. Like the framework's implementation it refuses writes the
// policy does not allow.
class FakeSlotWriter final : public ISlotWriter {
public:
    explicit FakeSlotWriter(const WritePolicy& writePolicy) : policy(&writePolicy) {}

    StorageResult Open(Slot slot) override {
        ++openCalls;
        if (!Permitted(slot)) {
            return std::unexpected(StorageError::NotPermitted);
        }
        if (failOpen) {
            return std::unexpected(StorageError::Io);
        }
        openedSlot = slot;
        isOpen = true;
        file.clear();
        return {};
    }

    StorageResult Write(std::span<const std::uint8_t> data) override {
        ++writeCalls;
        if (!isOpen || !openedSlot || !Permitted(*openedSlot)) {
            return std::unexpected(StorageError::NotPermitted);
        }
        if (failWriteAt && writeCalls == *failWriteAt) {
            return std::unexpected(StorageError::Io);
        }
        file.insert(file.end(), data.begin(), data.end());
        return {};
    }

    StorageResult Close() override {
        if (failClose) {
            return std::unexpected(StorageError::Io);
        }
        isOpen = false;
        return {};
    }

    std::expected<std::size_t, StorageError> ReadBack(std::uint32_t offset,
                                                      std::span<std::uint8_t> buffer) override {
        if (isOpen || failReadBack) {
            return std::unexpected(StorageError::Io);
        }
        std::vector<std::uint8_t> onCard = file;
        if (corruptReadBack) {
            onCard.at(kCorruptAt) ^= 1U;
        }
        if (truncateReadBack) {
            onCard.resize(onCard.size() - kMissingTail);
        }
        const std::size_t available = offset < onCard.size() ? onCard.size() - offset : 0;
        const std::size_t count = std::min(available, buffer.size());
        std::copy_n(onCard.begin() + offset, count, buffer.begin());
        return count;
    }

    void Discard() override {
        ++discardCalls;
        isOpen = false;
    }

    std::vector<std::uint8_t> file;
    std::optional<Slot> openedSlot;
    bool isOpen = false;
    int openCalls = 0;
    int writeCalls = 0;
    int discardCalls = 0;
    bool failOpen = false;
    std::optional<int> failWriteAt;  // 1-based Write call that fails
    bool failClose = false;
    bool failReadBack = false;
    bool corruptReadBack = false;
    bool truncateReadBack = false;

    const WritePolicy* policy;

private:
    [[nodiscard]] bool Permitted(Slot slot) const {
        return policy
            ->Check(pedal::SlotPartition(slot),
                    {.first = pedal::PartitionSector{.value = 0}, .count = 1})
            .has_value();
    }
};

// The two boot-state sectors as real encoded records.
class FakeBootStateStore final : public IBootStateStore {
public:
    explicit FakeBootStateStore(const WritePolicy& writePolicy) : policy(&writePolicy) {}

    std::optional<SelectedBootState> Load() override {
        return pedal::SelectBootState(pedal::DecodeBootState(std::get<0>(sectors)),
                                      pedal::DecodeBootState(std::get<1>(sectors)));
    }

    StorageResult Write(const BootStateWrite& write) override {
        const bool first = write.target == BootStateCopy::First;
        const pedal::SectorRange range{
            .first = first ? pedal::kBootStateSectorA : pedal::kBootStateSectorB, .count = 1};
        if (!policy->Check(Partition::Boot, range)) {
            return std::unexpected(StorageError::NotPermitted);
        }
        if (failWrite) {
            return std::unexpected(StorageError::Io);
        }
        ++writes;
        Seed(write.state, write.target);
        return {};
    }

    void Seed(const BootState& state, BootStateCopy copy) {
        (copy == BootStateCopy::First ? std::get<0>(sectors) : std::get<1>(sectors)) =
            pedal::EncodeBootState(state);
    }

    std::array<pedal::BootStateRecord, 2> sectors{};  // zeroed: no valid copy
    int writes = 0;
    bool failWrite = false;
    const WritePolicy* policy;
};

struct Rig {
    Rig() = default;
    explicit Rig(const BootState& state) { store.Seed(state, BootStateCopy::First); }

    // Sends image from the start in chunks of kChunkSize; false on the first rejection.
    bool SendAll(const std::vector<std::uint8_t>& image, milliseconds now = kStart) {
        const std::span<const std::uint8_t> bytes{image};
        for (std::size_t offset = 0; offset < bytes.size(); offset += kChunkSize) {
            const std::size_t count = std::min(kChunkSize, bytes.size() - offset);
            if (!session.Chunk(static_cast<std::uint32_t>(offset), bytes.subspan(offset, count),
                               now)) {
                return false;
            }
        }
        return true;
    }

    WritePolicy policy;
    FakeSlotWriter writer{policy};
    FakeBootStateStore store{policy};
    UpdateSession session{writer, store, policy};
};

// The session ended without a switch and left nothing writable but partition 4.
void CheckEndedWithoutSwitch(const Rig& rig, UpdateOutcome outcome) {
    CHECK_FALSE(rig.session.Active());
    CHECK_FALSE(rig.session.RebootPending());
    CHECK(rig.session.LastOutcome() == outcome);
    CHECK(rig.policy.Mode() == WriteMode::Normal);
    CHECK(rig.writer.discardCalls == 1);
    CHECK(rig.store.writes == 0);
}

}  // namespace

// --- 8.1 begin ---------------------------------------------------------------

TEST_CASE("begin is accepted and targets the inactive slot") {
    const auto image = MakeImage();

    SUBCASE("slot A active") {
        Rig rig{Confirmed(Slot::A)};
        const auto slot = rig.session.Begin(RequestFor(image), kStart);
        REQUIRE(slot.has_value());
        CHECK(*slot == Slot::B);
        CHECK(rig.writer.openedSlot == Slot::B);
        CHECK(rig.policy.UpdateSlot() == Slot::B);
    }
    SUBCASE("slot B active") {
        Rig rig{Confirmed(Slot::B)};
        const auto slot = rig.session.Begin(RequestFor(image), kStart);
        REQUIRE(slot.has_value());
        CHECK(*slot == Slot::A);
        CHECK(rig.policy.UpdateSlot() == Slot::A);
    }
    SUBCASE("no boot state: slot A") {
        Rig rig;
        const auto slot = rig.session.Begin(RequestFor(image), kStart);
        REQUIRE(slot.has_value());
        CHECK(*slot == Slot::A);
    }
}

TEST_CASE("begin starts a session") {
    Rig rig{Confirmed(Slot::A)};
    REQUIRE(rig.session.Begin(RequestFor(MakeImage()), kStart));
    CHECK(rig.session.Active());
    CHECK_FALSE(rig.session.RebootPending());
    CHECK(rig.policy.Mode() == WriteMode::Update);
    CHECK(rig.writer.isOpen);
    CHECK(rig.session.LastOutcome() == UpdateOutcome::None);
}

TEST_CASE("begin with a size up to the kernel limit is accepted") {
    Rig rig;
    UpdateRequest request = RequestFor(MakeImage());
    request.size = pedal::kKernelMaxSize;
    CHECK(rig.session.Begin(request, kStart).has_value());
}

TEST_CASE("begin with an image too large is rejected and writes nothing") {
    Rig rig{Confirmed(Slot::A)};
    UpdateRequest request = RequestFor(MakeImage());

    SUBCASE("above the kernel limit") {
        request.size = pedal::kKernelMaxSize + 1;
    }
    SUBCASE("empty") {
        request.size = 0;
    }

    const auto slot = rig.session.Begin(request, kStart);
    REQUIRE_FALSE(slot.has_value());
    CHECK(slot.error().error == UpdateError::InvalidSize);
    CHECK(rig.writer.openCalls == 0);
    CHECK_FALSE(rig.session.Active());
    CHECK(rig.policy.Mode() == WriteMode::Normal);
}

TEST_CASE("begin while a session is active is rejected and the session continues") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.session.Chunk(0, std::span{image}.first(kChunkSize), kStart));

    const auto second = rig.session.Begin(RequestFor(image), kStart);
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error().error == UpdateError::AlreadyActive);
    CHECK(second.error().nextOffset == kChunkSize);
    CHECK(rig.writer.openCalls == 1);
    CHECK(rig.session.Active());
    CHECK(rig.writer.file.size() == kChunkSize);
}

TEST_CASE("begin while this firmware is on trial is rejected") {
    BootState state = Confirmed(Slot::B);
    state.trial = true;
    state.attemptsLeft = 2;
    Rig rig{state};
    rig.policy.EnterTrial();

    const auto slot = rig.session.Begin(RequestFor(MakeImage()), kStart);
    REQUIRE_FALSE(slot.has_value());
    CHECK(slot.error().error == UpdateError::TrialPending);
    CHECK(rig.writer.openCalls == 0);
    CHECK(rig.policy.Mode() == WriteMode::Trial);  // untouched
}

TEST_CASE("begin fails cleanly when app.bin cannot be created") {
    Rig rig{Confirmed(Slot::A)};
    rig.writer.failOpen = true;
    const auto slot = rig.session.Begin(RequestFor(MakeImage()), kStart);
    REQUIRE_FALSE(slot.has_value());
    CHECK(slot.error().error == UpdateError::Storage);
    CHECK_FALSE(rig.session.Active());
    CHECK(rig.policy.Mode() == WriteMode::Normal);
    CHECK(rig.session.LastOutcome() == UpdateOutcome::StorageFailed);
}

// --- 8.2 chunks --------------------------------------------------------------

TEST_CASE("chunks in order are written and report the next offset") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    const std::span<const std::uint8_t> bytes{image};
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));

    auto next = rig.session.Chunk(0, bytes.first(kChunkSize), kStart);
    REQUIRE(next.has_value());
    CHECK(*next == kChunkSize);
    next = rig.session.Chunk(*next, bytes.subspan(kChunkSize), kStart);
    REQUIRE(next.has_value());
    CHECK(*next == kImageSize);
    CHECK(rig.writer.file == image);
}

TEST_CASE("an empty chunk at the expected offset changes nothing") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    const auto next = rig.session.Chunk(0, {}, kStart);
    REQUIRE(next.has_value());
    CHECK(*next == 0);
    CHECK(rig.writer.writeCalls == 0);
}

TEST_CASE("a chunk out of order is rejected with the expected offset") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    const std::span<const std::uint8_t> bytes{image};
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.session.Chunk(0, bytes.first(kChunkSize), kStart));

    std::uint32_t offset = 0;
    SUBCASE("ahead (a chunk was lost)") {
        offset = 2 * kChunkSize;
    }
    SUBCASE("behind (a chunk was repeated)") {
        offset = 0;
    }

    const auto rejected = rig.session.Chunk(offset, bytes.subspan(offset, 1), kStart);
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().error == UpdateError::UnexpectedOffset);
    CHECK(rejected.error().nextOffset == kChunkSize);
    CHECK(rig.writer.file.size() == kChunkSize);
    CHECK(rig.session.Active());

    // The host resumes at the reported offset.
    const auto resumed = rig.session.Chunk(kChunkSize, bytes.subspan(kChunkSize), kStart);
    REQUIRE(resumed.has_value());
    CHECK(rig.writer.file == image);
}

TEST_CASE("a chunk past the end of the image is rejected and writes nothing") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    const auto tooLong = MakeImage(kImageSize + 1);

    const auto rejected = rig.session.Chunk(0, tooLong, kStart);
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().error == UpdateError::PastEnd);
    CHECK(rejected.error().nextOffset == 0);
    CHECK(rig.writer.writeCalls == 0);
    CHECK(rig.session.Active());
}

TEST_CASE("a chunk without a session is rejected") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    const auto rejected = rig.session.Chunk(0, image, kStart);
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().error == UpdateError::NoSession);
    CHECK(rejected.error().nextOffset == 0);
    CHECK(rig.writer.writeCalls == 0);
}

TEST_CASE("a failed chunk write ends the session") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    rig.writer.failWriteAt = 2;
    CHECK_FALSE(rig.SendAll(image));
    CheckEndedWithoutSwitch(rig, UpdateOutcome::StorageFailed);
}

// --- 8.3 commit --------------------------------------------------------------

TEST_CASE("commit with a matching SHA-256 switches the boot state") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.SendAll(image));

    const auto switched = rig.session.Commit(kStart);
    REQUIRE(switched.has_value());
    const SlotImage expected{
        .size = kImageSize, .crc32 = pedal::ComputeCrc32(image), .version = kVersion};
    CHECK(switched->slot == Slot::B);
    CHECK(switched->image == expected);

    const auto stored = rig.store.Load();
    REQUIRE(stored.has_value());
    CHECK(stored->copy == BootStateCopy::Second);  // the stale copy was written
    CHECK(stored->state.sequence == kOldSequence + 1);
    CHECK(stored->state.active == Slot::B);
    CHECK(stored->state.previous == Slot::A);
    CHECK(stored->state.trial);
    CHECK(stored->state.attemptsLeft == pedal::kTrialAttempts);
    CHECK(stored->state.Image(Slot::B) == expected);
    CHECK(stored->state.Image(Slot::A) == Confirmed(Slot::A).Image(Slot::A));
    // The older copy still holds the confirmed record on slot A.
    CHECK(pedal::DecodeBootState(std::get<0>(rig.store.sectors)) == Confirmed(Slot::A));

    CHECK_FALSE(rig.session.Active());
    CHECK(rig.session.RebootPending());
    CHECK(rig.session.LastOutcome() == UpdateOutcome::Switched);
    CHECK(rig.policy.Mode() == WriteMode::Normal);
    CHECK(rig.writer.discardCalls == 0);
}

TEST_CASE("commit without a boot state writes the first record") {
    Rig rig;
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.SendAll(image));
    REQUIRE(rig.session.Commit(kStart));

    const auto stored = rig.store.Load();
    REQUIRE(stored.has_value());
    CHECK(stored->state.active == Slot::A);
    CHECK(stored->state.trial);
    CHECK(stored->state.Image(Slot::A).crc32 == pedal::ComputeCrc32(image));
}

TEST_CASE("commit with a SHA-256 mismatch fails and leaves the boot state") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    UpdateRequest request = RequestFor(image);

    SUBCASE("wrong digest from the host") {
        request.sha256.at(0) ^= 1U;
    }
    SUBCASE("corrupted on the card") {
        rig.writer.corruptReadBack = true;
    }
    SUBCASE("file shorter on the card") {
        rig.writer.truncateReadBack = true;
    }

    const auto before = rig.store.sectors;
    REQUIRE(rig.session.Begin(request, kStart));
    REQUIRE(rig.SendAll(image));
    const auto failed = rig.session.Commit(kStart);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().error == UpdateError::VerifyFailed);
    CheckEndedWithoutSwitch(rig, UpdateOutcome::VerifyFailed);
    CHECK(rig.store.sectors == before);
}

TEST_CASE("commit before all bytes arrived is an error and the session continues") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    const std::span<const std::uint8_t> bytes{image};
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.session.Chunk(0, bytes.first(kChunkSize), kStart));

    const auto early = rig.session.Commit(kStart);
    REQUIRE_FALSE(early.has_value());
    CHECK(early.error().error == UpdateError::Incomplete);
    CHECK(early.error().nextOffset == kChunkSize);
    CHECK(rig.session.Active());
    CHECK(rig.store.writes == 0);

    REQUIRE(rig.session.Chunk(kChunkSize, bytes.subspan(kChunkSize), kStart));
    CHECK(rig.session.Commit(kStart).has_value());
}

TEST_CASE("commit without a session is rejected") {
    Rig rig{Confirmed(Slot::A)};
    const auto rejected = rig.session.Commit(kStart);
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().error == UpdateError::NoSession);
}

TEST_CASE("a storage failure during commit leaves the boot state") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();

    SUBCASE("close") {
        rig.writer.failClose = true;
    }
    SUBCASE("read back") {
        rig.writer.failReadBack = true;
    }
    SUBCASE("boot-state write") {
        rig.store.failWrite = true;
    }

    const auto before = rig.store.sectors;
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.SendAll(image));
    const auto failed = rig.session.Commit(kStart);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().error == UpdateError::Storage);
    CheckEndedWithoutSwitch(rig, UpdateOutcome::StorageFailed);
    CHECK(rig.store.sectors == before);
}

TEST_CASE("after a switch, a new session waits for the reboot") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.SendAll(image));
    REQUIRE(rig.session.Commit(kStart));

    const auto again = rig.session.Begin(RequestFor(image), kStart);
    REQUIRE_FALSE(again.has_value());
    CHECK(again.error().error == UpdateError::RebootPending);
    CHECK(rig.writer.openCalls == 1);
    CHECK_FALSE(rig.session.Abort().has_value());  // a switch cannot be aborted
    CHECK(rig.session.RebootPending());
}

// --- 8.4 abort and inactivity timeout ---------------------------------------

TEST_CASE("abort ends the session and leaves the boot state") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    const auto before = rig.store.sectors;
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.session.Chunk(0, std::span{image}.first(kChunkSize), kStart));

    CHECK(rig.session.Abort().has_value());
    CheckEndedWithoutSwitch(rig, UpdateOutcome::AbortedByHost);
    CHECK(rig.store.sectors == before);
    CHECK_FALSE(rig.session.Chunk(kChunkSize, std::span{image}.subspan(kChunkSize), kStart));
}

TEST_CASE("abort without a session is rejected") {
    Rig rig;
    const auto rejected = rig.session.Abort();
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().error == UpdateError::NoSession);
    CHECK(rig.writer.discardCalls == 0);
}

TEST_CASE("losing the USB link ends the session") {
    Rig rig{Confirmed(Slot::A)};
    REQUIRE(rig.session.Begin(RequestFor(MakeImage()), kStart));
    rig.session.OnLinkLost();
    CheckEndedWithoutSwitch(rig, UpdateOutcome::LinkLost);

    rig.session.OnLinkLost();  // without a session: nothing happens
    CHECK(rig.writer.discardCalls == 1);
}

TEST_CASE("a new session can start after an aborted one") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.session.Abort());
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));
    REQUIRE(rig.SendAll(image));
    CHECK(rig.session.Commit(kStart).has_value());
    CHECK(rig.writer.file == image);
}

TEST_CASE("a session idle for 30 s is aborted") {
    static_assert(pedal::kUpdateInactivityTimeout == std::chrono::seconds{kSpecTimeoutSeconds});
    Rig rig{Confirmed(Slot::A)};
    REQUIRE(rig.session.Begin(RequestFor(MakeImage()), kStart));

    CHECK_FALSE(rig.session.Poll(kStart + kTimeout - milliseconds{1}));
    CHECK(rig.session.Active());
    CHECK(rig.session.Poll(kStart + kTimeout));
    CheckEndedWithoutSwitch(rig, UpdateOutcome::TimedOut);
    CHECK_FALSE(rig.session.Poll(kStart + 2 * kTimeout));  // nothing left to time out
}

TEST_CASE("every chunk restarts the inactivity timeout") {
    Rig rig{Confirmed(Slot::A)};
    const auto image = MakeImage();
    const std::span<const std::uint8_t> bytes{image};
    REQUIRE(rig.session.Begin(RequestFor(image), kStart));

    const milliseconds chunkTime = kStart + kMidway;
    SUBCASE("accepted chunk") {
        REQUIRE(rig.session.Chunk(0, bytes.first(1), chunkTime));
    }
    SUBCASE("rejected chunk") {
        REQUIRE_FALSE(rig.session.Chunk(kChunkSize, bytes.first(1), chunkTime));
    }

    CHECK_FALSE(rig.session.Poll(kStart + kTimeout));
    CHECK(rig.session.Poll(chunkTime + kTimeout));
}

TEST_CASE("no session: poll does nothing") {
    Rig rig;
    CHECK_FALSE(rig.session.Poll(kStart + 2 * kTimeout));
    CHECK(rig.session.LastOutcome() == UpdateOutcome::None);
}
