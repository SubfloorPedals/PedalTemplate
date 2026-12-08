/*
 *  cdc_gadget.cpp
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

#include "usb/cdc_gadget.h"

#include <algorithm>
#include <span>

namespace {

// USB CDC PSTN subclass 1.2, table 13: class-specific requests.
constexpr u8 kRequestTypeClassInterfaceOut = 0x21;
constexpr u8 kRequestTypeClassInterfaceIn = 0xA1;
constexpr u8 kSetLineCoding = 0x20;
constexpr u8 kGetLineCoding = 0x21;
constexpr u8 kSetControlLineState = 0x22;
constexpr u16 kControlLineDtr = 0x0001;

// String descriptor indices of Circle's device descriptor.
constexpr u8 kManufacturerString = 1;
constexpr u8 kProductString = 2;
constexpr unsigned kDescriptorTypeShift = 8;
constexpr u16 kDescriptorIndexMask = 0xFF;

constexpr const char* kManufacturer = "PedalTemplate";

// 115200 baud, 1 stop bit, no parity, 8 data bits: what a host expects to read back.
constexpr std::array<std::uint8_t, 7> kDefaultLineCoding{0x00, 0xC2, 0x01, 0x00, 0, 0, 8};

}  // namespace

CPedalCdcGadget::CPedalCdcGadget(CInterruptSystem* pInterrupt, std::string_view product)
    : CUSBCDCGadget(pInterrupt, kUsbVendorId, kUsbProductId), m_LineCoding(kDefaultLineCoding) {
    const std::size_t length = std::min(product.size(), kMaxProductLength);
    std::ranges::copy(product.substr(0, length), m_Product.begin());
}

const void* CPedalCdcGadget::GetDescriptor(u16 wValue, u16 wIndex, size_t* pLength) {
    if ((wValue >> kDescriptorTypeShift) == DESCRIPTOR_STRING) {
        switch (wValue & kDescriptorIndexMask) {
            case kManufacturerString:
                return ToStringDescriptor(kManufacturer, pLength);
            case kProductString:
                return ToStringDescriptor(m_Product.data(), pLength);
            default:
                break;
        }
    }
    return CUSBCDCGadget::GetDescriptor(wValue, wIndex, pLength);
}

int CPedalCdcGadget::OnClassOrVendorRequest(const TSetupData* pSetupData, u8* pData) {
    const std::span<u8> data{pData, kLineCodingSize};
    if (pSetupData->bmRequestType == kRequestTypeClassInterfaceOut) {
        switch (pSetupData->bRequest) {
            case kSetControlLineState: {
                const bool dtr = (pSetupData->wValue & kControlLineDtr) != 0;
                if (dtr && !m_Dtr.load(std::memory_order_relaxed)) {
                    m_Openings.fetch_add(1, std::memory_order_release);
                }
                m_Dtr.store(dtr, std::memory_order_release);
                return 0;
            }
            case kSetLineCoding:
                // Called in the status phase: pData holds the received data.
                if (pSetupData->wLength >= kLineCodingSize) {
                    std::ranges::copy(data, m_LineCoding.begin());
                }
                return 0;
            default:
                break;
        }
    } else if (pSetupData->bmRequestType == kRequestTypeClassInterfaceIn &&
               pSetupData->bRequest == kGetLineCoding) {
        std::ranges::copy(m_LineCoding, data.begin());
        return static_cast<int>(std::min<std::size_t>(kLineCodingSize, pSetupData->wLength));
    }
    return CUSBCDCGadget::OnClassOrVendorRequest(pSetupData, pData);
}

void CPedalCdcGadget::OnNegotiatedSpeed(TDeviceSpeed Speed) {
    m_Dtr.store(false, std::memory_order_release);
    CUSBCDCGadget::OnNegotiatedSpeed(Speed);
}
