/*
 *  json_error.cpp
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

#include <pedal/json_error.h>

#include <glaze/core/reflect.hpp>

#include <algorithm>
#include <cstdint>

namespace pedal {

JsonError MakeJsonError(const glz::error_ctx& error, std::string_view text,
                        std::string_view section) {
    JsonError result;
    result.section = std::string{section};
    result.offset = std::min(error.count, text.size());
    result.reason =
        std::string{glz::meta<glz::error_code>::keys.at(static_cast<std::uint32_t>(error.ec))};
    for (const char c : text.substr(0, result.offset)) {
        if (c == '\n') {
            ++result.line;
            result.column = 1;
        } else {
            ++result.column;
        }
    }
    return result;
}

}  // namespace pedal
