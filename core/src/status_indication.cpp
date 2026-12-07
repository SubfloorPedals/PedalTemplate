/*
 *  status_indication.cpp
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

#include <pedal/status_indication.h>

namespace pedal {

namespace {

using std::chrono::milliseconds;

// AudioFault: on 100 ms, off 100 ms, on 100 ms, off 700 ms.
constexpr milliseconds kFaultPeriod{1000};
constexpr milliseconds kFaultFlash{100};
constexpr milliseconds kFaultSecondFlash{200};

// Update: 125 ms on, 125 ms off.
constexpr milliseconds kUpdatePeriod{250};
constexpr milliseconds kUpdateOn{125};

}  // namespace

bool StatusLedOn(StatusIndication indication, milliseconds now) noexcept {
    switch (indication) {
        case StatusIndication::Bypassed:
            return false;
        case StatusIndication::Engaged:
            return true;
        case StatusIndication::AudioFault: {
            const milliseconds phase = now % kFaultPeriod;
            return phase < kFaultFlash ||
                   (phase >= kFaultSecondFlash && phase < kFaultSecondFlash + kFaultFlash);
        }
        case StatusIndication::Update:
            return now % kUpdatePeriod < kUpdateOn;
    }
    return false;  // not reached: every indication is handled above
}

}  // namespace pedal
