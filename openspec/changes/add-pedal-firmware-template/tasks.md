## 1. Repository and toolchain

- [x] 1.1 `git init` and `.gitignore`
- [x] 1.2 Add the Apache-2.0 `LICENSE` and a `NOTICE` listing third-party licenses (Circle and circle-stdlib GPL-3.0, Glaze MIT)
- [x] 1.3 Create the directory skeleton from design D1 (`bootloader/`, `framework/`, `core/`, `effects/passthrough/`, `tests/`, `tools/mkimage/`, `external/`)
- [x] 1.4 Add circle-stdlib as a submodule under `external/` and pin a release tag
- [x] 1.5 Add Glaze as a submodule under `external/` and pin a release tag
- [x] 1.6 Create `tools/toolchain.lock` with the pinned `raspberrypi/firmware` release tag, the four boot file names and their SHA-256 checksums
- [x] 1.7 Write `tools/setup-toolchain.sh` that downloads each firmware file from the pinned tag's `boot/` folder into `$PEDAL_TOOLCHAIN/rpi-firmware/<tag>/` (default `toolchain/`) and verifies its SHA-256
- [x] 1.8 Extend `setup-toolchain.sh` to download the pinned Arm GNU AArch64 GCC 15.2.Rel1 archive (aarch64-none-elf, matching the host OS and CPU) into `$PEDAL_TOOLCHAIN/gcc-aarch64/`, verify it and unpack it; make reruns a no-op
- [x] 1.9 Document `setup-toolchain.sh` and `PEDAL_TOOLCHAIN` in `README.md`
- [x] 1.10 Configure circle-stdlib for `RASPPI=3`, AArch64, and verify it builds one of its samples
- [x] 1.11 Create a top-level `Makefile` with empty `bootloader`, `app`, `image`, `test` and `clean` targets
- [x] 1.12 Create `tests/CMakeLists.txt` with doctest and a trivial passing test; wire it to `make test`
- [x] 1.13 Add coverage build (`make coverage`) using gcov/llvm-cov over `core/` with an 80% line threshold
- [x] 1.14 Add a shared header `core/include/pedal/limits.h` defining `KERNEL_MAX_SIZE`, sector numbers of the boot-state copies and partition indices

## 2. DA7212 bring-up spike

Running the spike on hardware (clock lock at 48 kHz, passthrough, test tone, recorded results) is tracked in the change `hardware-tests`.

- [x] 2.1 Collect the DA7212 datasheet register map and the Codec Zero pin usage (I2C, I2S, onboard button and LEDs) into `docs/dev/codec-zero.md`
- [x] 2.2 Write a minimal Circle test app that probes I2C address 0x1A and identifies the DA7212 by its register defaults after a soft reset (the chip has no ID register)
- [x] 2.3 Add the power-up and digital audio interface register sequence to the test app
- [x] 2.4 Add both clock roles to the test app, selected in `cmdline.txt`: the codec as I2S master with its PLL on the onboard MCLK, and the Pi as master with the codec PLL in sample-rate-matching mode
- [x] 2.5 Add the routing AUX in → ADC → DAC → AUX out to the test app
- [x] 2.6 Start Circle's I2S device without controller auto-probe and add a 1 kHz test tone
- [x] 2.7 Pick the passthrough effect's default pin assignment (relay in GPIO 9–27, footswitch, status LED, MCP3008 chip select) from pins free on the Codec Zero and record it

## 3. Core: checksums

- [x] 3.1 Write tests for CRC32 (IEEE) against known vectors
- [x] 3.2 Implement freestanding CRC32 in `core/` (incremental API: init, update, final)
- [x] 3.3 Write tests for SHA-256 against NIST vectors, including incremental updates
- [x] 3.4 Implement SHA-256 in `core/` with an incremental API

## 4. Core: boot-state codec and selection

- [x] 4.1 Write tests for encoding and decoding the 64-byte boot-state record (round-trip, little-endian layout)
- [x] 4.2 Implement the boot-state record struct, encoder and decoder with magic, format and CRC checks
- [x] 4.3 Write tests for corrupted records (bad magic, bad format, single flipped bit) being rejected
- [x] 4.4 Write tests for copy selection: both valid, one torn, both invalid, sequence wrap-around
- [x] 4.5 Implement copy selection with serial-number comparison
- [x] 4.6 Write tests for "which copy to write next" (always the stale one)
- [x] 4.7 Implement the next-write-target function
- [x] 4.8 Write tests for the boot decision: confirmed, trial with attempts, trial exhausted → rollback record, missing state → A then B
- [x] 4.9 Implement the boot decision function returning slot order and an optional record to write
- [x] 4.10 Write tests for building the "update switch" record and the "trial confirmed" record
- [x] 4.11 Implement both record builders

## 5. Core: write policy

- [x] 5.1 Write tests for `Normal` mode: partition 4 allowed, partitions 1–3 rejected
- [x] 5.2 Write tests for `Update(inactive)` mode: inactive slot and boot-state sectors allowed, active slot and other partition 1 sectors rejected
- [x] 5.3 Implement `WritePolicy` with mode switching and range checks
- [x] 5.4 Add `Trial` mode (partition 4 and boot-state sectors, no slot) with tests

## 6. Core: USB framing

- [x] 6.1 Write tests for COBS encode and decode, including empty, 254-byte and 255-byte runs
- [x] 6.2 Implement COBS encoder and decoder
- [x] 6.3 Write tests for the frame codec: header fields, CRC32 check, oversize rejection
- [x] 6.4 Implement the frame codec (type, flags, request id, payload, CRC32)
- [x] 6.5 Write tests for a streaming decoder that resynchronizes after garbage bytes
- [x] 6.6 Implement the streaming frame decoder with a fixed-size buffer
- [x] 6.7 Write tests for `DeviceId`: 64-bit value from vendor and device type, and formatting as `0x` plus 16 hex digits
- [x] 6.8 Implement `DeviceId` in `core/` (constexpr, allocation-free formatting into a fixed buffer)

## 7. Core: settings envelope

- [x] 7.1 Write a Glaze smoke test on the host: reflect a struct, read with `error_on_unknown_keys = false`, check missing keys keep defaults
- [x] 7.2 Write a test that captures `payload` as raw JSON and recomputes its CRC32
- [x] 7.3 Define the framework settings struct (bypass power-on mode, engaged state, control values map)
- [x] 7.4 Write tests for envelope serialization: format, generation, CRC, payload
- [x] 7.5 Implement envelope writer (serialize payload, CRC it, wrap it)
- [x] 7.6 Write tests for envelope reader: valid, CRC mismatch, unsupported format, truncated file
- [x] 7.7 Implement envelope reader returning framework settings and raw effect JSON
- [x] 7.8 Write tests for choosing between two documents by generation and validity
- [x] 7.9 Implement document selection and next-file choice
- [x] 7.10 Write tests for out-of-range control values being clamped and reported
- [x] 7.11 Implement clamping against control declarations
- [x] 7.12 Define the preset struct (id, name, control values, effect settings with schema) and add `presets`, `activePreset`, `modified` to the payload
- [x] 7.13 Write tests for preset round-trip inside the envelope
- [x] 7.14 Write tests for the preset count limit (default 32) and the 64 KiB document cap
- [x] 7.15 Implement preset limits as a pre-save check that leaves the document unchanged on rejection
- [x] 7.16 Write tests that each preset with an older schema runs through the migration hook on load
- [x] 7.17 Implement per-preset migration on load

## 8. Core: update state machine

- [x] 8.1 Write tests for begin: accepted, too large, already active
- [x] 8.2 Write tests for chunk handling: in-order, out-of-order (reports expected offset), past end
- [x] 8.3 Write tests for commit: SHA match → switch, mismatch → failed, commit before all bytes → error
- [x] 8.4 Write tests for abort and 30 s inactivity timeout
- [x] 8.5 Implement the update state machine against abstract `ISlotWriter` and `IBootStateStore` interfaces

## 9. Core: input decoding

- [x] 9.1 Write tests for the debouncer (bounce under 10 ms → one transition)
- [x] 9.2 Implement the time-based debouncer
- [x] 9.3 Write tests for the quadrature decoder (both directions, invalid transitions ignored)
- [x] 9.4 Implement the quadrature decoder with range and step clamping
- [x] 9.5 Write tests for the potentiometer filter: ±2 LSB jitter gives a stable value, full sweep maps to min..max
- [x] 9.6 Implement moving-average filter, hysteresis and range mapping for potentiometers
- [x] 9.7 Write tests for the pickup rule: stored value holds until the knob leaves the hysteresis band
- [x] 9.8 Implement the pickup rule

## 10. Bootloader

- [x] 10.1 Create the bootloader Circle app skeleton (single core, no `ARM_ALLOW_MULTI_CORE`) that builds `kernel8.img`
- [x] 10.2 Set up UART diagnostics and make sure the bootloader configures no other GPIO
- [x] 10.3 Read the two boot-state sectors from partition 1 through the EMMC device
- [x] 10.4 Call the core boot decision and write a record when it requests one (stale copy only)
- [x] 10.5 Configure FatFs to mount partitions 2 and 3 read-only
- [x] 10.6 Load `app.bin` into a heap buffer and enforce `KERNEL_MAX_SIZE`
- [x] 10.7 Verify size and CRC32 against the record; fall through to the next slot on mismatch
- [x] 10.8 Start the 15 s watchdog when booting a trial slot
- [x] 10.9 Chainload with `EnableChainBoot` and return so Circle performs the jump
- [x] 10.10 Implement the halt state when no slot verifies (UART report only, GPIOs untouched)
- [x] 10.11 Log bootloader decisions to the UART for bench debugging

## 11. SD card image tooling

- [x] 11.1 Write `tools/mkimage` script that creates an image with an MBR and four 4 MiB-aligned FAT32 partitions sized 64, 64, 64 and 256 MiB
- [x] 11.2 Format partition 1 with 16384 reserved sectors and copy `config.txt` and bootloader `kernel8.img`
- [x] 11.3 Copy the firmware files from `$PEDAL_TOOLCHAIN/rpi-firmware/<tag>/` (tag from `tools/toolchain.lock`) after checking each SHA-256; fail with a hint to run the setup script if missing or altered
- [x] 11.4 Write `config.txt` with `arm_64bit=1` and `kernel=kernel8.img` for `[pi02]`
- [x] 11.5 Copy `app.bin` into partitions 2 and 3
- [x] 11.6 Add a small host tool that writes an initial boot-state record (slot A active, both CRCs) into both copies
- [x] 11.7 Write a default settings file into partition 4
- [x] 11.8 Add a host check that verifies the image layout (offsets, FS types, reserved sectors untouched by files)
- [x] 11.9 Hook the tooling into `make image`

## 12. Framework: startup skeleton

- [x] 12.1 Create the app Circle kernel skeleton with multi-core support that builds `app.bin`
- [x] 12.2 Drive the relay GPIO from the registered effect's `kHardware` low as the first action after Circle core init, before constructing the effect
- [x] 12.3 Implement the RAM log buffer that later flushes to partition 4
- [x] 12.4 Implement watchdog service on core 0 gated by core 1's block counter (2 s timeout)
- [x] 12.5 Implement the startup sequence from design D6 as an ordered list of steps with per-step error handling
- [x] 12.6 Implement the "degraded" path: codec failure keeps bypass but still starts USB
- [x] 12.7 Add a build-time size check that fails when `app.bin` exceeds `KERNEL_MAX_SIZE`

## 13. Framework: storage

- [x] 13.1 Map FatFs volumes to partitions 1–4 of the EMMC device
- [x] 13.2 Route all EMMC writes through `WritePolicy` and log rejected writes
- [x] 13.3 Implement the settings store: load both files, pick the newest valid, fall back to defaults
- [x] 13.4 Implement the coalescing settings writer on core 0 (≤ 1 write per 2 s, `f_sync`, alternate files)
- [x] 13.5 Flush pending settings before a framework-requested reboot
- [x] 13.6 Implement log flushing to partition 4 with size-based rotation (current plus one previous)
- [x] 13.7 Implement the boot-state store for the app (read, write stale copy) used by update and trial confirmation

## 14. Framework: audio

- [x] 14.1 Implement `CDA7212SoundController` from the register sequence verified in the change `hardware-tests` (`docs/dev/codec-zero.md`): init, routing, volume
  (Built provisionally from the spike's datasheet-derived sequence before `hardware-tests` ran; that change re-checks it in its task 6.4.)
- [x] 14.2 Add mute and volume ramp control to the DA7212 controller
- [x] 14.3 Create the I2S sound device without controller auto-probe and attach the DA7212 controller
- [x] 14.4 Allocate read and write queues (depth 2 blocks) at 48 kHz, 64 frames
- [x] 14.5 Implement the core 1 audio loop: read block, convert to float, process, convert back, write block
- [x] 14.6 Count processed blocks and dropouts for the watchdog and for diagnostics
- [x] 14.7 Make sample rate and block size build-time settings

## 15. Effect API and passthrough

- [x] 15.1 Define `AudioBlock`, `Hardware`, `Control`, `Mcp3008Bus`, `DisplayConfig`, `ControlValues`, `EffectContext` and a `Canvas` forward declaration
- [x] 15.2 Define `EffectBase` and the `Effect<TSettings>` template with the hooks from design D8
- [x] 15.3 Implement `PEDAL_REGISTER_EFFECT` so zero or two registrations fail the build
- [x] 15.4 Write the Codec Zero reserved-pin table as a `constexpr` list (from task 2.1)
- [x] 15.5 Require `kDeviceId` on every registered effect so a missing declaration fails the build, and add it to the negative compile tests
- [x] 15.6 Implement the `consteval` hardware validator (duplicates, Codec Zero pins, relay in 9–27, SPI0 overlap) and call it from `PEDAL_REGISTER_EFFECT`
- [x] 15.7 Add negative compile tests (`try_compile`) proving each validator rule fails the build (built as ctest cases instead of configure-time `try_compile`, so they rerun on every `make test`; design D8)
- [x] 15.8 Implement the type-erased `SettingsCodec` built from Glaze for `TSettings`
- [x] 15.9 Implement the schema check and `Migrate` call on load
- [x] 15.10 Implement the triple buffer for live settings and the block-boundary `OnSettings` call
- [x] 15.11 Write host tests for the triple buffer handoff (no torn reads, no reuse while in use)
- [x] 15.12 Implement `PassthroughEffect` with a `level` setting (default 1.0) and the default `kHardware` from task 2.7 and `kDeviceId` vendor `0x00000000`, device type `0x00000001`
- [x] 15.13 Write a host test that passthrough output equals input at default level
- [x] 15.14 Hand stored settings to the effect before `Init` in the startup sequence

## 16. Controls

- [x] 16.1 Implement GPIO switch controls using the core debouncer
- [x] 16.2 Implement rotary encoder controls using the core quadrature decoder
- [x] 16.3 Define the `IAdc` interface
- [x] 16.4 Implement the MCP3008 driver on Circle's SPI0 master (single-ended channel read)
- [x] 16.5 Detect a missing MCP3008 at startup, log it and keep potentiometer controls at stored values
- [x] 16.6 Sample declared potentiometer channels at 200 Hz on core 0 through the core filter and pickup logic
- [x] 16.7 Publish control values as lock-free atomics in `ControlValues`
- [x] 16.8 Persist encoder, switch and potentiometer values through the settings writer and restore them at startup

## 17. True bypass

- [x] 17.1 Implement the relay driver (energize, de-energize, state query)
- [x] 17.2 Implement the footswitch handler with 20 ms debounce, owned by the framework
- [x] 17.3 Implement the engage sequence: mute, energize, wait operate time + 5 ms, ramp up
- [x] 17.4 Implement the bypass sequence: ramp down, de-energize
- [x] 17.5 Block engaging while the codec failed or an update is in progress
- [x] 17.6 Implement the power-on bypass modes (bypass, engaged, last) and save toggles under "last"
- [x] 17.7 Implement the status LED patterns (engaged, codec fault, update in progress)

## 18. USB link

- [x] 18.1 Enable the CDC gadget with the pid.codes test VID/PID set in `Config.mk` (as constants in `framework/usb/cdc_gadget.h` instead: circle-stdlib's configure regenerates `Config.mk`; see D11)
- [x] 18.2 Feed received bytes into the core streaming frame decoder on core 0
- [x] 18.3 Implement the request dispatcher with "unsupported" and malformed-frame errors
- [x] 18.4 Implement the device information request, including the device ID
- [x] 18.5 Check whether Circle's CDC gadget reports the host's DTR (`SET_CONTROL_LINE_STATE`); add the notification if it does not (it does not: `CPedalCdcGadget` adds it, see D11)
- [x] 18.6 Send the `hello` frame (request id 0, device ID, protocol version) each time the host opens the port
- [x] 18.7 Implement settings get (current payload as JSON)
- [x] 18.8 Implement settings put: validate, apply live, schedule save; return error location on failure
- [x] 18.9 Implement the control description request
- [x] 18.10 Implement log download in chunks
- [x] 18.11 Implement the reboot request (flushes settings first)
- [x] 18.12 Write a Python host script in `tools/` that sends each request and prints responses, for bench testing

## 19. Presets

- [x] 19.1 Implement the preset service on core 0: select copies a preset into the live state and publishes it through the triple buffer
- [x] 19.2 Track `activePreset` and the `modified` flag; set `modified` on any later control or settings change
- [x] 19.3 Persist the active preset and live state through the settings writer and restore both at power-on
- [x] 19.4 Trigger the potentiometer pickup rule on preset selection
- [x] 19.5 Implement `presets.list` (id, name, active, modified)
- [x] 19.6 Implement `presets.get`
- [x] 19.7 Implement `presets.save` from a given payload or the live state, validated like a settings write, with limit checks
- [x] 19.8 Implement `presets.select`
- [x] 19.9 Implement `presets.delete`, clearing the active id when the active preset is deleted
- [x] 19.10 Extend the Python host script with preset commands

## 20. Firmware update and trial confirmation

- [x] 20.1 Implement `ISlotWriter` on FatFs for the inactive slot (switch policy to `Update`, open `app.bin` for write) (`framework/storage/slot_writer.h`: mounts the slot only for the session; the policy switch stays in `UpdateSession::Begin`)
- [x] 20.2 Connect update begin, chunk, commit and abort messages to the core state machine (types 0x50 to 0x54; `update.chunk` is binary; errors carry `reason` and, while the session continues, `next_offset`)
- [x] 20.3 Force bypass on begin and restore the previous state on abort or failure (the reply to begin waits up to 100 ms for the relay to drop)
- [x] 20.4 Implement read-back SHA-256 and CRC32 computation after `f_sync` (in `UpdateSession::Commit` since task group 8; `CSlotWriter::ReadBack` reads sequentially through one handle)
- [x] 20.5 Write the update switch record through the boot-state store and report success (the pedal reboots by itself after the commit reply)
- [x] 20.6 Implement link-loss and 30 s inactivity abort (DTR drop or a new port opening; an unplugged cable shows only at the next bus reset, so the 30 s timeout covers it)
- [x] 20.7 Implement trial confirmation: enter `Trial` policy at startup when the boot state's trial flag is set; after startup plus 10 s fault-free audio, write the confirmed record and return policy to `Normal` (`core/include/pedal/trial_monitor.h`; a fault, or no audio within 5 s, stops re-arming the watchdog)
- [x] 20.8 Suppress settings saves under a newer effect schema while a trial is pending (held while any section was migrated: `EffectSettingsReport::OlderSchemaLoaded`, `CSettingsStore::HoldSaves`)
- [x] 20.9 Implement the update status request (active slot, slot versions, trial pending, last result) (the boot-state record's former reserved byte 40 holds `last_trial`, so a rollback can be reported)
- [x] 20.10 Extend the Python host script with an `update` command that streams an image and reboots (`update IMAGE VERSION`, resumes at `next_offset`, waits for the trial; `update-status`, `update-abort`)

## 21. Display support

- [ ] 21.1 Define the `Canvas` interface (size, format, clear, pixel, line, rect, text)
- [ ] 21.2 Implement a 1-bit framebuffer canvas and an RGB565 canvas
- [ ] 21.3 Wrap one Circle addon driver (SSD1306 on I2C) behind the display service
- [ ] 21.4 Add the I2C bus mutex shared with the DA7212 controller
- [ ] 21.5 Run the render loop on core 2 at the effect's rate, capped at 30 fps
- [ ] 21.6 Implement framework status screens (update progress, fault)
- [ ] 21.7 Compile the display service only when the effect declares a display

## 22. Hardware verification

- [ ] 22.1 Verify bypass with the pedal unpowered (input connected to output)
- [ ] 22.2 Verify the relay stays off during GPU firmware and bootloader stages
- [ ] 22.3 Measure round-trip audio latency at 64 frames and record it
- [ ] 22.4 Run audio for 30 minutes while polling settings over USB; confirm zero dropouts
- [ ] 22.5 Verify a hang (debug command that stops core 1) drops the relay to bypass within about 2 s
- [ ] 22.6 Build a power-cut jig (relay or MOSFET on the 5 V supply, controlled by a host script)
- [ ] 22.7 Cut power at random points during image write over 50 runs; confirm the old slot always boots
- [ ] 22.8 Cut power at random points during the boot-state switch over 50 runs; confirm a verified slot always boots
- [ ] 22.9 Cut power during settings saves over 50 runs; confirm settings load from one of the two files
- [ ] 22.10 Flash a firmware that never confirms; confirm rollback to the previous slot after 3 attempts
- [ ] 22.11 Corrupt `app.bin` in the active slot by hand; confirm fallback to the other slot
- [ ] 22.12 Corrupt both slots; confirm the bootloader halts, reports on the UART and the relay stays in bypass
- [ ] 22.13 Verify potentiometer values stay stable with the knobs untouched for 10 minutes
- [ ] 22.14 Select presets over USB during playback; confirm no dropouts and correct pickup behavior on pots

## 23. Documentation

- [ ] 23.1 Write `README.md`: hardware list, wiring (input buffer, relay driver, footswitch, LED, MCP3008), build, flash, update
- [ ] 23.2 Write `docs/dev/effect-authoring.md`: creating an effect, settings struct, `kHardware` pin assignment and its build-time checks, controls, display, how presets use the settings type
- [ ] 23.3 Write `docs/dev/usb-protocol.md`: framing, message types (including presets and the `hello` message), device ID layout, payloads, error codes
- [ ] 23.4 Update `CLAUDE.md` with build, flash and test commands
- [ ] 23.5 Document licensing for effect authors (template sources Apache-2.0; distributed firmware binaries link Circle and fall under GPL-3.0) and the USB VID/PID allocation note
