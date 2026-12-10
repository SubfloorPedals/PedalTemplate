## Context

The repository holds requirements only ([docs/dev/requirements.md](../../../docs/dev/requirements.md)); there is no code yet. This change defines the firmware template that every future pedal effect will start from.

Target and constraints:

- **Hardware.** Raspberry Pi Zero 2 WH (BCM2710A1, 4× Cortex-A53, 512 MB RAM) with a Raspberry Pi Codec Zero HAT (Dialog DA7212 codec on I2C address 0x1A, clocked by an onboard 11.2896 MHz MCLK, audio over I2S). There is one USB data port, a DPDT signal relay for true bypass and a momentary footswitch. Optional parts: rotary encoders, potentiometers read through an MCP3008 ADC on SPI0, and a display. An external high-impedance input buffer (op-amp or JFET, about 1 MΩ) sits in front of the Codec Zero's line-level AUX input, so the firmware assumes line level throughout. Each effect chooses its own pin assignment (D8).
- **Software.** Bare metal on Circle, AArch64 build (`RASPPI = 3`, which covers the Zero 2 W). No Linux.
- **Boot ROM limits.** The BCM2710 boot ROM and GPU firmware read only the first FAT partition of an MBR-partitioned card and load `kernel8.img` from it. That is why a chainloading bootloader is needed to get A/B slots.
- **Circle facts the design relies on** (checked against Circle sources):
  - `EnableChainBoot()` copies an image to the kernel load address and jumps to it, and asserts when built with `ARM_ALLOW_MULTI_CORE`.
  - `KERNEL_MAX_SIZE` defaults to 2 MiB in plain Circle; circle-stdlib's `configure` passes 4 MiB (`--kernel-max-size`, default 4). The template uses 4 MiB, set once as `PEDAL_KERNEL_MAX_SIZE_MB` in `core/include/pedal/limits.h` and passed to `configure` by the top-level Makefile.
  - `CBcmWatchdog` allows at most 15 s.
  - USB gadget drivers exist for serial CDC, MSD and MIDI. There is no OTG: the port works in gadget mode or host mode, not both.
  - Sound controllers exist only for PCM512x and WM8960, not for DA7212.
  - The display addon provides drivers for SSD1306/1309, ST7789, ILI9341 and HD44780.
- **Glaze** needs C++23 (GCC 13+), which Circle's recommended toolchain (Arm GNU GCC 15.2.Rel1, the version Circle Step51.1.1 and circle-stdlib v21 are tested with) meets, and a hosted standard library. Circle alone has none, so the template builds on **circle-stdlib** (Circle plus newlib plus libstdc++).

Stakeholders: effect authors, who want to touch as little framework code as possible, and players, who need a pedal that never cuts the signal and survives power loss on stage.

## Goals / Non-Goals

**Goals:**
- A bootloader and an A/B update scheme where no single power loss can brick the pedal.
- A framework that owns hardware, storage, USB, bypass and the audio loop, so that an effect is one class, one settings struct and a control list.
- Host-testable core logic covering boot state, settings envelope, framing, update state machine and input decoding, with at least 80% line coverage.
- Signal passes in bypass whenever the firmware is not actively and correctly processing audio.

**Non-Goals:**
- See the proposal's Non-goals: the companion app, real effects, signed images, wireless or MIDI, a specific display UI, and PCB design.
- Running more than one effect per firmware, or switching effects at runtime.
- Using the USB port as a host for other devices (gadget mode only).

## Decisions

### D1. Repository layout and build

```
bootloader/          Circle app → kernel8.img (single core)
framework/           Circle-dependent framework, linked into app.bin
  audio/             I2S stream, DA7212 controller, audio core loop
  io/                relay, footswitch, status LED, controls, MCP3008 driver
  storage/           FatFs volumes, write policy, settings store, presets, logger
  usb/               CDC gadget link
  update/            update session, trial confirmation
  display/           display service (compiled only if requested)
core/                Circle-free C++ (host-testable): crc32, sha256, cobs, frame codec,
                     boot-state codec + selection, settings envelope, update state machine,
                     debounce, quadrature decoder, pot filter and pickup, write-policy rules
effects/passthrough/ default effect
tests/               host unit tests (CMake + doctest), coverage via gcov/llvm-cov
tools/mkimage/       SD card image builder
tools/setup-toolchain.sh, tools/toolchain.lock   toolchain provisioning (D15)
spikes/codec-zero/   hardware bring-up spike for the codec (throwaway Circle app, `make spike`)
external/            circle-stdlib (submodule, pins Circle), glaze (submodule)
toolchain/           not in git: compiler + Raspberry Pi firmware, created by setup-toolchain.sh
```

The target build uses Circle's Makefile system, driven by a top-level Makefile: `make bootloader`, `make app EFFECT=passthrough`, `make image`. Host tests use CMake, because the `core/` code has no Circle dependency.

- *Alternative: a single CMake build for target and host.* Rejected for now. Circle and circle-stdlib are built with their own Makefiles, and wrapping them adds friction without benefit.
- `core/` parts used by the bootloader (crc32, boot-state codec) stay freestanding: fixed-width integer headers only, no allocation.

### D15. Toolchain and Raspberry Pi firmware provisioning

`tools/setup-toolchain.sh` installs everything the build needs from outside the repository into one toolchain directory. The default is `toolchain/` at the repository root (ignored by git); the `PEDAL_TOOLCHAIN` environment variable overrides it, so several checkouts can share one installation.

```
$PEDAL_TOOLCHAIN/
  gcc-aarch64/                       Arm GNU toolchain (aarch64-none-elf, GCC 15.2.Rel1)
  rpi-firmware/<tag>/                bootcode.bin, start.elf, fixup.dat, bcm2710-rpi-zero-2-w.dtb
```

- **Source and pinning.** The Raspberry Pi firmware files come straight from the `boot/` folder of the `raspberrypi/firmware` GitHub repository, at a release tag pinned in `tools/toolchain.lock`. The lock file holds the tag, the file list and a SHA-256 for each file, and the same for the compiler archive.
- **Download.** The script fetches each file on its own over HTTPS from the pinned tag. The repository is about 59 GB, so it is never cloned.
- **Verification.** The script checks every file against its SHA-256 and refuses to install on a mismatch. Running it again with an unchanged lock file does nothing.
- **Consumers.** `make image` takes the firmware only from `$PEDAL_TOOLCHAIN/rpi-firmware/<tag>/`, with the tag read from the lock file. It fails with a hint to run the setup script when files are missing or their checksums don't match. Circle's own `boot/` download is not used, so there is exactly one pinned firmware version.
- **Bumping.** Upgrading the firmware means editing the tag and checksums in the lock file, then retesting boot and audio. The first pin is the release closest to the firmware revision that the pinned Circle version tested against.
- *Alternative: use Circle's `boot/Makefile`.* That pins a commit in a submodule we don't own and puts files inside `external/`. Rejected in favor of one lock file under our control.
- *Alternative: commit the firmware binaries to the repo.* That adds Broadcom-licensed blobs to an Apache-2.0 repository and bloats history. Rejected.

### D2. Boot-state location: FAT32 reserved region of partition 1

Partition sizes are fixed at 64 / 64 / 64 / 256 MiB, for a card image of about 452 MiB. Partition 4 is never grown: 256 MiB is far more than settings, presets and rotated logs need, a small image flashes quickly, and resizing a partition from the firmware would be a risky write outside partition 4.

Partition 1 is formatted with an enlarged reserved-sector count (16384 sectors = 8 MiB). The two boot-state copies sit at partition-relative sectors 2048 (1 MiB) and 10240 (5 MiB). These sectors lie inside the partition, as required, but outside every FAT structure: the boot sector, FSInfo and their backups use sectors 0, 1, 6 and 7. FAT code never reads or writes them, and a file write can never land there.

The 4 MiB distance puts the copies in different SD allocation units. A power loss during a write to one copy then cannot corrupt the other through the card's internal flash management.

- *Alternative: the gap between the MBR and partition 1.* Simpler addressing, but it lies outside partition 1, which the requirements put the boot state in, and partitioning tools sometimes overwrite it.
- *Alternative: a file on partition 1.* Rejected by the requirements: a torn FAT write can damage the file system the GPU firmware needs.

Implemented in `tools/mkimage/` (`make image` → `build/pedal.img`, 452 MiB):
- **Layout in `core/`.** `core/include/pedal/sd_layout.h` derives the partition starts from the fixed sizes (4, 68, 132 and 196 MiB), encodes the MBR (type `0x0C`, LBA only, CHS fields `FE FF FF`) and checks an MBR and each FAT32 boot sector against the layout. The checks are freestanding, so the firmware can reuse them for the "unexpected layout" rule.
- **FAT type by cluster count.** FatFs and Microsoft's specification take the FAT type from the cluster count alone, not from the boot sector. A 64 MiB FAT32 volume therefore needs 512-byte clusters: about 113 000 on partition 1 and 129 000 on the slots. With 1 KiB clusters it would count as FAT16. The check requires at least 65 526 clusters. Whether the GPU firmware boots from 512-byte clusters is still to be confirmed on hardware.
- **mtools.** `mformat -F -R <reserved> -T <sectors> -i <image>@@<offset>` formats each partition inside the image file and `mcopy` copies the files: no root rights, no loop devices, the same on macOS and Linux. mformat writes only sectors 0, 1 and 6 of the reserved region. `MTOOLSRC=/dev/null` keeps a user's mtools configuration out, and fixed volume serial numbers keep the volumes the same between builds.
- **`pedal_image` host tool** (`tools/mkimage/pedal_image.cpp`, built from the host CMake project into `build/tools` without sanitizers). `layout` prints the partition table for the script. `mbr` writes the MBR. `boot-state` writes `BuildInitialBootState` into both copies: slot A active and confirmed, both slots with `app.bin`'s size and CRC32, sequence 1. `settings` writes generation 1 to `settings.0.json` (from `PlanSettingsSave`), with the effect section `{}` unless `--effect-settings` gives one, and refuses a document that does not read back. `check` verifies a finished image.
- **Check.** Every build ends with it, and a failure removes the partial image. It covers the MBR; each FAT32 volume (exactly its partition's size, at least 16 384 reserved sectors on partition 1); partition 1's reserved region (nothing but sectors 0–7 and the two copies is non-zero); both boot-state copies (decode and match `app.bin`); exactly the expected files per partition; each copied file reading back byte for byte.
- **File names.** `app.bin` is an 8.3 name, so the bootloader's FatFs finds it without long-name support. `settings.0.json` needs a long name: the framework's FatFs must enable LFN.
- **`app.bin` input.** `APP_BIN`, by default `build/app/app.bin`, where `make app` (task group 12) is to put it.
- *Alternative: our own FAT32 writer in `pedal_image`.* No mtools dependency and byte-reproducible images, but about 400 more lines of file-system code to maintain. Rejected in favor of mtools, which Buildroot's genimage also uses.

### D3. Boot-state record and update protocol

The record is a fixed 64-byte little-endian struct, padded to a full sector:

| Offset | Field | Type | Notes |
|---|---|---|---|
| 0 | magic | u32 | `'PDBS'` in byte order |
| 4 | format | u16 | 1 |
| 6 | reserved | u16 | |
| 8 | sequence | u32 | +1 on every write |
| 12 | active_slot | u8 | 0 = A, 1 = B |
| 13 | previous_slot | u8 | rollback target |
| 14 | trial | u8 | 1 = unconfirmed |
| 15 | attempts_left | u8 | trial boots left |
| 16 | slot[2].size | u32 ×2 | `app.bin` size (A, then B) |
| 24 | slot[2].crc32 | u32 ×2 | `app.bin` CRC32 |
| 32 | slot[2].version | u32 ×2 | packed semantic version, informational |
| 40 | last_trial | u8 | how the last trial ended: 0 none, 1 confirmed, 2 rolled back |
| 41 | reserved | 19 bytes | written as zero |
| 60 | crc32 | u32 | over bytes 0–59 |

A decoder checks magic and format before the CRC, because a future format may place its CRC elsewhere. Out-of-range slot, trial or last_trial values are rejected even when the CRC matches.

`last_trial` (task 20.9) was a reserved byte, so the format stays 1: records written before it read as "none", and a decoder that predates it ignores it. It is needed because a confirmed record and a rolled-back one otherwise look the same (both confirmed, with active and previous set), and the firmware that runs after a rollback must report it. The bootloader sets it when it rolls back, the confirmation sets it to confirmed, and an update switch resets it to none while the trial is pending. Implemented in `core/include/pedal/boot_state.h`.

Write rule: always write the copy that is *not* the newest valid one. A torn write therefore damages only the copy that was already stale. Selection picks the valid copy with the highest sequence. Sequence wrap-around is handled with serial-number arithmetic: `(int32_t)(a - b) > 0`.

The image CRC lives in the boot state rather than in a header or a sidecar file. Partitions 2 and 3 then hold nothing but `app.bin`, and the bootloader needs no extra file parsing.

```mermaid
stateDiagram-v2
    [*] --> Confirmed: factory image
    Confirmed --> Trial: update verified\n(active=new, previous=old,\ntrial=1, attempts=3)
    Trial --> Trial: bootloader boots new slot\n(attempts−1, watchdog armed)
    Trial --> Confirmed: app healthy ≥10 s\n(trial=0)
    Trial --> RolledBack: attempts == 0 at boot
    RolledBack --> Confirmed: bootloader sets\nactive=previous, trial=0
```

### D4. Bootloader flow

The bootloader is single-core, as `EnableChainBoot` requires, and uses Circle's EMMC driver and FatFs read-only. It loads the image into heap memory and chainloads it.

```mermaid
flowchart TD
    A[GPU firmware loads kernel8.img] --> B[Read boot-state copies 0 and 1]
    B --> C{Any valid copy?}
    C -- no --> D[Order: A then B, accept any image ≤ KERNEL_MAX_SIZE]
    C -- yes --> E{trial set?}
    E -- no --> F[Order: active, then previous]
    E -- yes --> G{attempts_left > 0?}
    G -- yes --> H[Write record attempts−1 to stale copy, start watchdog 15 s] --> F
    G -- no --> I[Write record active=previous, trial=0] --> F
    D --> J
    F --> J[Mount slot, read app.bin]
    J --> K{size and CRC32 match record?}
    K -- yes --> L[EnableChainBoot → start app]
    K -- no --> M{other slot left to try?}
    M -- yes --> J
    M -- no --> N[Halt: report on UART, no GPIO touched]
```

Rule: the bootloader configures no GPIO except its UART pins. Pin assignments belong to the effect (D8), so the bootloader cannot know them. The relay stays in bypass during boot through the reset pull-down on BCM GPIO 9–27 and the external pull-down (D12). Every decision and error goes to the UART.

Implemented in `bootloader/` (`make bootloader` → `bootloader/kernel8.img`):
- **Decisions in `core/`.** Every decision comes from the host-tested `boot_state.h`: `DecideBoot`, `PlanBootStateWrite`, `CheckImageSize` (before loading, against `kKernelMaxSize` and the recorded size) and `CheckImageCrc`. `WithoutRecordWrite` covers a failed record write. The Circle code only does I/O and logging.
- **Failed record write.** If the trial's attempt cannot be counted down, the trial slot would boot forever and never roll back. So the confirmed previous slot boots first this time, without the watchdog. A failed rollback write still boots the previous slot, and the write is retried at the next boot. A record counts as written only when its sector reads back and decodes to the same record.
- **Watchdog.** It guards only the trial slot itself (`kTrialWatchdogSeconds` = 15). A fallback to the previous slot during a trial runs without it.
- **Read-only FatFs.** The bootloader compiles its own FatFs from Circle's sources with `bootloader/fatfs/ffconf.h`. `FF_FS_READONLY = 1` removes every write path, so no FatFs write function is in the binary. Volumes `0:`/`1:` map to Circle's partition devices `emmc1-2`/`emmc1-3`, and long file names are off (`app.bin` is 8.3).
- **Linking without Circle's FatFs.** Circle's own FatFs library is not linked. circle-stdlib's file syscall glue would pull in a read-write FatFs, so the few newlib syscalls that libstdc++'s terminate path reaches are stubbed in `bootloader/syscalls.cpp`. The allocator still comes from circle-stdlib.
- **Boot-state sectors** are read and written through Circle's partition device `emmc1-1`, at the partition-relative sectors of D2.
- **Image buffer.** `app.bin` is loaded into a `kKernelMaxSize` heap buffer that is never freed. Circle copies the image only after `main()` has returned, and freeing it would let the allocator overwrite part of it.
- **Pins.** The UART log (PL011, GPIO 14/15, 115200 baud) is always on, whatever `cmdline.txt` says. There is no screen and no activity LED, and the EMMC driver touches no GPIO on the Zero 2 W.
- **Handoff.** `main()` returns `EXIT_REBOOT` after `EnableChainBoot`, and Circle's sysinit jumps to the image. A halt returns `EXIT_HALT`.
- **Own Circle build.** The bootloader builds against its own single-core circle-stdlib tree in `build/circle-stdlib-boot` (see Risks), not against the app's `external/circle-stdlib`.

### D5. Update session and trial confirmation

The update runs on core 0. Its state machine lives in `core/` (host-tested), and the I/O is behind interfaces. Write permissions come from a central `WritePolicy` (D9).

```mermaid
sequenceDiagram
    participant H as Companion app
    participant P as Pedal (core 0)
    participant SD as SD card
    H->>P: update.begin(size, sha256, version)
    P->>P: check size ≤ KERNEL_MAX_SIZE, force bypass, policy=Update
    P-->>H: ok(slot=B)
    loop chunks (4 KiB from the bench tool, up to max_chunk = 8180 bytes)
        H->>P: update.chunk(offset, data)
        P->>SD: write app.bin on partition 3
        P-->>H: ok(next_offset)
    end
    H->>P: update.commit
    P->>SD: f_sync, close, read back app.bin
    P->>P: SHA-256 == expected? compute CRC32
    P->>SD: write boot-state copy (active=B, trial=1, attempts=3)
    P-->>H: ok(reboot pending)
    P->>P: flush settings/logs, reboot
    Note over P: bootloader boots B on trial
    P->>P: boot state has trial set: policy=Trial
    P->>P: startup ok + 10 s audio without fault
    P->>SD: write boot-state copy (trial=0), policy=Normal
```

SHA-256 checks the transfer end to end, including the read-back. CRC32 is what the bootloader checks on every boot, because it is cheap. While a trial is pending, the new firmware does not save settings under a newer effect schema version. That way a rollback still finds settings the old firmware wrote.

Implemented in `core/include/pedal/update_session.h` as `UpdateSession`, against `ISlotWriter` (create, append, close, read back and discard `app.bin` on a slot) and `IBootStateStore` (load the selected copy, write a planned copy):
- **Begin** rejects a size of 0 or above `kKernelMaxSize`, a second session, a begin after a switch (reboot pending) and a begin while this firmware is itself on trial, because the inactive slot then holds the rollback target. Otherwise it targets the inactive slot (slot A without a boot state), enters `Update(slot)` and only then opens the file.
- **Chunks** must arrive at the expected offset. A wrong offset or a chunk past the announced size is rejected without a write, and the session keeps running; every error carries the offset the session expects next, so the host resumes there.
- **Commit** before all bytes arrived is an error that keeps the session running. Otherwise it closes the file and reads it back in 4 KiB blocks, computing SHA-256 and CRC32 in one pass. A short file or a SHA-256 mismatch fails. On a match it writes `BuildUpdateSwitch` to the stale copy (`PlanBootStateWrite`), using the boot state loaded at begin, and returns to `Normal`.
- **Session end** comes from commit, abort, link loss, a storage error, or 30 s without begin, chunk or commit (`Poll(now)`, monotonic milliseconds; rejected chunks count as activity). Every end without a switch discards the file, returns the policy to `Normal` and leaves both boot-state copies untouched. The last outcome is kept for status reporting.
- **Bypass** stays with the framework: it forces bypass when begin succeeds and restores the previous state when a session ends without a switch.

Implemented in the framework (task group 20):
- **Slot writer** (`framework/storage/slot_writer.h`). `CSlotWriter` implements `ISlotWriter` on FatFs: `Open` mounts `slota:` or `slotb:` and creates `app.bin`, `Close` runs `f_sync` and `f_close`, and `ReadBack` reads through one sequential read handle. When the session ends or after the switch, the volume is unmounted, so outside an update no slot is mounted at all. Every sector still passes `CSdCard`, whose `WritePolicy` allows the slot only in `Update` mode for that slot.
- **Session.** The kernel owns one `UpdateSession` in static storage (its 4 KiB read-back buffer would not fit the kernel's stack) and implements the link's update requests (D11) around it. Begin needs a usable partition 1 (otherwise `unavailable`), and also works in the degraded path without partition 4.
- **Bypass** (task 20.3). After an accepted begin the kernel blocks engaging (`BypassController::BeginUpdate`) and waits up to 100 ms for the relay to drop before it replies, so the first chunk is written in bypass. The main loop restores the previous state (`EndUpdate`) once the session has ended without a switch. After a switch the pedal stays in bypass and reboots once the reply is out.
- **Session end** (task 20.6). The session remembers the USB connection it began on: the port opening number while DTR is set. DTR dropping, or a new opening, ends it as "link lost". An unplugged cable shows only at the next bus reset, because Circle reports no suspend; until then the 30 s inactivity timeout ends it.
- **Trial** (task 20.7, `core/include/pedal/trial_monitor.h`). At startup, as soon as the card layout is known (and also when partition 4 failed), the kernel reads the boot state. With the trial flag set it enters the `Trial` write mode and starts `TrialMonitor` when the main loop begins. The monitor confirms after 10 s of continuous health: core 1 completing blocks and no codec fault. A fault ends the trial for this boot: the audio path stops after it ran, or it is not up within 5 s (a degraded startup). From then on the main loop stops re-arming the watchdog, which resets the pedal within 2 s, and the bootloader counts the attempt. The confirmation is written with `BuildTrialConfirmed` and `PlanBootStateWrite`. If the write fails it is retried every second, and the watchdog keeps being re-armed while the audio stays healthy. On success the write mode returns to `Normal`.
- **Settings under a newer schema** (task 20.8). On trial, when the effect-setup step migrated any section (`EffectSettingsReport::OlderSchemaLoaded`), the settings store holds its saves back (`CSettingsStore::HoldSaves`). Changes stay pending and are saved after the confirmation. A reboot during the hold leaves them unsaved, so a rollback finds the card exactly as the previous firmware wrote it.
- **Status** (task 20.9). `update.status` reads the boot state from the card on every request. The last result is this run's last session if there was one (`switched`, `aborted`, `link_lost`, `timed_out`, `verify_failed`, `storage_failed`). Otherwise it comes from the boot state: `trial` while the flag is set, then `last_trial` (`confirmed`, `rolled_back` or `none`).
- **Version.** `update.begin` carries the version as `major.minor.patch`. It is packed into the record's u32 as major 8 bits, minor 8 bits and patch 16 bits (`core/include/pedal/firmware_version.h`) and is informational only.

### D6. Framework startup and multi-core split

```mermaid
sequenceDiagram
    participant C0 as Core 0 (system)
    participant C1 as Core 1 (audio)
    participant FX as Effect
    C0->>C0: Circle core init (IRQ, timer, logger to RAM)
    C0->>C0: relay GPIO from Effect::kHardware = low (bypass), watchdog service
    C0->>C0: EMMC, mount partition 4, load settings
    C0->>FX: construct, receive settings (before Init)
    C0->>C0: I2C, DA7212 config, I2S start
    C0->>C0: controls, optional display
    C0->>FX: Init(settings, context)
    C0->>C1: start audio loop
    loop every block
        C1->>C1: read input block from I2S queue
        C1->>FX: Process(block, controls)
        C1->>C1: write output block to I2S queue
    end
    C0->>C0: USB link, restore bypass state (mute ramp)
    C0->>C0: main loop: USB, settings writer, logger, update, watchdog
```

- Core 0 runs Circle services, USB, storage, update and watchdog. Core 1 runs only the audio loop. Core 2 runs display rendering, if a display is present. Core 3 is left free for effects that need more DSP; the API for using it is deferred.
- The audio loop uses Circle's sound queue API: input through the read queue, output through the write queue, depth 2 blocks. Defaults: 48 kHz, 64 frames per block (about 1.3 ms), tunable at build time. Samples are converted between the codec's integer format and float at the effect boundary.
- *Alternative: process inside the I2S DMA interrupt on core 0.* Lowest latency, but USB and SD interrupts on the same core would cause dropouts. Rejected.

The skeleton is implemented in `framework/` (`make app` → `build/app/<effect>/app.bin`):
- **Startup sequence in `core/`.** `core/include/pedal/startup.h` lists the steps after Circle's core services in spec order, with the effect setup after the settings load and the bypass restore after USB, as in the diagram. `RunStartup` calls the framework's `IStartupSteps` per step. A table, `kStartupRules`, holds what each step costs on failure: a step can provide a capability (`Storage`, `AudioPath`, `UsbLink`), lost when it fails; it can need one, and is skipped without it; and only the relay step halts. The degraded path follows: a failed codec, I2S stream or effect init removes `AudioPath`, so the effect init, the audio start and the bypass restore are skipped, while controls, display and USB still start. Without storage, the settings step still runs and falls back to defaults. Host-tested.
- **Steps not built yet.** Steps of later task groups (the USB link) log "not implemented yet" and report a failure; a failed USB step costs only `UsbLink`, so audio and bypass still run.
- **Relay first.** The effect defines `pedal::kRegisteredEffect` (`core/include/pedal/effect_registration.h`), a constant-initialized object pointing at its `kHardware`. The framework reads the relay pin from it before the effect exists. A second definition fails to link, a missing one leaves an undefined reference; `PEDAL_REGISTER_EFFECT` defines it (D8). The relay pin is checked against BCM 9..27 again at runtime (`IsRelayGpio`); a failure halts startup, leaving the relay to its pull-downs.
- **Watchdog.** During startup the watchdog runs with 15 s (`kStartupWatchdogSeconds`) and is re-armed after every step: it may still run from the bootloader's trial, and single steps such as the SD card init take a noticeable part of 2 s. The main loop then re-arms it with 2 s every 250 ms, but only when `WatchdogGate` (`core/include/pedal/watchdog.h`) sees core 1's block counter advance; without a running audio loop, the main loop's progress suffices.
- **RAM log.** Circle's logger writes into `CRamLogDevice` (`framework/storage/ram_log.h`): a 64 KiB ring (`pedal::LogBuffer`) in BSS that keeps the newest text and counts the overwritten bytes, so the log writer (task group 13) can report a gap. Each write is also copied to the UART. The logger calls the device outside its own lock, from any core and from interrupt handlers, so the ring has its own IRQ-level spin lock; core 1 must not log.
- **Cores.** The app's circle-stdlib tree is configured with `ARM_ALLOW_MULTI_CORE`; the bootloader's tree is not. `CPedalCores` (`framework/cores.h`) starts cores 1 to 3 with Circle's core services. Core 1 waits for `StartAudio(IAudioLoop&)`, then loops over `ProcessBlock()` and counts blocks in a lock-free atomic; cores 2 and 3 halt until the display and DSP APIs need them. The main loop sleeps in `WFI` between iterations; the 100 Hz timer tick wakes it.
- **Build.** `framework/Makefile` runs in `build/app/<effect>/` and finds sources through `vpath`, so objects of two effects never mix and the source tree stays clean; source file names must therefore be unique. The size check fails the build when `app.bin` exceeds `KERNEL_MAX_SIZE`, or when the image in memory up to `_end`, BSS included, does: Circle puts the kernel stacks right after `KERNEL_MAX_SIZE`.
- **Audio settings.** Sample rate, block size, queue depth and the codec clock mode are build-time constants in `core/include/pedal/audio_config.h` (48 kHz, 64 frames, 2 blocks, codec master), with compile-time checks: a rate the DA7212 controller supports (44.1, 48 or 96 kHz) and 16 to 1024 frames.
- **I2S stream.** One DMA chunk per block, input and output; read and write queues of 2 blocks of signed 24-bit samples in 32-bit words. The Pi's PCM block is clock slave in codec-master mode. The stream starts at the audio-stream step, the audio loop only at the audio start.
- **Audio loop.** `CAudioEngine` (`framework/audio/audio_engine.h`) implements `IAudioLoop`: core 1 polls the read queue every 20 µs until a block is there, reads it, and `AudioBlockBuffers` (`core/include/pedal/audio_convert.h`, host-tested) de-interleaves it into float spans, hands the effect a silent output, and converts back, clamping to -1.0 .. 1.0 and turning NaN into silence. Both directions scale by 2^23, so passthrough is bit-transparent. Before core 1 starts, the queues are emptied (only the queues: the I2S device's own `Flush` also clears the PCM FIFOs of the running stream) and one block of silence is queued. Circle's queue calls take a spin lock shared with the DMA interrupt only, never with non-real-time code. The polling wait was chosen over Circle's have-data callback, which fires only when the read queue is half full, too late at a depth of 2 blocks.
- **Dropouts.** A block counts as a dropout when the read queue was full when core 1 came for it (input was discarded and the output ran dry), or when the write queue had no room. Core 1 counts in a lock-free atomic; the main loop logs new dropouts at most once per second. The effect plugs in through `pedal::IAudioProcessor` (`core/include/pedal/audio_block.h`), which `pedal::EffectBase` implements (D8).
- **UART.** The serial device runs interrupt driven, so a log line goes into its transmit buffer. A polled UART busy-waits for every character, about 7 ms per line at 115200 baud: on core 0 that stalls the main loop, and in an interrupt handler that logs it delays every other interrupt on the core by longer than the two-block audio queue.

### D7. DA7212 sound controller

The framework adds a `CDA7212SoundController` that configures the codec over I2C: power-up, PLL, digital audio interface format, routing of line input to ADC and DAC to line output, volumes, and a mute control used for click suppression. The I2S device is created without automatic controller probing. This matters because the WM8960 also sits at I2C address 0x1A, so a probe could write WM8960 registers to the DA7212.

The Codec Zero carries a DA7212, as Raspberry Pi's product brief and its Linux support state; earlier drafts of this change said DA7213. The DA7212 has no chip ID register, so the controller identifies it by its register defaults after a soft reset.

Every DA7212 clock mode needs MCLK, which the board supplies from an onboard 11.2896 MHz oscillator. Two clock arrangements are possible at 48 kHz:

- the codec as I2S clock master, its PLL generating the 12.288 MHz system clock from MCLK (Raspberry Pi's Linux driver runs the board this way);
- the Pi as clock master, the codec PLL in sample-rate-matching mode following the Pi's word clock.

The spike (task group 2) supports both; the change `hardware-tests` runs it on hardware, codec-master first, and records the working mode, the register sequence and the findings in `docs/dev/codec-zero.md`. The sequence is derived from the DA7212 datasheet and cross-checked against Raspberry Pi's Codec Zero configuration.

The sound controller (task group 14) was built **provisionally**, before `hardware-tests` ran, from the spike's sequence; `hardware-tests` task 6.4 compares it with the recorded results and corrects it. Implemented in `framework/audio/da7212_controller.h` as `CDA7212SoundController`, a Circle `CSoundController`:
- **Data in `core/`.** The routing tables (`kInputPath`, `kOutputPath`), the DAI format, the headphone control value, the SR code and system clock per rate, the headphone gain (1 dB steps, -57 to +6 dB) and the PLL divider live in `core/include/pedal/da7212.h` and are host-tested against the register table in `docs/dev/codec-zero.md`. The controller only sequences them over I2C.
- **Identification.** `Probe` wakes the codec, soft-resets it and compares the reset signature; any mismatch fails the codec step (the degraded path), so a device other than the DA7212 is never configured. A missing MCLK indication is only logged.
- **Configuration** follows the spike's order: I/O level, bias and 40 ms VMID settle, sample rate, I2S 24-bit format, PLL divider, clocks, routing, headphone gain, charge pump, headphone amplifiers. Codec-master mode fails without PLL lock within 100 ms; pi-master mode enables sample-rate matching after the I2S stream runs and fails without SRM lock within 1 s. Register read-back differences in the routing are logged as findings, not failures, as in the spike.
- **Mute and volume.** The output (the headphone amplifiers, which drive AUX OUT) stays muted from configuration until the audio start, and is muted again before a framework-requested reboot. The amplifiers' gain ramp is on, so mute and volume changes ramp instead of stepping. `SetControl` offers mute and volume on the output jack for both channels; the ramp rate register (`GAIN_RAMP_CTRL`) stays at its default.
- **No probe.** `CPedalSoundDevice` (`framework/audio/sound_device.h`) derives from Circle's I2S device, passes no I2C master, so Circle probes nothing, and returns the DA7212 controller from `GetController()`.

### D8. Effect API

```cpp
namespace pedal {

struct AudioBlock {                       // 32-bit float, -1.0..1.0 (core/include/pedal/audio_block.h)
    std::array<std::span<const float>, 2> in;   // 0 = left, 1 = right
    std::array<std::span<float>, 2>       out;  // starts silent
    std::size_t frames;
};

struct DeviceId {                         // reported on the USB link (D11)
    std::uint32_t vendor;                 // 0x00000000: development builds
    std::uint32_t deviceType;
    constexpr std::uint64_t Value() const { return (std::uint64_t{vendor} << 32) | deviceType; }
};

struct Hardware {                         // compile-time pin assignment, one per effect
    Gpio relay;                           // must be BCM 9..27 (pull-down at reset)
    Gpio footswitch;
    std::optional<Gpio> statusLed;
    ControlList controls;                 // up to kMaxControls, written as a braced list
    std::optional<Mcp3008Bus> adc;        // SPI0 + chip select, needed for potentiometers
    std::optional<DisplayConfig> display; // default: none
};

template <typename TSettings>             // aggregate struct, reflected by Glaze
class Effect : public EffectBase {
public:
    using Settings = TSettings;           // must expose `static constexpr unsigned schema`
    // Each derived effect defines: static constexpr Hardware kHardware{...};
    //                              static constexpr DeviceId kDeviceId{...};
    virtual bool Init(const Settings&, const EffectContext&) { return true; }  // core 0, may allocate
    virtual void OnSettings(const Settings&) noexcept {}              // core 1, block boundary
    virtual void Process(AudioBlock&, const ControlValues&) noexcept = 0;  // core 1
    virtual void Render(Canvas&, const ControlValues&) {}              // core 2, after Init
    virtual bool Migrate(unsigned fromSchema, std::string& effectJson) { return fromSchema == Settings::schema; }
};

}  // namespace pedal

PEDAL_REGISTER_EFFECT(PassthroughEffect);  // exactly one per build; a second definition fails to link;
                                           // also runs static_assert(ValidateHardware(PassthroughEffect::kHardware))
```

- **Pin assignment** is part of the effect, as a `static constexpr Hardware kHardware`. The framework reads it through the registered type without constructing the effect, so the relay pin is driven low as the very first startup step. A `consteval` validator, triggered by `PEDAL_REGISTER_EFFECT`, fails the build when:
  - a pin is used twice;
  - a pin collides with the Codec Zero (I2C1 GPIO 2/3, I2S GPIO 18–21, its onboard button and LED pins from the schematic);
  - the relay is outside GPIO 9–27;
  - a GPIO overlaps SPI0 (GPIO 7–11) while an MCP3008 or an SPI display is declared.

  Negative compile tests (CMake `try_compile`) check that each rule fires. The passthrough effect ships a default assignment that authors copy and adapt.

- **Settings serialization** uses a type-erased `SettingsCodec` that the `Effect<T>` base builds from `glz::read`/`glz::write` for `T`. The effect writes no serialization code; field names, renames and enums go in `glz::meta` only when the defaults do not fit. Read options: `error_on_unknown_keys = false` (Glaze defaults to `true`) and `null_terminated = false` (D10). Missing keys keep their defaults, which is Glaze's default behavior.
- **Live settings** use a triple buffer. Core 0 deserializes into a free `Settings` instance and publishes it with an atomic index. Core 1 picks it up at the next block boundary and calls `OnSettings` with a reference, so the audio path does no allocation, no lock and no copy. Effect authors are advised to use fixed-size fields (numbers, enums, `std::array`), so that applying settings never allocates.
- **Controls** are `Control` entries in `kHardware`: id, name, type (switch, encoder, pot), GPIO pins or MCP3008 channel, and range, step and default. Core 0 decodes them and publishes the values as lock-free atomics in `ControlValues`. Switches are debounced and encoders quadrature-decoded.
- **Potentiometers** go through an `IAdc` interface implemented by an MCP3008 driver (10-bit, 8 channels, Circle's SPI0 master, 3.3 V reference). Core 0 samples each declared channel at 200 Hz. A moving average plus a hysteresis band of a few LSB removes jitter, and the value is then mapped to the control range.
  - **Pickup rule:** after power-on or a preset selection, a pot keeps its stored value until the knob leaves the hysteresis band around the reading taken at that moment. Selecting a preset therefore never jumps to wherever the knob happens to sit.
- **Input decoding** is pure logic in `core/`, fed with samples and monotonic time by core 0:
  - `debounce.h`: a level is accepted after it has been stable for 20 ms (`kSwitchDebounceTime`, footswitch and switches). Every edge restarts the clock, so bounce and glitches shorter than that give no transition. It must also be called when the level did not change, so time can pass.
    - *Alternative: act on the first edge, then lock out for 20 ms.* No latency, but a single noise spike on the footswitch line would toggle bypass. Rejected.
    - *Alternative: a short filter (about 3 ms), then a 20 ms lockout.* About 3 ms of latency, but one more parameter and a more complex state machine, and the stable-wait latency of 20–30 ms per press is not noticeable on a stomp switch. Rejected.
  - `quadrature.h`: a Gray-code transition table, one detent per 4 valid transitions (2 for half-step encoders). Transitions that skip a state are ignored, and bounce cancels out. `StepValue` moves the value by `detents * step`, then snaps and clamps it.
  - `value_range.h`: `SnapToRange` clamps a value and moves it to the nearest of `minimum + k * step` or `maximum`. The maximum stays reachable even when it is off the grid, and the encoder steps from it to the top grid value. Values are counted from the minimum, so fractional steps do not drift.
  - `potentiometer.h`: an 8-sample moving average (40 ms at 200 Hz) feeds a hysteresis follower with a band of 4 LSB: a ±2 LSB jitter spreads over 4 LSB. The position moves only when the average leaves the band, and then trails it by the band. It therefore spans `band..1023 - band`, and exactly that span maps to the control range, so both end stops give the exact minimum and maximum. After the knob stops, the first jitter peak can move the position once more, by at most half the band; after that it is stable.
  - The pickup rule holds the stored value until the filtered position changes, which is the knob leaving the band around the position at the moment of the hold. Without readings yet (power-on, or an MCP3008 that does not answer), the reference is the first reading, and until then the stored value simply stays.

Implemented in `core/include/pedal/` (header-only where templates need it) and `effects/passthrough/`:
- **Hardware** (`hardware.h`). `Control` entries are built with `SwitchControl`, `EncoderControl` and `PotentiometerControl` and listed in a `ControlList` (at most `kMaxControls` = 16, written as a braced list); `pedal::ControlIndex(kHardware, "id")` gives a control's index at compile time and fails the build for an unknown id. `Mcp3008Bus` (chip select CE0 or CE1, clock) and `DisplayConfig` (bus, I2C address, SPI chip select, data/command and reset pins, frame rate) carry only what the validator needs; the display model is chosen in task group 21.
- **Validator** (`hardware_check.h`). `ValidateHardware` is `consteval` and returns the first problem as `HardwareCheck` (error, GPIO or MCP3008 channel, the earlier and the rejected user). Beyond the four rules above it rejects GPIOs above 27, the log UART (GPIO 14/15, which the framework owns), chip selects off CE0/CE1, a chip select on an I2C display, a frame rate outside 1..30, and controls with an empty or repeated id, pins that do not fit the type, a bad range (minimum ≥ maximum, negative step, default outside), a potentiometer without MCP3008, or a channel out of range or used twice. The Codec Zero pins are the `constexpr` table `kCodecZeroPins` (GPIO 0, 1, 2, 3, 18–21, 23, 24, 27). `PEDAL_REGISTER_EFFECT` passes the result into `pedal::ReportHardware<error, pin, first user, index, second user, index>`, whose `static_assert` names the rule; the compiler's instantiation note prints the template arguments, so the message names the GPIO and both users.
- **Registration** (`effect_registration.h`). `PEDAL_REGISTER_EFFECT(Type)` defines `pedal::kRegisteredEffect` (hardware, device ID, factory) from `consteval MakeEffectRegistration<Type>()`, which `static_assert`s that the type derives from `EffectBase` and declares `kHardware` and `kDeviceId`. Two registrations fail to compile (one source) or to link (two sources); none fails to link. The factory constructs the effect once into static storage (placement new, no heap, never destroyed).
- **Negative compile tests.** `tests/compile_fail/register_effect.cpp` breaks one rule per `PEDAL_CASE_*` define. Instead of configure-time `try_compile`, each case is an executable outside `all` that a ctest test builds, passing when the output carries the rule's message; this way the cases rerun on every `make test` against the current headers. A control case must build. Cases: no registration, two in one source, two sources, missing `kDeviceId`, pin used twice, Codec Zero pin, relay outside 9–27, SPI0 overlap. The other rules are checked by `static_assert`s on `ValidateHardware`'s result in `tests/test_hardware.cpp`.
- **Settings codec** (`settings_codec.h`). `SettingsCodec<T>` reads with the tolerant options (`json_options.h`), starting from a default `T`, and writes with the `schema` key stamped in. The framework sees it only through `EffectBase` (`SettingsSchema`, `ApplySettings`, `SerializeSettings`, and `Migrate` from `EffectSettingsMigrator`). Glaze reflects only types with linkage, so a settings type must not sit in an unnamed namespace.
- **Live settings.** `TripleBuffer<T>` (`triple_buffer.h`): the writer fills its back slot and publishes it with one atomic exchange of the middle index; the reader takes the newest one at a block boundary. `Effect<T>::ApplySettings` (core 0) reads into the back slot, keeps a core-0 copy for `SerializeSettings` and publishes; `ProcessAudio` (core 1) calls `OnSettings` when a new slot arrived, then `Process`. `Start` takes the startup settings on core 0 before core 1 runs, so `Init` gets them and the first block calls no `OnSettings`. `LiveSettings()` gives `Process` the current settings. Init returns `bool`: false fails the effect-init step.
- **Startup hand-over** (`effect_settings.h`, task 15.14). The effect-setup step constructs the effect, resets `ControlValues` to the declared defaults, and runs `HandOverEffectSettings`: older sections through `Migrate`, a newer live schema reported, the live section applied, or the defaults when it does not parse (the stored text stays). Migrated sections are saved by the settings writer. The effect-init step calls `Start` with the sample rate, block size and `ControlValues`; with it, the audio start runs on target.
- **Control values** (`control_values.h`): one lock-free `std::atomic<float>` per control index, relaxed loads and stores.
- **Passthrough** (`effects/passthrough/passthrough_effect.h`): `level` (default 1.0) scales every sample; at unity the output equals the input bit for bit. It declares the task 2.7 pins plus the MCP3008 on CE0, and device ID vendor 0, type 1.

Controls (task group 16):
- **Switch modes.** A switch control is a `SwitchMode::Toggle` push button (each debounced press flips 0 and 1; the value is saved and restored) or a `SwitchMode::Level` latching switch (1 while closed; at power-on the contact decides, not the stored value). Toggle is the default.
- **Decoding** (`core/include/pedal/control_inputs.h`, host-tested). `ControlInputs::Start` restores the stored values: encoders and toggles continue from them, potentiometers hold them (pickup rule), level switches read their contact. `SamplePins` runs the debouncers and quadrature decoders, `SampleAdc` the potentiometer filters; both publish to `ControlValues` and set a change bit per control in one atomic word, which `TakeChanges` empties. They touch different controls, so the interrupt and the main loop never share decoder state. A change of the stored values after `Start` (a preset selection, task group 19) needs a handoff into the interrupt; it is not built yet.
- **Sampling.** Switch and encoder contacts, and the bypass footswitch (D12), are sampled every 1 ms from a `CUserTimer` interrupt on core 0 (system timer 1, free in this app): an SD write can stall the main loop for tens of milliseconds, and polling there would lose encoder transitions. Contacts are inputs with pull-up, switched to ground. The interrupt also wakes the main loop from `WFI` every millisecond, so the main loop reads the potentiometers at 200 Hz (`kAdcSamplePeriod`) through `IAdc`; SPI transfers stay out of the interrupt. The controls step therefore always runs, also for an effect without controls, because the footswitch needs the timer.
- **MCP3008** (`framework/io/mcp3008.h`, protocol in `core/include/pedal/mcp3008.h`). Circle's polled SPI0 master, mode 0, at the declared clock; CE0 or CE1. GPIO 9 (MISO) resets to pull-down, so the driver pulls it up: a missing converter then reads its null bit high and the reply is rejected. At startup one reading of channel 0 decides; a missing MCP3008 is logged and the potentiometers keep their stored values while audio and bypass work normally. A failed reading later is logged once.
- **Persistence** (`core/include/pedal/control_settings.h`). At the controls step the stored map is clamped to the declarations (`ClampControlValues`), missing controls get their defaults, and a changed map is saved. In the main loop, changed controls are written into the live settings (`RecordControlChanges`), which also sets `modified` while a preset is selected (D14); the coalescing writer saves them.

### D9. Write policy

Every SD write goes through `WritePolicy::Check(partition, sector range)`. The policy has three modes:

- `Normal`: partition 4 only.
- `Update(inactiveSlot)`: partition 4, the inactive slot, and the two boot-state sector ranges of partition 1. From update begin until the boot state is switched or the update is aborted.
- `Trial`: partition 4 and the two boot-state sectors, no slot. New firmware runs in this mode from startup, when the boot state's trial flag is set, until it writes the confirmed record and returns to `Normal`. After the switch, the inactive slot holds the old firmware, the rollback target; firmware on trial cannot overwrite it.

On partition 1 only the two boot-state sectors themselves are writable, never the FAT structures or files around them. Every range must also lie inside its partition (sizes from the card layout): sector numbers are partition-relative, and a sector past the end of partition 1 would land in slot A. Empty ranges are rejected. Implemented in `core/include/pedal/write_policy.h`.

FatFs volumes for partitions 2 and 3 are mounted only during an update (read-write, inactive slot only) or when reading version information (read-only). The policy is pure logic in `core/` and is unit-tested. Violations are rejected and logged.

The app enforces this in `CSdCard` (`framework/storage/sd_card.h`), the only code that writes sectors:
- **Own FatFs.** The app compiles FatFs from Circle's sources with its own `framework/storage/fatfs/ffconf.h`, the same way the bootloader does: volumes `boot:`, `slota:`, `slotb:` and `settings:` are partitions 1 to 4, long file names on, no RTC, not reentrant (core 0 only). Its `disk_write` goes through `CSdCard`, and a rejected write reaches FatFs as `RES_WRPRT`. Circle's FatFs library and circle-stdlib's file glue are not linked (`framework/syscalls.cpp` stubs the newlib file calls), so no other path to the card exists.
- **Layout first.** At startup `CSdCard` reads the MBR and each partition's boot sector and checks them with `CheckPartitionTable` and `CheckPartitionVolume` (`core/include/pedal/sd_layout.h`). The policy's partition bounds are the layout constants, so they are only trusted on a card that matches them: with an unexpected partition table nothing is ever written, and a partition whose volume does not match stays read-only. The storage step fails when partition 4 is not usable.
- **Then the policy.** Every write is checked against the layout result, then `WritePolicy::Check`, then for whole sectors. Each rejection is logged with partition, sector range and reason (`WriteRejectionName`).

### D10. Settings envelope and double files

Settings are written as `settings.0.json` and `settings.1.json` on partition 4:

```json
{ "format": 1, "generation": 42, "crc32": "9a3c11f0",
  "payload": {
    "framework": { "bypass": { "powerOn": "last", "engaged": true },
                   "controls": { "gain": 50 },
                   "activePreset": 2, "modified": false },
    "effect":    { "schema": 1, "level": 1.0 },
    "presets": [ { "id": 2, "name": "Song A",
                   "controls": { "gain": 70 }, "effect": { "schema": 1, "level": 0.8 } } ] } }
```

The CRC covers the exact payload text. The reader captures `payload` as raw JSON (Glaze's raw-JSON wrapper), checks the CRC, and only then parses it into the framework struct and the effect struct. Saves are coalesced (at most one per 2 s), run on core 0, alternate between the two files, and end with `f_sync`.

Implemented in `core/` as text-in, text-out functions (`settings.h`, `settings_envelope.h`); file I/O stays in the framework:
- **Envelope.** `crc32` is 8 hex digits (written lower case, read in either case). `generation` is 64-bit, so it never wraps. The reader refuses documents above 64 KiB before parsing. It reads `format` on its own first, so a later format may change the rest of the envelope and still gets "unsupported format", not "malformed". Errors: `TooLarge`, `Malformed` (including truncated files), `UnsupportedFormat`, `BadChecksum`, `BadPayload`.
- **Glaze options.** `error_on_unknown_keys = false` and `null_terminated = false` everywhere: inputs are `string_view`s, and with Glaze's default Glaze reads one byte past the end of the view. Reflected types need linkage, so private structs live in `pedal::detail`, not in an anonymous namespace.
- **Effect sections** (live and per preset) stay raw JSON until migration and the effect's own parse, so a changed effect type cannot make the framework section or the presets unreadable. The framework stamps `"schema"` into a section (`StampEffectSchema`), because Glaze does not serialize the static `Settings::schema`. A section without the key counts as schema 0.
- **Two files.** The higher valid generation wins; on a tie the first file. The next save goes to the other file with generation + 1, or to `settings.0.json` with generation 1 when no file is valid.
- **Presets.** `SavePreset` inserts or replaces by id on a copy, serializes it and checks the limits (`kMaxPresets`, `kMaxSettingsDocumentSize` in `limits.h`). It commits only on success, so a rejected save changes nothing in memory or on the card. Replacing a preset is allowed at the limit.
- **Clamping.** Declared controls are clamped to their range and reported for the log. A missing control gets its default without a report, a NaN gets its default with one, and values of undeclared controls are kept.
- **Migration.** The live section first, then every preset with an older schema, goes through the `Migrate` hook; success stamps the current schema. A rejected migration, an unreadable schema, or a result that is not an object leaves the section as it was and is reported, and tolerant parsing then loads what still fits. Sections from a newer schema are not touched.

The framework side lives in `framework/storage/` and runs on core 0:
- **Load.** `CSettingsStore::Load` reads both files from `settings:` (at most 64 KiB + 1 bytes, so an oversized file still reports `TooLarge`), logs why a file is skipped, and takes the payload of the newest valid document. Without one, or without storage, it logs "using defaults". Clamping and migration need the effect's declarations and are applied by the effect API and the controls (task groups 15, 16).
- **Coalescing writer.** `SaveScheduler` (`core/include/pedal/save_scheduler.h`, host-tested) writes a pending change once 2 s have passed since the last attempt, so a single change after a quiet period is saved at once and a burst of encoder steps costs one write per 2 s. The main loop polls it. A save goes to the file `PlanSettingsSave` picks, is truncated and rewritten, then `f_sync`ed. A failed write is retried 2 s later; a document that cannot be built (too large, too many presets) is logged and not retried until the next change.
- **Reboot.** `CKernel::RequestReboot` ends the main loop; `Run` then saves a pending change at once, flushes the log, and returns, and `main` resets through `EXIT_REBOOT`.
- **Log file.** `CLogWriter` drains the RAM log into `settings:/pedal.log` every second, or sooner when the ring is half full, and ends every flush with `f_sync`. Text the ring overwrote is recorded as `[log] N bytes lost`. A chunk that would take the file past 1 MiB first rotates it: `pedal.1.log` is deleted, `pedal.log` renamed to it, and a new `pedal.log` started, so the card holds the current file plus one previous. After a file error the writer logs once and stops for the rest of the run; the settings are not affected. Constants and decisions in `core/include/pedal/log_file.h`, host-tested.
- **Boot state.** `CBootStateStore` implements `IBootStateStore` for the update session and the trial confirmation: it reads both copies from partition 1 through `CSdCard` (an unreadable copy counts as erased), selects with `SelectBootState`, and writes a planned copy as a zero-padded sector, then reads it back and compares. The write policy admits it in update and trial mode only.
- *Alternative: write to a temp file, then rename.* On FAT the rename is not atomic, and the unlink-plus-rename window needs recovery logic of its own. Rejected.

### D11. USB link

The link uses Circle's `CUSBCDCGadget`. On the wire every frame is `0x00 | COBS(type u8 | flags u8 | request_id u16 | payload | crc32 u32) | 0x00`, little endian, with the CRC32 (D3's CRC-32/ISO-HDLC) over header and payload and at most 8 KiB decoded (8184 bytes of payload). Both sides send the leading delimiter: it ends whatever garbage came before, so garbage costs one rejected pseudo-frame and never the next real frame. Empty frames between delimiters are ignored. The codec lives in `core/` (`cobs.h`, `frame.h`): `EncodeFrame` COBS-encodes header, payload and CRC in pieces straight into the transmit buffer, and `FrameDecoder` takes one byte at a time into fixed inline buffers (about 16 KiB, kept in static storage), reports an oversize frame once at its closing delimiter, and returns rejected frames with their request id when at least the header arrived, so the pedal can name it in the error response. Control messages carry JSON payloads; update chunks carry `offset u32 + bytes`. Message groups:
- `info`
- `settings.get` / `settings.put`
- `controls.describe`
- `presets.list` / `presets.get` / `presets.save` / `presets.select` / `presets.delete`
- `update.*`
- `log.get`
- `reboot`

During development the USB IDs are the pid.codes test VID/PID (`0x1209:0x0001`), build-time constants in `framework/usb/cdc_gadget.h` (`kUsbVendorId`, `kUsbProductId`). They are not in `Config.mk`: circle-stdlib's configure regenerates that file, and Circle's gadget takes the IDs as constructor arguments anyway. A pedal that ships needs its own PID.

**Device identification.** Every pedal build carries a 64-bit device ID, `0xmmmmmmmmdddddddd`: the upper 32 bits are the vendor, the lower 32 bits the device type. It comes from the effect's `kDeviceId` (D8), so one framework build can serve many pedal types and the app tells them apart without parsing names. When the host opens the port (the CDC `SET_CONTROL_LINE_STATE` request with DTR set), the pedal sends an unsolicited `hello` frame with request id 0, which is reserved for unsolicited messages: `{"device_id": "0x0000000000000001", "protocol": 1}`. The `info` response repeats the device ID, so an app that missed `hello` still gets it. The ID travels as a 16-digit hex string because JSON numbers above 2^53 lose precision in JavaScript and other double-based parsers.

- *Alternative: use the USB VID/PID as the identity.* The VID/PID identifies the USB function, and during development every pedal shares the pid.codes test IDs, so the app could not tell pedal types apart. Rejected; the device ID is independent of USB.
- *Alternative: send the ID only in the `info` response.* The app would have to probe every serial port with a request. With `hello`, it identifies a pedal by listening. Both are kept.

- *Alternative: USB mass-storage gadget exposing partition 4.* The host and the firmware would both mount FAT, which corrupts it, and it would not carry updates safely. Rejected.
- *Alternative: MIDI SysEx.* Slow and limited to 7-bit data. Rejected for the template; it can be added later on its own.

Implemented (task group 18):
- **Split.** Message types, the request JSON, the dispatcher and the transmit queue are in `core/` (`link.h`, host-tested); the framework moves bytes (`framework/usb/`) and implements `pedal::ILinkHost` in the kernel. Everything runs in core 0's main loop; the USB interrupt only fills Circle's queues and records DTR.
- **Message types.** `hello` 0x01; `info` 0x10; `settings.get` 0x20, `settings.put` 0x21; `controls.describe` 0x30; `presets.list` 0x40, `presets.get` 0x41, `presets.save` 0x42, `presets.select` 0x43, `presets.delete` 0x44 (task group 19, D14); `update.begin` 0x50, `update.chunk` 0x51, `update.commit` 0x52, `update.abort` 0x53, `update.status` 0x54 (task group 20, D5); `log.get` 0x60; `reboot` 0x70. Type 0x00 is the error response to a frame whose type could not be read.
- **Flags.** Bit 0 Response, bit 1 Error. A request has no flags and a request id above 0, otherwise it gets a `malformed` error. Every request gets one response with its type and id.
- **Errors.** `{"error": code, "message": text[, "location": {"section", "offset", "line", "column", "reason"}]}` with codes `unsupported`, `malformed` (unreadable frame or request), `invalid` (a settings body that does not read, with its location), `too_large` (frame or response beyond 8184 bytes, or a settings document beyond 64 KiB), `failed` (the pedal could not carry it out), `not_found` (an unknown preset id), `conflict` (an update request that does not fit the session state). An update error also carries `reason` (the core's `UpdateError`: `already_active`, `reboot_pending`, `trial_pending`, `invalid_size`, `no_session`, `unexpected_offset`, `past_end`, `incomplete`, `storage`, `verify_failed`, `unavailable`). While the session continues (`already_active`, `unexpected_offset`, `past_end`, `incomplete`) it also carries `next_offset`, where the host resumes. A location's line and column count within its section: `settings` is the whole request body, `effect` the effect object, `request` a request body other than settings. `reason` is Glaze's error name.
- **JSON.** Link envelopes use snake_case keys (`device_id`, `framework_version`, `settings_schema`, `default_value`); the settings sections keep the stored document's keys (D10). Link replies are written with control characters escaped (`kEscapingWrite`), because log bytes are not the pedal's own text.
- **`info`.** `device_id`, `framework_version` (`kFrameworkVersion`), `protocol` (`kLinkProtocolVersion`, 1), `effect` (`name`, `version`: the effect's optional `kName` and `kVersion`, defaults `effect` and `0.0.0`), `active_slot` (`A` or `B` from the boot state; omitted without a card), `settings_schema`.
- **Settings.** `settings.get` returns `{"framework", "effect"}` of the live document; presets, `activePreset` and `modified` belong to `presets.*` and are left out. `settings.put` takes the same shape and ignores other keys. It reads the body tolerantly (missing keys take the defaults), checks the effect section with `EffectBase::NormalizeSettings` (deserialized into the effect's type, defaults filled in, `schema` stamped), and clamps the control values to their declarations rather than rejecting them. Only then does it apply: the effect first (from the next block), then `framework.bypass.powerOn`, the controls and the effect section into the live document (marked modified when a preset is active), saved by the coalescing writer; the controls take the values with `ControlInputs::Restore` (toggles and encoders at once, potentiometers through the pickup rule, level switches keep their contact). A refused body changes nothing.
- **`controls.describe`.** `{"controls": [{"id", "name", "type", "mode" (switches: toggle or level), "min", "max", "step", "default_value", "value"}]}` in declaration order.
- **`log.get`.** Request `{"file": "current" | "previous", "offset": n}`; response `{"file", "offset", "size", "data"}` with up to `kLogChunkSize` (1 KiB) raw bytes from the offset, so even fully escaped data stays within one frame. A download starting at offset 0 of the current file flushes the RAM log first. A missing file reads as size 0. FatFs runs without file locking, so the log writer's open file can be read.
- **`reboot`.** Replies `{}`, then the main loop waits until the transmit queue is empty plus 50 ms for the last transfer (at most 500 ms when no host reads), and leaves through the usual exit path: fade to bypass, settings and log flushed.
- **DTR** (task 18.5). Circle's `CUSBCDCGadget` does not report it: `SET_CONTROL_LINE_STATE` reaches `CDWUSBGadget::OnClassOrVendorRequest` in the status phase and is dropped, and `GET_LINE_CODING` is stalled. `CPedalCdcGadget` overrides that hook: it counts rising DTR edges in an atomic, stores and echoes the line coding, and drops DTR on a bus reset (`OnNegotiatedSpeed`). It also sets the USB strings: manufacturer `PedalTemplate`, product the effect's name.
- **Port open.** Each rising DTR edge resets the decoder, drops queued frames and sends `hello`. Bytes Circle had already queued (a stale reply, an earlier hello) still arrive first, so the host skips frames until it sees `hello`.
- **Plug and play.** Circle creates the serial device when the host configures the gadget. This Circle version never reports a suspend through `UpdatePlugAndPlay`, and a second configuration would make `CUSBCDCGadget` create a second device (an assertion, since asserts are on). `CUsbLink` therefore polls `UpdatePlugAndPlay` only until the device exists and keeps it; a re-plug or host reboot reuses it, the bus reset re-arms the endpoints at interrupt level.
- **Back pressure and memory.** A frame is dispatched only while the transmit queue (two frames of the largest size) has room for a reply; until then received bytes wait in Circle's 8 KiB queue. The decoder and the queue (about 33 KiB) are static, since `CKernel` lives on the stack. A full Circle transmit queue (no host reading) stalls only the link.
- **Update requests** (task group 20). `update.begin` takes `{"size", "sha256" (64 hex digits), "version" ("major.minor.patch")}` and answers `{"slot", "max_chunk"}`. `update.chunk` is binary: offset u32 LE, then up to `max_chunk` (8180) image bytes, answered with `{"next_offset"}`. `update.commit` answers `{"slot", "size", "crc32" ("0x..."), "version", "reboot": true}`, and the pedal then reboots by itself once the reply is out. `update.abort` answers `{}`. `update.status` answers `{"active_slot", "previous_slot", "trial_pending", "attempts_left" (on trial), "last_result", "slots": {"A"|"B": {"size", "crc32", "version"}}, "session": {"slot", "received", "size"} (while one runs)}`, without the boot-state keys when there is no valid record.
- **Bench tool** (task 18.12). `tools/pedal_link.py` (pyserial): `info`, `settings-get`, `settings-put`, `controls`, `log`, `reboot`, `raw <type> [json]`, `-v` traces frames, `--self-test` checks the framing offline. Its framing was cross-checked against `EncodeFrame` and `FrameDecoder`.

### D12. True bypass control

- **Relay drive.** The effect's declared relay GPIO, checked at build time to be in BCM 9–27 (pull-down at reset), drives an NPN transistor or logic MOSFET, with a 100 kΩ pull-down on the base or gate, and a flyback diode across a 5 V non-latching relay coil (TQ2-5V or G6K-2F-Y 5 V).
- **Footswitch.** Its GPIO uses a pull-up and is debounced at 20 ms.
- **Switching sequence.**
  - Engage: DA7212 output stays muted, the relay is energized, the framework waits the relay operate time plus 5 ms, then ramps the output up over 5 ms.
  - Bypass: the output ramps down over 5 ms, then the relay is de-energized.
- **Watchdog.** Core 0 restarts a 2 s watchdog only if core 1's block counter advanced since the last check. A hang therefore drops the relay to bypass within about 2 s.

Implemented (task group 17):
- **Split.** The sequencing is `pedal::BypassController` (`core/include/pedal/bypass.h`, host-tested). It keeps the target (what the player chose) apart from what is allowed, and drives an `IBypassOutputs`: relay GPIO, DA7212 mute, output fade. The kernel implements that interface and calls `Poll` from the main loop, so no sequence blocks: a phase ends at a deadline (`Bypassed`, `Settling`, `RampingUp`, `Engaged`, `RampingDown`). A press mid-sequence reverses it from where it is: during the relay settle the relay drops at once (nothing was audible), during a fade the fade turns around and the relay does not move.
- **Fade in software.** `pedal::RampedOutput` (`core/include/pedal/output_ramp.h`) wraps the effect on core 1 and scales its output linearly between silence and unity over `kOutputRampTime` (5 ms, 240 frames at 48 kHz); core 0 sets the direction through an atomic. The DA7212's own ramped mute has a length set by its gain-ramp rate, which is provisional until `hardware-tests`; the digital fade has an exact length, so the bypass sequence can wait for it. The codec is muted or unmuted only while the digital output is silent. The audio start no longer unmutes the codec: it stays muted until the bypass sequence engages.
- **Timing.** Engage: relay on with the codec muted and the output silent; after `kRelayOperateTime` (4 ms, the TQ2-5V maximum; the G6K-2F-Y needs 3 ms) plus `kRelaySettleMargin` (5 ms) unmute and fade in. Bypass: fade out, wait the fade plus `kOutputLatency` (one block until core 1 picks up the new direction, plus the write queue: 4 ms at 64 frames and 48 kHz), then mute and drop the relay. The main loop runs about every millisecond (the controls timer wakes it); an SD write that stalls it only lengthens a wait, never shortens one.
- **Blocking** (task 17.5). Engaging is blocked without the audio path, after a failed codec mute (the relay drops anyway, bypass being the safe side, and the fault is sticky), and during an update (`BeginUpdate`/`EndUpdate`, called by the update session of task groups 19 and 20). A block keeps the target, so the end of an update returns to the state before it. A footswitch press while blocked is ignored and logged.
- **Audio stall.** Beyond the watchdog, the kernel counts the audio path only while core 1's block counter advances (`pedal::AudioActivity`, `kAudioStallTime` 20 ms). A stall while engaged drops the relay within about 30 ms instead of the watchdog's 2 s, and a stream that never delivers a block (no I2S clock) never engages.
- **Footswitch** (`core/include/pedal/footswitch.h`). Sampled in the controls' 1 kHz interrupt and debounced at 20 ms; a press counts when the closed contact is accepted, so the pedal switches on the way down. Held at power-on, it counts only after a release. The interrupt counts presses in an atomic; the main loop takes them and toggles once per press.
- **Power-on state** (task 17.6). The bypass-restore step sets the target from `framework.bypass` (`PowerOnEngaged`: `last` uses the saved `engaged`, default `last`); the main loop engages once core 1 delivers blocks. Under `last` each accepted toggle writes `framework.bypass.engaged` into the live settings and the coalescing writer saves it; the other modes never write it (`SavesBypassToggles`), and neither does the forced bypass before a reboot.
- **Status LED** (task 17.7, `core/include/pedal/status_indication.h`). Off in bypass, on while engaged or engaging; two 100 ms flashes per second for an audio fault (codec, I2S or effect failed, codec mute failed, core 1 stalled); even 4 Hz blinking during an update. An update outranks a fault, a fault the bypass state. The LED is configured after startup, also in the degraded path.
- **Reboot.** Before a reboot the framework requested, the main loop fades to bypass and drops the relay (bounded at 100 ms) instead of relying on the reset.
- **Relay driver** (`framework/io/relay.h`): `Configure` (output, low), `SetEnergized`, `Energized`.

### D13. Display

The display service wraps a Circle addon display driver selected at build time and exposes a `Canvas` (an RGB565 or 1-bit framebuffer plus primitives). Rendering runs on core 2 at the rate the effect asks for, at most 30 fps. Access to the I2C bus shared with the DA7212 is serialized through one bus mutex on cores 0 and 2; core 1 never uses I2C. The framework can take over the canvas for its own status screens.

Implemented (task group 21):
- **Declaration.** `pedal::DisplayConfig` (`hardware.h`) gains `model` (`DisplayModel::Ssd1306`), `width` and `height`; the default is an SSD1306 of 128x64 at I2C address 0x3C. `DisplayDriverAvailable` lists what the framework drives: an SSD1306 on I2C at 128x64 or 128x32. The registration fails the build for anything else ("the framework has no driver for this display"); `ValidateHardware` still checks the pins of SPI displays, for drivers to come.
- **Canvas** (`core/include/pedal/canvas.h`, host-tested). `Canvas` has `Dimensions`, `Format`, `Clear`, `SetPixel`, `Pixel`, and non-virtual `Line` (Bresenham), `FrameRect`, `FillRect` and `Text`, with a built-in 5x7 font in 6x8 cells (printable ASCII, anything else as `?`). Everything clips. `MonoCanvas` stores 1 bit per pixel, row-major, MSB first, which is the layout Circle's `CDisplay::SetArea` takes. `Rgb565Canvas` stores one `std::uint16_t` per pixel. Both draw into a buffer their owner passes in; too small a buffer gives a 0x0 canvas. Colors are RGB565 (`Rgb`, `kBlack`, `kWhite`); on a 1-bit canvas any color but black lights the pixel.
- **Effect hook.** `Render(Canvas&, const ControlValues&)` runs on core 2, and only after `Init` succeeded (`RenderFrame` skips it before the start). It may read the control values and whatever the effect shares through atomics, but not `LiveSettings`, which belong to core 1. The canvas keeps its pixels between frames.
- **I2C bus lock** (`framework/io/i2c_bus.h`). `CI2CBus` owns the `CI2CMaster` plus a task-level spin lock. `CGuard` holds it for one transaction: a DA7212 register write, a register read (address write plus read), or one display band. Only cores 0 and 2 use it. With an I2C display the bus runs in fast mode (400 kHz; the DA7212 takes up to 1 MHz), so a band takes about 3.5 ms. That is the longest codec control waits.
- **Display service** (`framework/display/`). `IDisplayService` has `Start`, `ShowEffect` and `ShowStatus`. The SSD1306 implementation wraps Circle's `CSSD1306Display`. `Start`, at the display startup step before the effect's `Init`, initializes and clears the display under the bus lock, then starts the render loop on core 2. If the display does not respond, `Start` returns false: the kernel logs it, the step fails without halting, and the pedal runs without a display.
- **Render loop** (`CPedalCores::StartRender`, `IRenderLoop`). Core 2 waits for its frame with `FramePacer` (`display_frame.h`: the effect's `maxFps`, clamped to 1 to 30, with no catch-up burst after a late frame). It then draws either the status screen or the effect's frame into a 128x64 `MonoCanvas`. It pushes only the 8-row bands (SSD1306 pages) that differ from what the display shows (`ChangedBands`), one band per hold of the bus lock. Core 1 never takes part, so a slow push cannot drop an audio block.
- **Status screens** (`display_status.h`, host-tested). Each main-loop pass, core 0 derives a `DisplayStatus` from the status LED's indication and the update session's progress (`SelectDisplayStatus`). It hands the status to core 2 through a triple buffer, and only when it changed. "Updating" shows a progress bar and percentage while the size is known. "Audio fault / Bypassed" appears when the audio path failed. Otherwise the effect's frame is shown; the canvas is cleared once when a status screen ends.
- **Linked only when declared** (task 21.7). `EffectRegistration::createDisplay` points at `pedal::CreateDisplayService` only when the effect declares a display. The display service and Circle's SSD1306 driver are built into `libpedaldisplay.a`. The kernel reaches the service only through that pointer and the interface's virtual functions, so the linker takes the archive into `app.bin` only for such an effect. Every build still compiles the library, so it keeps building. The passthrough app contains no display symbol; an SSD1306 effect adds about 7 KB. The compile-fail cases `display_needs_service` (a declared display needs the library) and `display_without_driver` check both rules.
- **Not verified on hardware.** Fast-mode I2C with the DA7212 and the SSD1306 push timing belong to the change `hardware-tests`.

### D14. Presets

A preset is a named snapshot of the effect settings plus the control values. It lives in the same settings document (D10), so presets get the same double-file crash safety for free.

- **Selection.** Presets are selected and edited from the companion app only, never on the pedal. Selecting one copies it into the live state, which reaches the effect through the triple buffer at a block boundary. The framework then records `activePreset` and clears `modified`.
- **Live changes.** Any later control or settings change alters only the live state and sets `modified`. The stored preset changes only on an explicit `presets.save`.
- **Limits.** At most 32 presets by default (a build-time setting), and each document is capped at 64 KiB. Saves that would exceed a limit are rejected before anything is written.
- **Migration.** Each preset's `effect` section carries its own `schema`. On load, every preset whose schema is older runs through the effect's `Migrate` hook, the same as the live section.
- *Alternative: one file per preset.* Rejected: crash safety would have to be handled per file, and list and rename operations would turn into directory operations on FAT.

Implemented (task group 19):
- **Service.** `core/include/pedal/presets.h` (host-tested) works on the settings payload; the kernel calls it through `pedal::ILinkHost` and saves through the coalescing writer. Persistence and the power-on restore of `activePreset`, `modified` and the live state come with the settings document (D10); migration of preset effect sections with the effect setup (D8).
- **Select** (`presets.select {"id"}`). Two steps: `PreparePresetSelection` copies the preset's controls (clamped to the current declarations, defaults added) and effect section without touching the payload; the kernel hands the effect section to the effect (triple buffer, next block) and only then commits: live controls and effect, `activePreset`, `modified` false. The controls take the values through `ControlInputs::Restore`, so potentiometers hold the preset's value until the knob moves (task 19.4). If the effect refuses the section, nothing changes.
- **Modified.** Set by any later control move (`RecordControlChanges`) or `settings.put`; bypass toggles do not count, they are not part of a preset. Saving the active preset recomputes it (live controls and effect section equal to the saved preset), so "save the live state over the active preset" clears it.
- **Save** (`presets.save {"id", "name"[, "settings"]}`). With `settings` (the shape of `settings.get`; only `framework.controls` and `effect` are used) the body is validated like `settings.put`: effect section normalized, controls clamped, errors with their location. Without it the preset takes the live state. An existing id is replaced, a new one appended; it does not change `activePreset`. Checks before anything changes: name of 1 to `kMaxPresetNameLength` (64) bytes, at most `kMaxPresets` (32), and the whole document within 64 KiB, measured with the longest generation counter, so a later save cannot push it over. The kernel stores on a copy and commits only when accepted.
- **Delete** (`presets.delete {"id"}`). Deleting the active preset keeps the live state and clears `activePreset` and `modified`.
- **List and get.** `presets.list` returns `{"presets": [{"id", "name", "active", "modified"}]}` (modified only on the active one); `presets.get {"id"}` the stored preset `{"id", "name", "controls", "effect"}`. Errors: a missing `id` is `invalid`, an unknown one `not_found`, a full list or a bad name `invalid`, a document beyond 64 KiB `too_large`.
- **Bench tool.** `tools/pedal_link.py <port> presets list | get <id> | save <id> <name> [--file settings.json] | select <id> | delete <id>`.

## Trade-offs

- **Compile-time pins vs. runtime pin configuration.** Changing a pin means rebuilding the firmware. In return, conflicts are caught by the compiler instead of on stage, and the relay pin is known before any effect code runs. The hardware of a given pedal is fixed, so a runtime setting would add risk without benefit.
- **No status LED in the bootloader.** When no slot verifies, the pedal looks dead (but passes signal in bypass). Diagnosis needs the UART. That is accepted, because the bootloader stays independent of effect-specific pins.
- **Presets inside the settings document.** Every save rewrites the whole document, up to 64 KiB. At most one write per 2 s, so the wear is negligible and the logic stays simple.

- **Bootloader stage vs. boot time.** The extra stage reads and checks up to `KERNEL_MAX_SIZE` (4 MiB), which adds a fraction of a second to boot. That buys power-loss-safe slot switching without ever rewriting `config.txt`.
- **CRC32 at boot, SHA-256 at update.** CRC32 is fast enough to run on every boot and catches storage corruption. SHA-256 is used once per update, for end-to-end integrity. Neither proves authenticity (see Security considerations).
- **Trial boot writes partition 1 after an update (approved).** This is extra wear and extra write windows on partition 1. They are limited to the trial period and to the boot-state sectors, and they buy automatic rollback from firmware that hangs.
- **circle-stdlib vs. plain Circle.** It brings a larger image and a heavier toolchain setup, but it is required by Glaze and makes `std::` containers available for non-audio code.
- **Audio on a separate core with queues.** The queues add about one block of latency (about 1.3 ms at 64 frames) in exchange for isolation from USB and SD activity.
- **Two settings files vs. one.** Partition 4 holds twice the settings bytes, but a save stays crash-safe without atomic rename.
- **Gadget-only USB.** The USB port cannot host devices (for example a USB MIDI controller). That is accepted for the template.

## Security considerations

- **Physical access is trust.** Anyone with a USB cable can read and replace settings and firmware. There is no authentication, which is consistent with the Non-goals. The update interface is designed so that Ed25519 signature checking can be added at `update.commit`, and optionally in the bootloader, without changing the protocol shape: a signature field is reserved in `update.begin`.
- **Input hardening.**
  - Frames are length-limited (8 KiB) and CRC-checked.
  - JSON parsing runs only on core 0 with a size cap (64 KiB per settings document). Preset payloads go through the same validation as settings writes, and the preset count is capped.
  - Out-of-range values are clamped.
  - Update offsets and sizes are checked against `KERNEL_MAX_SIZE` before any write.
  - The frame decoder and settings parser get fuzz tests on the host (libFuzzer) as a stretch goal.
- **Write policy as defense in depth.** A bug in any USB command handler cannot write the active slot or files on partition 1, because the policy rejects it centrally.
- **No secrets on the device.** Logs hold no host data beyond command types and results.
- **USB IDs.** Using someone else's VID/PID is a compliance problem, not a technical one. The template ships with test IDs and documents the need for a real allocation.
- **Electrical safety for the player.** Unpowered or reset means bypass, so a firmware fault cannot mute a live signal for longer than the watchdog timeout.

## Risks / Trade-offs

- [No Circle DA7212 driver; clock setup unknown] → Spike task first: bring up the DA7212 with passthrough and a test tone before building other features on it, and record the register sequence and clock roles.
- [`app.bin` grows past the 4 MiB limit with circle-stdlib and Glaze] → Check the size in the build (fail above the limit). `KERNEL_MAX_SIZE` can be raised in whole MiB (Circle needs a multiple of 16 KiB), but the bootloader's load buffer and the update size check must use the same value, so it is defined once in a shared header.
- [SD card corrupts data on power loss beyond the sector being written] → Copies 4 MiB apart, partitions 4 MiB-aligned, and documentation recommending industrial or power-loss-protected cards. A power-cut test jig and a 50-run campaign per write path are part of the change `hardware-tests`.
- [Bootloader and app need different Circle builds] → `EnableChainBoot` refuses multi-core, and `ARM_ALLOW_MULTI_CORE` is a compile-time setting of the shared Circle library, but the app uses cores 1 and 2. Resolved with two circle-stdlib trees: `make circle-stdlib-boot` copies the submodule's tracked files to `build/circle-stdlib-boot` and configures that copy single-core, with the same compiler and `KERNEL_MAX_SIZE`. `external/circle-stdlib` remains the app's tree; the app build enables multi-core there with configure `-o ARM_ALLOW_MULTI_CORE`. The copy is made again when the submodule revision changes. It costs a second circle-stdlib build of a few minutes, and `make clean` keeps it. `bootloader/kernel.cpp` fails to compile if multi-core is ever enabled in its tree.
- [Watchdog keeps running across the chainload, so a slow app startup trips it] → Trial timeout is 15 s (the hardware maximum). The framework services the watchdog early in startup. Startup time is measured in tests.
- [Rolled-back firmware meets settings written by newer firmware] → Tolerant parsing (unknown keys ignored, missing keys default) and no saves under a new schema version while a trial is pending.
- [License mix] → The template's own sources are Apache-2.0. Circle and circle-stdlib are GPL-3.0 and Glaze is MIT. Apache-2.0 code may be combined into a GPL-3.0 work, but not the reverse, so a distributed firmware binary (bootloader or `app.bin`) is a combined work under GPL-3.0, and its corresponding source must be offered. A `NOTICE` file and a licensing section in the README explain this to effect authors. Code is never copied from GPL-2.0-only sources such as the Linux `da7213` driver (which also serves the DA7212); register values come from the datasheet.
- [Relay contact bounce or coil current affects the 5 V rail or audio] → Hardware note: flyback diode, local decoupling, coil supply from 5 V and not 3.3 V. Click suppression covers the digital side only; mechanical relay clicks on the analog path are inherent to true bypass.
- [Pin conflicts with Codec Zero onboard parts] → Reserved-pin table derived from the Codec Zero schematic and enforced at compile time by the `kHardware` validator.
- [Potentiometer noise from SPI traffic or the 3.3 V rail] → Filtering plus hysteresis in software. Hardware notes: a separate filtered reference for the MCP3008, and pot wiring kept away from the audio path.
- [A preset select makes a pot value differ from the knob position] → Pickup rule (D8): the stored value holds until the knob is moved.

## Migration Plan

There is no existing firmware, so nothing needs migrating. Rollout order:

1. Toolchain and build skeleton.
2. DA7212 spike.
3. Core logic with tests.
4. Bootloader.
5. Framework.
6. USB and update.
7. Power-loss test campaign and the other system tests on hardware (change `hardware-tests`).

**Field rollback:** automatic through trial boots. Manual rollback: reflash the card image.

**Settings format:** carries `format` and the effect `schema` from day one, so future migrations have a hook.

## Resolved Decisions

1. **Trial-boot writes to partition 1:** allowed. The trial period counts as part of the update (D3–D5).
2. **Rotary controls:** both encoders and potentiometers. Potentiometers go through an MCP3008 on SPI0 (D8).
3. **Per-song adjustments:** named presets, managed and selected from the companion app (D14).
4. **Partition 4 size:** fixed at 256 MiB (D2).
5. **Pins:** declared by each effect as a compile-time constant and validated at build time. The bootloader touches no GPIO (D4, D8).
6. **Input level:** an external input buffer is part of the hardware; the firmware assumes line level (Context).

## Open Questions

1. **Default pin assignment for the passthrough effect.** Proposed in `docs/dev/codec-zero.md` from the pins the Codec Zero leaves free (relay GPIO 17, footswitch GPIO 5, status LED GPIO 22, MCP3008 on SPI0 with chip select CE0 = GPIO 8); awaiting confirmation.
2. **Preset extras in the app protocol.** Reordering, import and export of presets are not specified. Add them later if the companion app needs them.
