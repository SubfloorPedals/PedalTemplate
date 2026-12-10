/*
 *  usb_link.h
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

// USB link on core 0 (design D11, tasks 18.2 and 18.6): moves bytes between
// the CDC gadget's serial device and the core's frame decoder, dispatcher and
// transmit queue. Everything runs in the main loop; the gadget's interrupt
// handler only fills Circle's queues and records DTR.
//
// Plug and play: Circle creates the serial device ("utty<n>") when the host
// configures the gadget. This Circle version never reports a suspend through
// UpdatePlugAndPlay (a bus reset re-arms the endpoints at interrupt level and
// keeps the device), and a second configuration would make CUSBCDCGadget
// create a second device on top of the first (an assertion). So the link
// polls UpdatePlugAndPlay only until the device exists and keeps it from then
// on; a re-enumeration by the host (re-plug, host reboot) reuses it.
//
// Port open: each rising DTR edge resets the decoder, drops queued frames and
// sends hello. Bytes Circle had already queued before (a stale response, an
// earlier hello) still reach the host first; the host discards frames until
// it sees hello.
//
// Back pressure: a frame is dispatched only while the transmit queue has room
// for a frame of the largest size; until then the received bytes wait.
//
// The decoder and transmit queue (about 33 KiB) live in static storage, so
// only one instance may exist.

#pragma once

#include <circle/interrupt.h>
#include <circle/usb/usbserial.h>
#include <pedal/device_id.h>
#include <pedal/link.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "usb/cdc_gadget.h"

class CUsbLink final {
public:
    // product: the USB product string (the effect's name, a string literal).
    CUsbLink(CInterruptSystem* pInterrupt, std::string_view product);
    ~CUsbLink() = default;
    CUsbLink(const CUsbLink&) = delete;
    CUsbLink& operator=(const CUsbLink&) = delete;
    CUsbLink(CUsbLink&&) = delete;
    CUsbLink& operator=(CUsbLink&&) = delete;

    // Starts the gadget; does not wait for a host. False on a Pi without the
    // USB device controller in gadget mode.
    bool Initialize();

    // Main loop: device creation, port open, receive and dispatch, transmit.
    void Poll(pedal::ILinkHost& host, pedal::DeviceId deviceId);

    // Every queued frame has been handed to Circle's transmit queue (the
    // reply to a reboot request, before the reboot).
    [[nodiscard]] bool TxDrained() const noexcept;

    [[nodiscard]] bool Connected() const noexcept { return m_pSerial != nullptr; }

    // The host's current connection: the number of the port opening the link
    // has handled, while DTR is set; nothing while the port is closed. A
    // firmware update ends when this changes (task 20.6). An unplugged cable
    // shows only at the next bus reset (Circle reports no suspend); until
    // then the 30 s inactivity timeout ends the session.
    [[nodiscard]] std::optional<std::uint32_t> Connection() const noexcept {
        if (m_pSerial == nullptr || !m_Gadget.PortOpen()) {
            return std::nullopt;
        }
        return m_HandledOpenings;
    }

private:
    static constexpr std::size_t kReadChunk = 512;  // one bulk transfer
    static constexpr unsigned kMaxReadsPerPoll = 8;

    void AttachDevice();
    void Receive(pedal::ILinkHost& host);
    void Transmit();

    CPedalCdcGadget m_Gadget;
    CUSBSerialDevice* m_pSerial = nullptr;
    std::uint32_t m_HandledOpenings = 0;
    std::array<std::uint8_t, kReadChunk> m_Rx{};
    std::size_t m_RxStart = 0;  // next byte for the decoder
    std::size_t m_RxEnd = 0;
    bool m_ReportedOverrun = false;
};
