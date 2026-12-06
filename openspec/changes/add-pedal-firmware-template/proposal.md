## Why

Every guitar effect pedal built on a Raspberry Pi Zero 2 WH and a Raspberry Pi Codec Zero needs the same foundation: safe boot, power-loss-proof updates, persistent settings, USB configuration and true bypass. A reusable Circle-based template lets an effect author write only the audio processing, the settings struct and the control declarations.

## What Changes

- Fixed four-partition SD card layout (Boot, Slot A, Slot B 64 MiB each; Settings 256 MiB) with strict write-access rules.
- Small Circle-built bootloader (`kernel8.img`) that reads a redundant, checksummed boot-state record from a raw sector on partition 1, verifies `app.bin` in the selected slot and chainloads it, with fallback to the other slot. It touches no GPIO and reports over UART.
- Framework that initializes the Pi, the Codec Zero (DA7212) and the I/O, loads settings from partition 4 and hands them to the effect, all before effect code runs in the processing loop.
- Effect API: audio callback, a registered settings struct serialized to JSON with Glaze, and a compile-time hardware declaration (pins, switches, encoders, potentiometers via MCP3008). Default effect: passthrough.
- Power-loss-safe JSON settings, named per-song presets and logs on partition 4.
- USB link (CDC serial gadget) to a companion app for settings, presets and firmware updates. On connect the pedal sends a 64-bit device ID (32-bit vendor, 32-bit device type) so the app knows which pedal it talks to.
- A/B update: write the inactive slot, verify, then switch the boot state; the new slot runs on trial until it confirms a healthy boot.
- Relay-based true bypass toggled by a momentary footswitch; an unpowered relay means bypass.
- Optional display abstraction.

## Capabilities

### New Capabilities
- `sd-card-layout`: partitions, their contents and write-access rules.
- `ab-boot`: bootloader, boot-state record and redundancy, slot selection, image verification, chainloading, fallback.
- `firmware-update`: transfer, inactive-slot write, read-back verification, boot-state switch, trial and confirmation.
- `framework-startup`: initialization order, settings handoff, ownership of the audio loop.
- `effect-api`: effect interface, settings type registration, compile-time hardware declaration, controls, passthrough default.
- `settings-storage`: JSON settings, presets and logs on partition 4, safe writes, defaults.
- `usb-config-link`: USB gadget transport, framing, settings and preset commands.
- `true-bypass`: relay control, footswitch handling, fail-safe bypass, click suppression.
- `display-support`: optional display service and drawing interface for effects.

### Modified Capabilities
None (no existing specs).

## Non-goals

- The companion desktop app; only the pedal side of the protocol.
- Effect algorithms beyond passthrough.
- Signed or encrypted firmware images (integrity only, no authenticity).
- MIDI, Wi-Fi, Bluetooth, networked updates.
- A specific display model or UI.
- Selecting presets on the pedal itself (app only).
- PCB and enclosure design.

## Impact

- New code: bootloader, framework, default effect, host tests, build and image tooling.
- Dependencies: Circle (AArch64), circle-stdlib (standard library for Glaze), Glaze (C++23, GCC 13+), Circle's FatFs addon and USB gadget drivers.
- Hardware: Pi Zero 2 WH, Codec Zero behind an external input buffer, DPDT signal relay with transistor driver, momentary footswitch, optional encoders, MCP3008 potentiometers and display.
- Circle has no driver for the Codec Zero's DA7212 codec; the framework must provide one.
