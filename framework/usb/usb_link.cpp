/*
 *  usb_link.cpp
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

#include "usb/usb_link.h"

#include <circle/devicenameservice.h>
#include <circle/logger.h>
#include <pedal/frame.h>

#include <optional>

namespace {

constexpr const char* kFrom = "usb";
constexpr const char* kSerialPrefix = "utty";
// Circle numbers serial devices from 1; the gadget's is normally utty1.
constexpr unsigned kMaxSerialNumber = 8;

// One instance only (see usb_link.h): about 16 KiB each.
pedal::FrameDecoder s_Decoder;
pedal::LinkTxQueue s_TxQueue;

}  // namespace

CUsbLink::CUsbLink(CInterruptSystem* pInterrupt, std::string_view product)
    : m_Gadget(pInterrupt, product) {}

bool CUsbLink::Initialize() {
    if (!m_Gadget.Initialize()) {
        CLogger::Get()->Write(kFrom, LogError, "USB gadget did not start");
        return false;
    }
    CLogger::Get()->Write(kFrom, LogNotice, "CDC gadget %04x:%04x, waiting for a host",
                          static_cast<unsigned>(kUsbVendorId),
                          static_cast<unsigned>(kUsbProductId));
    return true;
}

void CUsbLink::Poll(pedal::ILinkHost& host, pedal::DeviceId deviceId) {
    if (m_pSerial == nullptr) {
        if (!m_Gadget.UpdatePlugAndPlay()) {
            return;
        }
        AttachDevice();
        if (m_pSerial == nullptr) {
            return;
        }
    }

    // The host opened the port: start from a clean state and greet it.
    if (const std::uint32_t openings = m_Gadget.PortOpenings(); openings != m_HandledOpenings) {
        m_HandledOpenings = openings;
        s_Decoder.Reset();
        s_TxQueue.Clear();
        m_RxStart = 0;
        m_RxEnd = 0;
        static_cast<void>(s_TxQueue.Push(pedal::HelloMessage(deviceId)));
        CLogger::Get()->Write(kFrom, LogNotice, "host opened the port");
    }

    Receive(host);
    Transmit();
}

bool CUsbLink::TxDrained() const noexcept {
    return s_TxQueue.Empty();
}

void CUsbLink::AttachDevice() {
    // The newest device is the one the gadget's endpoints feed.
    for (unsigned number = kMaxSerialNumber; number > 0; --number) {
        CDevice* device = CDeviceNameService::Get()->GetDevice(kSerialPrefix, number, FALSE);
        if (device != nullptr) {
            m_pSerial = static_cast<CUSBSerialDevice*>(device);
            // Raw bytes: no LF to CR LF translation.
            m_pSerial->SetOptions(0);
            CLogger::Get()->Write(kFrom, LogNotice, "host configured the gadget: %s%u",
                                  kSerialPrefix, number);
            return;
        }
    }
    CLogger::Get()->Write(kFrom, LogError, "gadget configured, but no serial device found");
}

void CUsbLink::Receive(pedal::ILinkHost& host) {
    for (unsigned reads = 0; reads < kMaxReadsPerPoll; ++reads) {
        if (m_RxStart == m_RxEnd) {
            const int count = m_pSerial->Read(m_Rx.data(), m_Rx.size());
            if (count < 0) {
                // Circle's queue overflowed and dropped bytes: the frame in
                // progress is lost (its CRC would fail anyway).
                if (!m_ReportedOverrun) {
                    CLogger::Get()->Write(kFrom, LogWarning, "receive overrun (status %d)", count);
                    m_ReportedOverrun = true;
                }
                s_Decoder.Reset();
                continue;
            }
            if (count == 0) {
                return;
            }
            m_RxStart = 0;
            m_RxEnd = static_cast<std::size_t>(count);
        }
        while (m_RxStart < m_RxEnd) {
            // Back pressure: the reply must fit before the frame is taken.
            if (!s_TxQueue.HasRoomForFrame()) {
                return;
            }
            const std::optional<pedal::FrameResult> frame = s_Decoder.Push(m_Rx[m_RxStart]);
            ++m_RxStart;
            if (frame.has_value()) {
                const pedal::LinkReply reply = pedal::DispatchFrame(*frame, host);
                if (!s_TxQueue.Push(reply)) {
                    CLogger::Get()->Write(kFrom, LogError, "reply to request %u dropped",
                                          static_cast<unsigned>(reply.header.requestId));
                }
            }
        }
    }
}

void CUsbLink::Transmit() {
    while (!s_TxQueue.Empty()) {
        const std::span<const std::uint8_t> pending = s_TxQueue.Pending();
        const int written = m_pSerial->Write(pending.data(), pending.size());
        if (written <= 0) {
            // Queue full (no host reading) or a transfer error: try again later.
            return;
        }
        s_TxQueue.Consume(static_cast<std::size_t>(written));
    }
}
