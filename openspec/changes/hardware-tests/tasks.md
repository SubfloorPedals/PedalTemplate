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
