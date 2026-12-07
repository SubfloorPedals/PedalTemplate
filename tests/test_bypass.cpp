/*
 *  test_bypass.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-07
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

// Included first to check that the headers are self-contained.
#include <pedal/bypass.h>
#include <pedal/footswitch.h>
#include <pedal/output_ramp.h>
#include <pedal/status_indication.h>

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

using pedal::BypassController;
using pedal::BypassEvent;
using pedal::BypassPhase;
using pedal::BypassPowerOn;
using pedal::BypassSettings;
using std::chrono::milliseconds;

namespace {

constexpr milliseconds kTick{1};  // the main loop runs about every millisecond
constexpr milliseconds kStart{1'000};
constexpr milliseconds kLong{200};

// D12 and the true-bypass spec, in numbers.
constexpr milliseconds kSpecSettle{9};   // operate time 4 ms + 5 ms
constexpr milliseconds kSpecRamp{5};     // fade
constexpr milliseconds kSpecLatency{4};  // (2 queued + 1) blocks of 64 frames at 48 kHz
constexpr std::size_t kSpecRampFrames = 240;

enum class Action : std::uint8_t { RelayOn, RelayOff, Unmute, Mute, RampUp, RampDown };

struct Call {
    Action action = Action::RelayOff;
    milliseconds at{0};
};

class FakeOutputs final : public pedal::IBypassOutputs {
public:
    void SetRelayEnergized(bool energized) noexcept override {
        Record(energized ? Action::RelayOn : Action::RelayOff);
        relay = energized;
    }
    bool SetCodecMuted(bool muted) noexcept override {
        Record(muted ? Action::Mute : Action::Unmute);
        if (failMute) {
            return false;
        }
        codecMuted = muted;
        return true;
    }
    void SetOutputRamp(bool up) noexcept override {
        Record(up ? Action::RampUp : Action::RampDown);
        rampUp = up;
    }

    [[nodiscard]] std::optional<milliseconds> When(Action action) const {
        for (const Call& call : calls) {
            if (call.action == action) {
                return call.at;
            }
        }
        return std::nullopt;
    }

    milliseconds now{0};
    bool relay = false;
    bool codecMuted = true;
    bool rampUp = false;
    bool failMute = false;
    std::vector<Call> calls;

private:
    void Record(Action action) { calls.push_back({.action = action, .at = now}); }
};

struct Bench {
    BypassController controller;
    FakeOutputs outputs;
    milliseconds now = kStart;
    std::vector<std::pair<BypassEvent, milliseconds>> events;

    // Polls every kTick for `duration`.
    void Run(milliseconds duration) {
        const milliseconds end = now + duration;
        for (; now < end; now += kTick) {
            outputs.now = now;
            const BypassEvent event = controller.Poll(now, outputs);
            if (event != BypassEvent::None) {
                events.emplace_back(event, now);
            }
        }
    }

    // Engaged and settled, with the record cleared.
    void Engage() {
        controller.SetAudioPath(true);
        controller.Request(true);
        Run(kLong);
        REQUIRE(controller.Phase() == BypassPhase::Engaged);
        outputs.calls.clear();
        events.clear();
    }
};

}  // namespace

TEST_CASE("bypass constants follow the design") {
    CHECK(pedal::kRelayOperateTime + pedal::kRelaySettleMargin == kSpecSettle);
    CHECK(pedal::kOutputRampTime == kSpecRamp);
    CHECK(pedal::kOutputLatency == kSpecLatency);
    CHECK(pedal::kOutputRampFrames == kSpecRampFrames);
}

TEST_CASE("power-on bypass modes") {
    for (const bool saved : {false, true}) {
        CHECK(pedal::PowerOnEngaged({.powerOn = BypassPowerOn::Last, .engaged = saved}) == saved);
        CHECK_FALSE(pedal::PowerOnEngaged({.powerOn = BypassPowerOn::Bypassed, .engaged = saved}));
        CHECK(pedal::PowerOnEngaged({.powerOn = BypassPowerOn::Engaged, .engaged = saved}));
    }
    CHECK(BypassSettings{}.powerOn == BypassPowerOn::Last);  // the spec's default
    CHECK(pedal::SavesBypassToggles({.powerOn = BypassPowerOn::Last, .engaged = false}));
    CHECK_FALSE(pedal::SavesBypassToggles({.powerOn = BypassPowerOn::Bypassed, .engaged = false}));
    CHECK_FALSE(pedal::SavesBypassToggles({.powerOn = BypassPowerOn::Engaged, .engaged = true}));
}

TEST_CASE("engage: relay, settle, unmute, fade in") {
    Bench bench;
    bench.controller.SetAudioPath(true);
    bench.controller.Request(true);
    bench.Run(kLong);

    const FakeOutputs& out = bench.outputs;
    REQUIRE(out.When(Action::RelayOn));
    REQUIRE(out.When(Action::Unmute));
    REQUIRE(out.When(Action::RampUp));
    CHECK(*out.When(Action::RelayOn) == kStart);
    // The codec stays muted until the contacts settled.
    CHECK(*out.When(Action::Unmute) == kStart + kSpecSettle);
    CHECK(*out.When(Action::RampUp) == kStart + kSpecSettle);
    CHECK_FALSE(out.When(Action::RelayOff));
    REQUIRE(bench.events.size() == 1);
    CHECK(bench.events.front().first == BypassEvent::Engaged);
    CHECK(bench.events.front().second == kStart + kSpecSettle + kSpecRamp);
    CHECK(bench.controller.Phase() == BypassPhase::Engaged);
    CHECK(out.relay);
    CHECK_FALSE(out.codecMuted);
}

TEST_CASE("bypass: fade out, then mute and relay off") {
    Bench bench;
    bench.Engage();
    const milliseconds pressed = bench.now;
    REQUIRE(bench.controller.Toggle());
    bench.Run(kLong);

    const FakeOutputs& out = bench.outputs;
    REQUIRE(out.calls.size() == 3);
    CHECK(out.calls.at(0).action == Action::RampDown);
    CHECK(out.calls.at(0).at == pressed);
    // The fade and the queued blocks are out before the codec mutes.
    CHECK(out.calls.at(1).action == Action::Mute);
    CHECK(out.calls.at(1).at == pressed + kSpecRamp + kSpecLatency);
    CHECK(out.calls.at(2).action == Action::RelayOff);
    CHECK(out.calls.at(2).at == pressed + kSpecRamp + kSpecLatency);
    REQUIRE(bench.events.size() == 1);
    CHECK(bench.events.front().first == BypassEvent::Bypassed);
    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK_FALSE(out.relay);
}

TEST_CASE("a press during the relay settle drops the relay at once") {
    Bench bench;
    bench.controller.SetAudioPath(true);
    bench.controller.Request(true);
    bench.Run(kSpecSettle / 2);
    REQUIRE(bench.controller.Phase() == BypassPhase::Settling);
    REQUIRE(bench.controller.Toggle());
    bench.Run(kTick);

    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK_FALSE(bench.outputs.relay);
    CHECK_FALSE(bench.outputs.When(Action::Unmute));  // nothing was audible
}

TEST_CASE("a press during the fade-out fades back in without touching the relay") {
    Bench bench;
    bench.Engage();
    REQUIRE(bench.controller.Toggle());
    bench.Run(kSpecRamp / 2);
    REQUIRE(bench.controller.Phase() == BypassPhase::RampingDown);
    REQUIRE(bench.controller.Toggle());
    bench.Run(kLong);

    CHECK(bench.controller.Phase() == BypassPhase::Engaged);
    CHECK_FALSE(bench.outputs.When(Action::RelayOff));
    CHECK_FALSE(bench.outputs.When(Action::Mute));
    CHECK(bench.outputs.rampUp);
}

TEST_CASE("a press during the fade-in fades out again") {
    Bench bench;
    bench.controller.SetAudioPath(true);
    bench.controller.Request(true);
    bench.Run(kSpecSettle + (kSpecRamp / 2));
    REQUIRE(bench.controller.Phase() == BypassPhase::RampingUp);
    REQUIRE(bench.controller.Toggle());
    bench.Run(kLong);

    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK_FALSE(bench.outputs.relay);
    CHECK(bench.outputs.codecMuted);
}

TEST_CASE("no audio path: the footswitch is ignored and the relay never moves") {
    Bench bench;
    CHECK(bench.controller.AudioFault());
    CHECK_FALSE(bench.controller.Toggle());
    CHECK_FALSE(bench.controller.Target());
    bench.controller.Request(true);  // power-on "engaged" while the codec failed
    bench.Run(kLong);

    CHECK(bench.outputs.calls.empty());
    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK_FALSE(bench.controller.Engaging());
}

TEST_CASE("the audio path appearing later engages the requested state") {
    Bench bench;
    bench.controller.Request(true);
    bench.Run(kLong);
    REQUIRE(bench.outputs.calls.empty());
    bench.controller.SetAudioPath(true);
    bench.Run(kLong);
    CHECK(bench.controller.Phase() == BypassPhase::Engaged);
}

TEST_CASE("an audio stall while engaged drops to bypass and keeps the target") {
    Bench bench;
    bench.Engage();
    bench.controller.SetAudioPath(false);
    bench.Run(kLong);

    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK_FALSE(bench.outputs.relay);
    CHECK(bench.controller.Target());
    CHECK(bench.controller.AudioFault());
}

TEST_CASE("an update forces bypass and restores the state afterwards") {
    Bench bench;
    bench.Engage();
    bench.controller.BeginUpdate();
    bench.Run(kLong);
    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK(bench.controller.Updating());
    CHECK_FALSE(bench.controller.Toggle());  // the press is ignored
    bench.Run(kLong);
    CHECK_FALSE(bench.outputs.relay);

    bench.controller.EndUpdate();
    bench.Run(kLong);
    CHECK(bench.controller.Phase() == BypassPhase::Engaged);
}

TEST_CASE("a failed unmute leaves the pedal in bypass and blocks engaging") {
    Bench bench;
    bench.outputs.failMute = true;
    bench.controller.SetAudioPath(true);
    bench.controller.Request(true);
    bench.Run(kLong);

    REQUIRE(bench.events.size() == 1);
    CHECK(bench.events.front().first == BypassEvent::CodecFault);
    CHECK(bench.controller.Phase() == BypassPhase::Bypassed);
    CHECK_FALSE(bench.outputs.relay);
    CHECK(bench.controller.AudioFault());
    CHECK_FALSE(bench.controller.Toggle());
}

TEST_CASE("a failed mute still drops the relay") {
    Bench bench;
    bench.Engage();
    bench.outputs.failMute = true;
    REQUIRE(bench.controller.Toggle());
    bench.Run(kLong);

    REQUIRE(bench.events.size() == 1);
    CHECK(bench.events.front().first == BypassEvent::CodecFault);
    CHECK_FALSE(bench.outputs.relay);
    CHECK(bench.controller.AudioFault());
}

TEST_CASE("audio activity follows core 1's block counter") {
    pedal::AudioActivity activity;
    std::uint64_t blocks = 0;
    CHECK_FALSE(activity.Update(blocks, kStart));  // a block must complete first
    CHECK_FALSE(activity.Update(blocks, kStart + kTick));
    ++blocks;
    CHECK(activity.Update(blocks, kStart + (2 * kTick)));
    CHECK(activity.Update(blocks, kStart + (2 * kTick) + pedal::kAudioStallTime - kTick));
    CHECK_FALSE(activity.Update(blocks, kStart + (2 * kTick) + pedal::kAudioStallTime));
    ++blocks;
    CHECK(activity.Update(blocks, kStart + kLong));
}

TEST_CASE("footswitch: one press per debounced closing") {
    pedal::Footswitch footswitch;
    footswitch.Start(false);
    milliseconds now = kStart;
    // Press with 10 ms of bounce (spec scenario), hold, release with bounce.
    constexpr std::array kBounce{true, false, true, true, false, true, false, false, true, true};
    for (const bool closed : kBounce) {
        footswitch.Sample(closed, now);
        now += kTick;
    }
    for (milliseconds held{0}; held < kLong; held += kTick, now += kTick) {
        footswitch.Sample(true, now);
    }
    CHECK(footswitch.TakePresses() == 1);  // counted on the way down
    for (const bool closed : kBounce) {
        footswitch.Sample(!closed, now);
        now += kTick;
    }
    for (milliseconds idle{0}; idle < kLong; idle += kTick, now += kTick) {
        footswitch.Sample(false, now);
    }
    CHECK(footswitch.TakePresses() == 0);  // releasing is not a press
}

TEST_CASE("footswitch held at power-on counts only after release and a new press") {
    pedal::Footswitch footswitch;
    footswitch.Start(true);
    milliseconds now = kStart;
    for (milliseconds held{0}; held < kLong; held += kTick, now += kTick) {
        footswitch.Sample(true, now);
    }
    CHECK(footswitch.TakePresses() == 0);
    for (milliseconds idle{0}; idle < kLong; idle += kTick, now += kTick) {
        footswitch.Sample(false, now);
    }
    for (milliseconds held{0}; held < kLong; held += kTick, now += kTick) {
        footswitch.Sample(true, now);
    }
    CHECK(footswitch.TakePresses() == 1);
    CHECK(footswitch.TakePresses() == 0);
}

namespace {

// Writes full scale to every output sample.
class FullScale final : public pedal::IAudioProcessor {
public:
    void ProcessAudio(pedal::AudioBlock& block) noexcept override {
        for (const std::span<float>& channel : block.out) {
            std::ranges::fill(channel.first(block.frames), 1.0F);
        }
    }
};

struct RampBench {
    FullScale effect;
    pedal::RampedOutput output{effect};
    std::array<float, pedal::kBlockFrames> in{};
    std::array<float, pedal::kBlockFrames> left{};
    std::array<float, pedal::kBlockFrames> right{};

    void Block() {
        pedal::AudioBlock block{.in = {std::span<const float>{in}, std::span<const float>{in}},
                                .out = {std::span<float>{left}, std::span<float>{right}},
                                .frames = pedal::kBlockFrames};
        output.ProcessAudio(block);
    }
};

constexpr std::size_t kRampBlocks =
    (pedal::kOutputRampFrames + pedal::kBlockFrames - 1) / pedal::kBlockFrames;

}  // namespace

TEST_CASE("the output ramp starts silent and fades linearly") {
    RampBench bench;
    bench.Block();
    CHECK(bench.left.front() == 0.0F);
    CHECK(bench.left.back() == 0.0F);
    CHECK(bench.output.Gain() == 0.0F);

    bench.output.SetUp(true);
    bench.Block();
    const float step = 1.0F / static_cast<float>(pedal::kOutputRampFrames);
    CHECK(bench.left.front() == doctest::Approx(step));
    CHECK(bench.left.at(1) == doctest::Approx(step + step));
    CHECK(bench.right.at(1) == bench.left.at(1));  // both channels alike
    for (std::size_t i = 1; i < kRampBlocks; ++i) {
        bench.Block();
    }
    CHECK(bench.output.Gain() == 1.0F);
    bench.Block();
    CHECK(bench.left.front() == 1.0F);  // unity: the effect's output as it is
    CHECK(bench.right.back() == 1.0F);

    bench.output.SetUp(false);
    bench.Block();
    CHECK(bench.left.front() == doctest::Approx(1.0F - step));
    CHECK(bench.left.back() < bench.left.front());
    for (std::size_t i = 1; i < kRampBlocks; ++i) {
        bench.Block();
    }
    CHECK(bench.output.Gain() == 0.0F);
    bench.Block();
    CHECK(bench.left.front() == 0.0F);
    CHECK(bench.right.back() == 0.0F);
}

TEST_CASE("the output ramp reverses from where it is") {
    RampBench bench;
    bench.output.SetUp(true);
    bench.Block();
    const float reached = bench.output.Gain();
    bench.output.SetUp(false);
    bench.Block();
    CHECK(bench.output.Gain() < reached);
    CHECK(bench.left.front() == doctest::Approx(reached - (1.0F / pedal::kOutputRampFrames)));
}

TEST_CASE("status LED patterns") {
    using pedal::SelectIndication;
    using pedal::StatusIndication;
    using pedal::StatusLedOn;

    CHECK(SelectIndication(true, true, true) == StatusIndication::Update);
    CHECK(SelectIndication(false, true, true) == StatusIndication::AudioFault);
    CHECK(SelectIndication(false, false, true) == StatusIndication::Engaged);
    CHECK(SelectIndication(false, false, false) == StatusIndication::Bypassed);

    constexpr milliseconds kSecond{1'000};
    int faultOn = 0;
    int updateOn = 0;
    int updateEdges = 0;
    bool previous = false;
    for (milliseconds t = kSecond; t < 2 * kSecond; t += kTick) {
        CHECK(StatusLedOn(StatusIndication::Engaged, t));
        CHECK_FALSE(StatusLedOn(StatusIndication::Bypassed, t));
        faultOn += StatusLedOn(StatusIndication::AudioFault, t) ? 1 : 0;
        const bool update = StatusLedOn(StatusIndication::Update, t);
        updateOn += update ? 1 : 0;
        updateEdges += update && !previous ? 1 : 0;
        previous = update;
    }
    constexpr int kFaultOnMs = 200;   // two 100 ms flashes per second
    constexpr int kUpdateOnMs = 500;  // half the time
    constexpr int kUpdateHz = 4;
    CHECK(faultOn == kFaultOnMs);
    CHECK(updateOn == kUpdateOnMs);
    CHECK(updateEdges == kUpdateHz);
    // The fault pattern flashes twice: on, off, on, then a long pause.
    constexpr milliseconds kFirstFlash{50};
    constexpr milliseconds kGap{150};
    constexpr milliseconds kSecondFlash{250};
    constexpr milliseconds kPause{600};
    CHECK(StatusLedOn(StatusIndication::AudioFault, kSecond + kFirstFlash));
    CHECK_FALSE(StatusLedOn(StatusIndication::AudioFault, kSecond + kGap));
    CHECK(StatusLedOn(StatusIndication::AudioFault, kSecond + kSecondFlash));
    CHECK_FALSE(StatusLedOn(StatusIndication::AudioFault, kSecond + kPause));
}
