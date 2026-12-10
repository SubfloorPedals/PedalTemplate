# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project status

Template project for guitar effect pedal firmware. Being built from the OpenSpec change `add-pedal-firmware-template`: the build skeleton, toolchain provisioning, host test setup, the `core/` library, the bootloader, the SD image tooling, the framework's startup skeleton, its storage (settings load and coalesced save, log file on partition 4, boot-state store), its audio side (DA7212 controller, I2S stream, core 1 audio loop), the effect API with the passthrough effect, the controls (switches, encoders, MCP3008 potentiometers) true bypass (footswitch, click-free relay sequence, power-on modes, status LED) and the USB link (CDC gadget with DTR, hello, info, settings get/put, control description, log download, reboot; bench tool `tools/pedal_link.py`) presets (`core/include/pedal/presets.h`: list, get, save, select with pickup, delete over the link) and the firmware update (`update.*` over the link into the inactive slot via `framework/storage/slot_writer.h`, read-back verification, boot-state switch, reboot; trial confirmation after 10 s of healthy audio, `core/include/pedal/trial_monitor.h`; `update` command in `tools/pedal_link.py`) and the optional display (canvas `core/include/pedal/canvas.h`, status screens, SSD1306 on I2C rendered on core 2 under the I2C bus lock shared with the DA7212; linked only when the effect declares `kHardware.display`) exist. The DA7212 sequence is **provisional** (datasheet-derived, from the spike) until the change `hardware-tests` verifies it; the USB link, presets, the firmware update and the display are host-tested only. Flash `build/pedal.img` to the card as a whole (dd or Raspberry Pi Imager).

Authoritative inputs:
- [docs/dev/requirements.md](docs/dev/requirements.md): firmware requirements (source of truth for design decisions).
- [docs/dev/knowledge_collection.md](docs/dev/knowledge_collection.md): reference links (Circle, Glaze, Codec Zero docs).

User and author documentation (keep in step with the code):
- [README.md](README.md): hardware list, wiring, build, flash, update.
- [docs/dev/effect-authoring.md](docs/dev/effect-authoring.md): writing an effect (settings, `kHardware` and its checks, controls, display, presets).
- [docs/dev/usb-protocol.md](docs/dev/usb-protocol.md): USB link framing, message types and payloads, device ID, error codes. Update it with every change to `core/include/pedal/link.h`.
- [docs/dev/licensing.md](docs/dev/licensing.md): Apache-2.0 sources vs. GPL-3.0 firmware binaries, USB VID/PID for shipped pedals.

## Build and test

Common commands:

```sh
make lint test                          # before every commit: format, clang-tidy, host tests
make coverage                           # host tests, fails below 80 % line coverage of core/
make app EFFECT=passthrough             # build/app/passthrough/app.bin
make image EFFECT=passthrough           # build/pedal.img (bootloader + app in both slots)
sudo dd if=build/pedal.img of=/dev/rdiskN bs=4m              # flash (macOS; check N with diskutil list)
tools/pedal_link.py <port> info                              # talk to the pedal over USB
tools/pedal_link.py <port> update build/app/passthrough/app.bin 1.0.1   # firmware update
tools/pedal_link.py --self-test                              # bench tool framing check, offline
```

Details:

- `make test`: host unit tests (CMake + doctest, sources in `tests/`, code under test in `core/`). Build tree `build/host`.
- `make coverage`: host tests with line coverage of `core/`, fails below 80 % (`tools/coverage-check.sh`, gcov or `llvm-cov gcov`).
- `make toolchain`: runs `tools/setup-toolchain.sh`, which installs the pinned Arm GNU GCC 15.2.Rel1 (aarch64-none-elf) and Raspberry Pi firmware from `tools/toolchain.lock` into `$PEDAL_TOOLCHAIN` (default `toolchain/`, git-ignored), SHA-256 verified; no-op when up to date. Every target needing the cross compiler depends on it. Never use a compiler from `PATH`.
- `make circle-stdlib`: configures (`-r 3`, AArch64, `--kernel-max-size` from `core/include/pedal/limits.h`, `-o ARM_ALLOW_MULTI_CORE`) and builds `external/circle-stdlib` in-tree; changed configure arguments trigger a `mrproper` first. On macOS it needs `brew install bash gnu-getopt`.
- `make app EFFECT=<name>` (default `passthrough`): builds `build/app/<effect>/app.bin` from `framework/` (Circle side: `kernel.cpp` startup and main loop, `cores.cpp` multi-core split, `watchdog_service.cpp`, `io/relay.cpp`, `io/controls.cpp` (1 kHz `CUserTimer` sampling of switch, encoder and footswitch contacts, potentiometers at 200 Hz in the main loop), `io/mcp3008.cpp`, `io/status_led.cpp`, `io/i2c_bus.cpp` (`CI2CBus`: I2C1 plus the bus lock shared by the DA7212 on core 0 and an I2C display on core 2; fast mode with an I2C display); bypass sequencing in `core/include/pedal/bypass.h` (relay, codec mute and the 5 ms digital fade `output_ramp.h` on core 1), `storage/`: RAM log, `CSdCard` gate, settings store and writer (saves held during a trial under a newer schema), log writer, boot-state store, slot writer for updates; `audio/`: `CDA7212SoundController`, `CPedalSoundDevice` (I2S without controller probe), `CAudioEngine` on core 1; `usb/`: `CPedalCdcGadget` (DTR, line coding, USB IDs as constants), `CUsbLink` (byte pump into `core/include/pedal/link.h`'s dispatcher; the kernel implements `pedal::ILinkHost`)), all of `core/src/` and `effects/<name>/`, out of tree via `framework/Makefile` (source file names must be unique across those directories). `display/display_service.cpp` and Circle's `addon/display/ssd1306display.cpp` go into `libpedaldisplay.a`, which every build compiles but which is linked only when the effect's registration refers to `pedal::CreateDisplayService`, that is, when it declares a display (`DisplayDriverAvailable` in `hardware.h`: SSD1306 on I2C, 128x64 or 128x32). The app compiles its own FatFs from Circle's sources with `framework/storage/fatfs/ffconf.h` (copied into `build/app/<effect>/fatfs/`) and links neither Circle's `libfatfs.a` nor circle-stdlib's file glue (`framework/syscalls.cpp`); every sector write goes through `CSdCard` (layout check, then `WritePolicy`). Fails when `app.bin` or its memory image up to `_end` exceeds `KERNEL_MAX_SIZE`. The effect registers itself once with `PEDAL_REGISTER_EFFECT(Type)` (`core/include/pedal/effect_registration.h`), which checks `kHardware` (`hardware_check.h`) and `kDeviceId` at compile time; effect API in `core/include/pedal/effect.h`. The framework Makefile has an empty rule for headers, so a moved header does not break builds through Circle's `.d` files. Startup order and failure rules: `core/include/pedal/startup.h`. Build-time audio settings (rate, block size, queue depth, codec clock mode): `core/include/pedal/audio_config.h`.
- `make spike`: builds the Codec Zero bring-up spike (`spikes/codec-zero/`, throwaway Circle app) and assembles an SD-card folder in `build/spike-codec-zero/sdcard` (`SPIKE_CLOCK`, `SPIKE_TEST`, `SPIKE_LOGDEV`). Notes and results: [docs/dev/codec-zero.md](docs/dev/codec-zero.md). The Codec Zero's codec is a **DA7212** (no chip ID register), not a DA7213.
- `make bootloader`: builds `bootloader/kernel8.img` (single-core Circle app) against its own circle-stdlib tree `build/circle-stdlib-boot` (`make circle-stdlib-boot`: a copy of the submodule, configured single-core, because `EnableChainBoot` refuses multi-core and the app is multi-core). It compiles its own read-only FatFs from Circle's sources (`bootloader/fatfs/ffconf.h`; `ff.c`, `ff.h` and `diskio.h` are copied at build time and git-ignored) and links without Circle's FatFs library or circle-stdlib's file glue (`bootloader/syscalls.cpp`).
- `make image`: builds `build/pedal.img` with `tools/mkimage/mkimage.sh` (bash 3.2 compatible) and the host tool `pedal_image` (`tools/mkimage/pedal_image.cpp`, target of the host CMake project, built into `build/tools`). Needs mtools (`brew install mtools`). Layout constants and MBR/FAT32 checks live in `core/include/pedal/sd_layout.h`; `config.txt` is `tools/mkimage/config.txt`; `APP_BIN` defaults to `build/app/$(EFFECT)/app.bin`. The build ends with `pedal_image check` plus file-list and byte-compare checks; `pedal_image check <image> [<app.bin>]` also works standalone.
- `make clean` removes `build/` (except `build/circle-stdlib-boot`) and the bootloader's build outputs; `make distclean` also resets circle-stdlib and removes the bootloader's tree.
- Submodules: `external/circle-stdlib` (v21, pins Circle Step51.1.1), `external/glaze` (v9.1.0). Host tests use doctest from `external/circle-stdlib/libs/doctest`.
- `make lint`: clang-format check plus clang-tidy (`cppcoreguidelines-*`, `modernize-*`, warnings as errors) using `build/host/compile_commands.json`; `make format` reformats. Tools come from `PATH` or Homebrew LLVM.
- `make test` builds with ASan + UBSan and also runs the negative compile tests (`tests/compile_fail/`, ctest cases that must fail to build with a given message). Run `make lint test` before committing.
- Top-level Makefile must stay compatible with GNU make 3.81 (macOS default).

## Documentation rules

- Diagrams in Markdown (docs, README, OpenSpec artifacts) are Mermaid, never ASCII art.
- Every Mermaid diagram is vertical: flowcharts use `flowchart TB` (or `TD`), never `LR`/`RL`; sequence and state diagrams keep their top-down default.

## Coding rules

Follow [docs/dev/development_guidelines.md](docs/dev/development_guidelines.md). Key points:
- Every C/C++ file (`.c`, `.cpp`, `.h`, `.hpp`) starts with the Apache-2.0 file header from the guide (filename, `PedalTemplate`, author, date, copyright). Scripts and build files use an SPDX line instead.
- Firmware code (`bootloader/`, `framework/`, `effects/`, `core/`) follows the guide's embedded exceptions: no exceptions or RTTI (errors as `std::expected`/`std::optional`/`enum class`), no heap use, locks or recursion in real-time code (core 1 audio, interrupts), freestanding and allocation-free code for the bootloader, no new macros.
- `constexpr` and strong types instead of macros and bare integers (see `core/include/pedal/limits.h`).

## Target platform

- Raspberry Pi Zero 2 WH (AArch64) + Raspberry Pi Codec Zero (audio HAT).
- Bare metal on [Circle](https://github.com/rsta2/circle) (C++), no Linux.
- Settings serialized as JSON; [Glaze](https://github.com/stephenberry/glaze) is the intended JSON library.

## Architecture (from requirements)

**Boot / A/B update.** The Pi GPU firmware only loads `kernel8.img` from the first FAT32 partition, so a small Circle-built bootloader on partition 1 chainloads `app.bin` from slot A or B based on a boot state.

| Partition | FS | Contents | Written by pedal |
|---|---|---|---|
| 1 Boot | FAT32 | `start.elf`, `fixup.dat`, `config.txt`, bootloader `kernel8.img`, boot state (raw sector) | only the boot-state switch at the end of an update |
| 2 Slot A | FAT32 | `app.bin` | only during update, when inactive |
| 3 Slot B | FAT32 | `app.bin` | only during update, when inactive |
| 4 Settings | FAT32 | settings JSON, logs | normal operation |

Invariants to preserve in any design or code:
- Normal operation writes partition 4 only. Never rewrite `config.txt` to switch slots.
- Update order: write new binary to inactive slot → verify → then switch boot state. Power loss at any step must leave a bootable slot.
- Boot state lives in a raw sector, stored redundantly with a checksum per copy (not a file on FAT32).

**Framework vs. effect split.** The framework initializes the Pi and the Codec Zero, reads settings from partition 4 and hands them to the effect early in boot, all before any effect code runs in the processing loop. An effect implementation:
- provides the audio processing (template default: passthrough);
- registers a struct type describing serialization/deserialization of its settings;
- declares its switches and rotary controls (per-song adjustments).

**USB.** Pedal connects to a computer via USB for configuration by a companion app and for firmware updates.

**True bypass.** Momentary footswitch on a GPIO → software toggles a DPDT signal relay (e.g. TQ2-5V, G6K-2F) via a transistor. Unpowered relay = input wired directly to output; energized = signal routed through the Codec Zero. So with no power the pedal is always in bypass.

**Display.** Optional per effect; keep the framework design open for one.

## Workflow: OpenSpec

Changes are planned with OpenSpec (`openspec/`, schema `spec-driven`). `openspec/specs/` is still empty; the active change is `openspec/changes/add-pedal-firmware-template/`.
- `/opsx:propose` create a change (proposal, design, specs, tasks)
- `/opsx:explore` think through ideas before or during a change
- `/opsx:apply` implement a change's tasks
- `/opsx:update` revise a change's planning artifacts
- `/opsx:sync` merge delta specs into main specs
- `/opsx:archive` archive a completed change

Project context and per-artifact rules can be added to [openspec/config.yaml](openspec/config.yaml).

## Notes

- Git repository; the template sources are licensed Apache-2.0. Circle and circle-stdlib are GPL-3.0, so distributed firmware binaries are GPL-3.0 combined works.
- The make process shall check whether a toolchain is available. If there is none, the toolchain shall be downloaded and install in the subdirectory toolchain that is not committed and pushed.
