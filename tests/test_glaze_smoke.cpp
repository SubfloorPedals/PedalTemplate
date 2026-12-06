/*
 *  test_glaze_smoke.cpp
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

// Pins down the Glaze behavior the settings code relies on (design D8, D10),
// so a Glaze update that changes it fails here first.

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include <pedal/crc32.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>

// Reflected by Glaze, which needs types with linkage: not in the anonymous namespace.
namespace glaze_smoke {

constexpr int kDefaultLevel = 7;

struct Reflected {
    int level = kDefaultLevel;
    std::string name = "default";
    bool enabled = true;
};

struct Envelope {
    std::uint32_t format = 0;
    glz::raw_json payload;
};

}  // namespace glaze_smoke

using glaze_smoke::Envelope;
using glaze_smoke::Reflected;

namespace {

constexpr glz::opts kTolerant{.error_on_unknown_keys = false};

constexpr int kStoredLevel = 3;

}  // namespace

TEST_CASE("Glaze reflects an aggregate without metadata") {
    std::string json;
    REQUIRE_FALSE(glz::write_json(Reflected{}, json));
    CHECK(json == R"({"level":7,"name":"default","enabled":true})");
}

TEST_CASE("Glaze rejects unknown keys by default but not with error_on_unknown_keys = false") {
    constexpr std::string_view kJson = R"({"level":3,"future":[1,{"x":null}],"name":"a"})";
    Reflected strict{};
    CHECK(glz::read_json(strict, kJson));
    Reflected tolerant{};
    REQUIRE_FALSE(glz::read<kTolerant>(tolerant, kJson));
    CHECK(tolerant.level == kStoredLevel);
    CHECK(tolerant.name == "a");
}

TEST_CASE("Glaze keeps defaults for missing keys") {
    Reflected value{};
    REQUIRE_FALSE(glz::read<kTolerant>(value, std::string_view{R"({"level":3})"}));
    CHECK(value.level == kStoredLevel);
    CHECK(value.name == "default");
    CHECK(value.enabled);
}

TEST_CASE("Glaze raw_json captures the payload text byte for byte") {
    // Odd spacing and key order on purpose: the CRC covers this exact text.
    constexpr std::string_view kPayload = R"({ "b" : [1, 2],"a":{"x":1.50}  })";
    const std::string document =
        std::string{R"({"format":1,"payload":)"} + std::string{kPayload} + "}";
    Envelope envelope{};
    REQUIRE_FALSE(glz::read<kTolerant>(envelope, document));
    CHECK(envelope.payload.str == kPayload);
    CHECK(pedal::ComputeCrc32(envelope.payload.str) == pedal::ComputeCrc32(kPayload));
}

TEST_CASE("Glaze writes raw_json back unchanged") {
    constexpr std::string_view kPayload = R"({ "b" : [1, 2] })";
    std::string json;
    REQUIRE_FALSE(glz::write_json(Envelope{.format = 1, .payload = std::string{kPayload}}, json));
    CHECK(json == std::string{R"({"format":1,"payload":)"} + std::string{kPayload} + "}");
}
