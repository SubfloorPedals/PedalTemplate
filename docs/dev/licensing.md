# Licensing and USB IDs for effect authors

This page covers two things you need to settle before you give pedals or
firmware to anyone else:
- the licenses your firmware falls under;
- the USB IDs a shipped pedal must carry.

It summarizes how the pieces fit together. It is not legal advice; for a
commercial product, have the licensing checked.

## What is licensed how

```mermaid
flowchart TB
    T["Template sources<br/>(bootloader/, framework/, core/, tools/)<br/>Apache-2.0"] --> BIN
    E["Your effect<br/>(effects/&lt;name&gt;/)<br/>your choice, GPL-3.0-compatible"] --> BIN
    C["Circle, circle-stdlib<br/>GPL-3.0"] --> BIN
    G["Glaze<br/>MIT"] --> BIN
    BIN["app.bin, kernel8.img<br/>combined work: GPL-3.0"] --> IMG
    FW["Raspberry Pi firmware<br/>Broadcom binary license, DTB GPL-2.0"] --> IMG
    IMG["pedal.img (SD card)"]
```

- **Template sources** are Apache-2.0 ([LICENSE](../../LICENSE)). You may
  change them, keep your changes private, and relicense your modifications,
  as long as you keep the copyright and license notices and the
  [NOTICE](../../NOTICE) file.
- **Circle and circle-stdlib** are GPL-3.0. Every firmware binary links them:
  the bootloader `kernel8.img` and the application `app.bin`.
- **Firmware binaries** are therefore combined works under the GPL-3.0, no
  matter how the parts' own sources are licensed. Apache-2.0 and MIT code may
  be part of such a work; the result as a whole is GPL-3.0.
- **The SD card image** also carries the Raspberry Pi GPU firmware, under
  Broadcom's redistributable binary license, and the device tree blob, under
  GPL-2.0. Both come from the Raspberry Pi firmware release that
  `tools/toolchain.lock` pins.

## What this means for your effect

**While you keep the firmware to yourself**, the GPL asks nothing of you.
Building, flashing your own pedals and private changes do not count as
distribution.

**As soon as you distribute firmware**, the GPL-3.0 obligations apply. Any of
these counts:
- selling or giving away a pedal with the SD card;
- publishing `app.bin` or `pedal.img`;
- shipping an update file.

1. **Your effect's source must be available under GPL-3.0 terms.** It is part
   of the combined work. You may license the effect source itself under the
   GPL-3.0 or a compatible license (Apache-2.0, MIT, BSD), but you cannot keep
   it closed. A proprietary effect cannot ship in this firmware.
2. **Offer the complete corresponding source** with every binary you
   distribute. That means:
   - the template sources with your changes;
   - your effect;
   - the exact submodule revisions (circle-stdlib, Glaze);
   - the build scripts that produce the binary (`Makefile`,
     `tools/toolchain.lock`).

   Ship it alongside the binary, or include a written offer valid for at
   least three years.
3. **Include the license texts and notices:**
   - the GPL-3.0 text;
   - the Apache-2.0 text with [NOTICE](../../NOTICE);
   - Glaze's MIT notice;
   - the Raspberry Pi firmware license (`boot/LICENCE.broadcom` from the
     firmware release).
4. **Installation information (GPL-3.0, section 6).** A pedal is a "User
   Product", so whoever buys one must be able to install modified firmware.
   The template meets this as it is:
   - the SD card can be reflashed;
   - updates over USB need no key.

   If you add signature checking to updates or to the bootloader, you must
   also provide the keys or another way to install modified firmware.

The [NOTICE](../../NOTICE) file lists every third-party component, its license
and where it comes from. Update it when you add a library.

## USB vendor and product IDs

USB devices identify themselves with a 16-bit vendor ID (VID) and a 16-bit
product ID (PID). During development, the template uses the
[pid.codes](https://pid.codes) test IDs:

| | Value | Where |
|---|---|---|
| VID | `0x1209` | `kUsbVendorId` in `framework/usb/cdc_gadget.h` |
| PID | `0x0001` | `kUsbProductId` in `framework/usb/cdc_gadget.h` |

The test PID is meant for development and private use only. **A pedal you ship
needs a VID/PID pair of its own.** Your options:
- **pid.codes.** It assigns free PIDs under VID `0x1209` to open-source
  hardware and software projects. A GPL-3.0 firmware with published source
  usually qualifies; check their current rules and request a PID through their
  repository.
- **USB-IF.** Buy a vendor ID of your own. It comes with a membership or
  license fee, and you then assign the PIDs yourself.
- **Don't take a PID from someone else's VID** (for example the Raspberry Pi
  VID) without that vendor's permission.

Change `kUsbVendorId` and `kUsbProductId` in `framework/usb/cdc_gadget.h`;
nothing else depends on the values. The USB strings are set at runtime:
- manufacturer: `PedalTemplate`;
- product: the effect's `kName`.

The manufacturer string is `kManufacturer` in `framework/usb/cdc_gadget.cpp`.

**USB IDs and the device ID.** They are separate:
- The **USB IDs** identify the USB function to the operating system.
- The **device ID** (`kDeviceId` in your effect, 64-bit) identifies the pedal
  type to the companion app ([USB protocol](usb-protocol.md#device-identity)).

Pick a device ID vendor value for your pedals (vendor 0 marks development
builds), and a distinct device type for each model. The device ID needs no
registration, but choose a vendor value that others are unlikely to use, for
example derived from your own USB VID or PID.
