/*
 *  cdc_gadget.h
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

// The pedal's USB CDC serial gadget (design D11, tasks 18.1 and 18.5).
//
// Circle's CUSBCDCGadget ignores the CDC class requests: SET_CONTROL_LINE_STATE
// (DTR) reaches CDWUSBGadget::OnClassOrVendorRequest in the status phase and
// is dropped, and GET_LINE_CODING is stalled. This subclass reports DTR, which
// the link needs to send hello when the host opens the port, and answers the
// line coding requests, which some host drivers issue on open. The line
// coding itself means nothing on USB; it is stored and echoed.
//
// A bus reset (host reboot, re-plug) ends with OnNegotiatedSpeed, which drops
// DTR, so the next open is a rising edge again.
//
// OnClassOrVendorRequest and OnNegotiatedSpeed run in the USB interrupt on
// core 0; the main loop reads DTR through atomics.

#pragma once

#include <circle/usb/gadget/usbcdcgadget.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

// USB IDs (task 18.1): the pid.codes test VID/PID for development. A pedal
// that ships needs its own PID (https://pid.codes).
inline constexpr std::uint16_t kUsbVendorId = 0x1209;
inline constexpr std::uint16_t kUsbProductId = 0x0001;

class CPedalCdcGadget final : public CUSBCDCGadget {
public:
    // product: the USB product string (the effect's name), copied and cut
    // to kMaxProductLength characters.
    CPedalCdcGadget(CInterruptSystem* pInterrupt, std::string_view product);

    // Rising DTR edges since the start: the host opened the port.
    [[nodiscard]] std::uint32_t PortOpenings() const noexcept {
        return m_Openings.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool PortOpen() const noexcept { return m_Dtr.load(std::memory_order_acquire); }

protected:
    const void* GetDescriptor(u16 wValue, u16 wIndex, size_t* pLength) override;
    int OnClassOrVendorRequest(const TSetupData* pSetupData, u8* pData) override;
    void OnNegotiatedSpeed(TDeviceSpeed Speed) override;

private:
    static constexpr std::size_t kLineCodingSize =
        7;  // dwDTERate, bCharFormat, bParityType, bDataBits
    // Circle's string descriptor buffer holds 80 bytes: 2 + 2 per character.
    static constexpr std::size_t kMaxProductLength = 32;

    std::array<char, kMaxProductLength + 1> m_Product{};  // NUL-terminated
    std::array<std::uint8_t, kLineCodingSize> m_LineCoding{};
    std::atomic<bool> m_Dtr{false};
    std::atomic<std::uint32_t> m_Openings{0};
};
