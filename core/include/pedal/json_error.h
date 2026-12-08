/*
 *  json_error.h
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

// Where a JSON text failed to parse (usb-config-link spec, "Invalid settings
// write": the error points to the failing location). Offsets count bytes from
// the start of the text that was parsed; line and column start at 1.
//
// Core 0: allocates.

#pragma once

#include <glaze/core/context.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace pedal {

struct JsonError {
    std::string section;  // which part of a request: "framework", "effect", ... or empty
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;
    std::string reason;  // Glaze's error name, e.g. "expected_quote"
};

// From a failed Glaze read of `text`.
[[nodiscard]] JsonError MakeJsonError(const glz::error_ctx& error, std::string_view text,
                                      std::string_view section = {});

}  // namespace pedal
