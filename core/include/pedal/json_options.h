/*
 *  json_options.h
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

// Glaze options shared by the settings sources and the effect settings codec
// (settings_codec.h).

#pragma once

#include <glaze/core/opts.hpp>

namespace pedal {

// Tolerant parsing (settings-storage spec): unknown keys are ignored, missing
// keys keep their defaults (Glaze's default). The input is a string_view that
// need not be followed by a terminator, so Glaze must check the end itself.
inline constexpr glz::opts kTolerantRead{.null_terminated = false, .error_on_unknown_keys = false};

// Writing text the pedal did not compose (log bytes, over the USB link):
// control characters without a short escape become \u00XX instead of raw
// bytes, which no JSON reader accepts.
struct EscapingWriteOptions : glz::opts {
    bool escape_control_characters = true;
};
inline constexpr EscapingWriteOptions kEscapingWrite{};

}  // namespace pedal
