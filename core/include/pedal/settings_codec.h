/*
 *  settings_codec.h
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

// JSON codec for an effect's settings type (design D8, effect-api spec
// "Settings type registration"), built from Glaze for the type: the effect
// writes no serialization code. Field names are the member names; renames
// and enums go into a glz::meta specialization only where the defaults do
// not fit. The framework sees it type-erased, through pedal::EffectBase.
// Glaze reflects only types with linkage: declare the settings type outside
// an unnamed namespace.
//
//   struct Settings {
//       static constexpr unsigned schema = 1;  // raise it when the layout changes
//       float level = 1.0F;
//   };
//
// Core 0 only: Glaze allocates.

#pragma once

#include <pedal/json_error.h>
#include <pedal/json_options.h>
#include <pedal/settings.h>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include <concepts>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace pedal {

// A settings type: default values for every member, copyable, and a schema
// version.
template <typename T>
concept EffectSettings = std::default_initializable<T> && std::copyable<T> && requires {
    { T::schema } -> std::convertible_to<unsigned>;
};

// Section name in error locations.
inline constexpr std::string_view kEffectSection = "effect";

enum class SettingsCodecError : std::uint8_t {
    Malformed,      // not a JSON object, or a member of the wrong type
    Serialization,  // the settings could not be written
};

[[nodiscard]] const char* SettingsCodecErrorName(SettingsCodecError error) noexcept;

template <EffectSettings TSettings>
class SettingsCodec {
public:
    static constexpr unsigned kSchema = TSettings::schema;

    // Reads an effect section into settings, which start from their defaults:
    // missing keys keep the default, unknown keys (the "schema" key as well)
    // are ignored. On an error settings holds whatever was read.
    [[nodiscard]] static std::expected<void, SettingsCodecError> Read(std::string_view json,
                                                                      TSettings& settings) {
        settings = TSettings{};
        if (glz::read<kTolerantRead>(settings, json)) {
            return std::unexpected{SettingsCodecError::Malformed};
        }
        return {};
    }

    // Validates an effect section from the host and returns it as the
    // settings type writes it: missing keys with their defaults, unknown keys
    // dropped, "schema" stamped. The error names the failing location.
    [[nodiscard]] static std::expected<std::string, JsonError> Normalize(std::string_view json) {
        TSettings settings{};
        if (const glz::error_ctx error = glz::read<kTolerantRead>(settings, json)) {
            return std::unexpected{MakeJsonError(error, json, kEffectSection)};
        }
        std::expected<std::string, SettingsCodecError> written = Write(settings);
        if (!written) {
            return std::unexpected{JsonError{.section = std::string{kEffectSection},
                                             .offset = 0,
                                             .line = 1,
                                             .column = 1,
                                             .reason = "serialization"}};
        }
        return std::move(*written);
    }

    // Writes settings as an effect section, with the "schema" key.
    [[nodiscard]] static std::expected<std::string, SettingsCodecError> Write(
        const TSettings& settings) {
        std::string json;
        if (glz::write_json(settings, json)) {
            return std::unexpected{SettingsCodecError::Serialization};
        }
        std::optional<std::string> stamped = StampEffectSchema(json, kSchema);
        if (!stamped) {
            return std::unexpected{SettingsCodecError::Serialization};
        }
        return std::move(*stamped);
    }
};

}  // namespace pedal
