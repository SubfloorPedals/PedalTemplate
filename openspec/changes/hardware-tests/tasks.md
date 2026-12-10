## 1. Bench setup

- [ ] 1.1 Build the spike with `make spike SPIKE_TEST=probe` and copy `build/spike-codec-zero/sdcard/*` to a FAT32-formatted SD card
- [ ] 1.2 Connect a USB-to-UART adapter to GPIO 14 (TX) / 15 (RX) at 115200 baud, or rebuild with `SPIKE_LOGDEV=tty1` for HDMI, and confirm the boot line `Codec Zero spike: clock=... test=...`

## 2. Codec identification

- [ ] 2.1 Run `test=probe` and record the reset signature result and the `mclk` bit of the status line
- [ ] 2.2 If a signature register mismatches, record the observed default; if the datasheet value is wrong, correct `kResetSignature` and `tests/test_da7212.cpp` and run `make lint test`

## 3. Codec as clock master

- [ ] 3.1 Run `clock=codec-master test=codec-loopback`, record the PLL lock time and status line, and check AUX IN → AUX OUT on both channels
- [ ] 3.2 Run `clock=codec-master test=tone` and check a clean 1 kHz sine on both AUX OUT channels for at least one minute
- [ ] 3.3 Run `clock=codec-master test=pi-loopback` and check passthrough through the Pi with `dropped=0`

## 4. Pi as clock master

- [ ] 4.1 Run `clock=pi-master test=tone`, record whether and when SRM lock is reported, and check the tone
- [ ] 4.2 Run `clock=pi-master test=pi-loopback` and check passthrough with `dropped=0`

## 5. Corrections (only for a failing run)

- [ ] 5.1 Compare the failing run's register dump with the sequence in `docs/dev/codec-zero.md`, correct the spike or `core/include/pedal/da7212.h` (with its tests), and rerun the failing test

## 6. Record the results

- [ ] 6.1 Fill in the results table in `docs/dev/codec-zero.md` for both clock modes
- [ ] 6.2 Write down the final register sequence with values and the chosen clock mode with its reason
- [ ] 6.3 Write down the findings: deviations from the datasheet, observed defaults, anything the framework's sound controller must handle
- [ ] 6.4 Compare the framework's provisional sound controller (audio path in `core/include/pedal/da7212.h`, `framework/audio/da7212_controller.cpp`, clock mode in `core/include/pedal/audio_config.h`) with the recorded sequence and clock mode, and correct it with its tests
- [ ] 6.5 Run `make lint test` and `openspec validate hardware-tests`

## 7. System test setup

Moved from task group 22 of `add-pedal-firmware-template`. Runs on the assembled pedal (Pi Zero 2 WH, Codec Zero, input buffer, relay driver, footswitch, status LED, MCP3008 pots) flashed with `build/pedal.img`, in the clock mode recorded in task group 6.

- [ ] 7.1 Assemble the pedal as wired in `README.md` and flash `build/pedal.img`; confirm `tools/pedal_link.py <port> info` answers
- [ ] 7.2 Create `docs/dev/hardware-tests.md` with a results table for task groups 8–12 (test, date, firmware version, result, notes)

## 8. True bypass

- [ ] 8.1 Verify bypass with the pedal unpowered (input connected to output)
- [ ] 8.2 Verify the relay stays off during the GPU firmware and bootloader stages

## 9. Audio path

- [ ] 9.1 Measure round-trip audio latency at 64 frames and record it
- [ ] 9.2 Run audio for 30 minutes while polling settings over USB; confirm zero dropouts
- [ ] 9.3 Select presets over USB during playback; confirm no dropouts and correct pickup behavior on pots

## 10. Watchdog

- [ ] 10.1 Add a test-only hang trigger that stops core 1 (a debug command, compiled only into test builds and never into the default `make app`), with a host test or compile check that release builds do not contain it
- [ ] 10.2 Verify a hang drops the relay to bypass within about 2 s (`kWatchdogSeconds`)

## 11. Power-loss campaign

- [ ] 11.1 Build a power-cut jig (relay or MOSFET on the 5 V supply, controlled by a host script in `tools/`) that cuts power at a random point inside a given window and reports the outcome after the next boot over the USB link
- [ ] 11.2 Cut power at random points during the image write over 50 runs; confirm the old slot always boots
- [ ] 11.3 Cut power at random points during the boot-state switch over 50 runs; confirm a verified slot always boots
- [ ] 11.4 Cut power during settings saves over 50 runs; confirm settings load from one of the two files

## 12. Rollback and slot fallback

- [ ] 12.1 Flash a firmware that never confirms (a test build without healthy audio); confirm rollback to the previous slot after 3 attempts
- [ ] 12.2 Corrupt `app.bin` in the active slot by hand; confirm fallback to the other slot
- [ ] 12.3 Corrupt both slots; confirm the bootloader halts, reports on the UART and the relay stays in bypass

## 13. Controls and wrap-up

- [ ] 13.1 Verify potentiometer values stay stable with the knobs untouched for 10 minutes
- [ ] 13.2 Fill in `docs/dev/hardware-tests.md`; for every failed test, record the failure and open a fix in the code it concerns, with host tests where the logic is in `core/`
- [ ] 13.3 Run `make lint test` and `openspec validate hardware-tests`
