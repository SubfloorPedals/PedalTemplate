## Why

The Codec Zero bring-up spike (`spikes/codec-zero/`, task group 2 of `add-pedal-firmware-template`) is written and builds, but whether its DA7212 register sequence and clock mode work can only be settled on a real Pi Zero 2 WH with a Codec Zero, by listening or measuring. Keeping those hardware runs inside the template change would block it on bench time. A dedicated change tracks them separately and produces the verified sequence that the framework's `CDA7212SoundController` (task group 14 of the template change) is built from.

The same holds for the template's system tests (its former task group 22): true bypass without power, latency, endurance, the watchdog, the power-loss campaign, rollback and slot fallback, and control stability. The template's logic for all of these is host-tested; only the assembled pedal can show that it holds on real hardware.

## What Changes

- Move the hardware verification tasks 2.4–2.7 out of `add-pedal-firmware-template` into this change:
  - which clock mode locks at 48 kHz (codec as I2S master on the onboard 11.2896 MHz MCLK, or the Pi as master with the codec PLL in sample-rate-matching mode);
  - analog passthrough AUX IN → ADC → DAC → AUX OUT;
  - a 1 kHz test tone from the Pi through Circle's I2S device without controller probing;
  - recording the final register sequence, clock mode and findings in `docs/dev/codec-zero.md`.
- Move task group 22 (hardware verification) out of `add-pedal-firmware-template` into this change, as its task groups 7–13: bypass with no power and during boot, round-trip latency at 64 frames, 30 minutes of audio under USB polling, preset selection during playback, a watchdog test with a test-only hang trigger, a power-cut jig with 50 runs each for the image write, the boot-state switch and settings saves, rollback of a firmware that never confirms, fallback from a corrupted slot, a halt when both slots are corrupted, and stable potentiometers.
- Record the system test results in a new `docs/dev/hardware-tests.md`.
- Define, as a capability spec, what a working codec bring-up must show, so the results are checked against fixed criteria instead of impressions.
- Correct the spike's register sequence if a run shows a step fails, and keep the host tests for `core/include/pedal/da7212.h` in step with any change there.
- Update `add-pedal-firmware-template`: drop tasks 2.4–2.7 and task group 22, and point its sound controller tasks, design D7 and its power-loss risk to this change.

## Capabilities

### New Capabilities
- `hardware-tests`: bench tests on a Pi Zero 2 WH with a Codec Zero, starting with the codec bring-up: identification of the DA7212, a verified 48 kHz clock mode, the analog passthrough path, I2S playback without controller probing, and the recorded register sequence the framework's sound controller is built from. Then system tests on the assembled pedal: bypass without power and during boot, latency and endurance, the watchdog, power-loss robustness, rollback and slot fallback, and stable potentiometers.

### Modified Capabilities
None (`openspec/specs/` is empty; the template change's `framework-startup` spec only requires the codec to be initialized and is unchanged).

## Non-goals

- Writing the framework's `CDA7212SoundController`; that stays in task group 14 of `add-pedal-firmware-template`.
- Volume control, mute and click suppression.
- Sample rates other than 48 kHz, the microphone input and the mono LINE output.
- Audio quality measurements beyond "clean tone, working passthrough" (noise floor, THD); latency is measured and recorded, but no target is set.
- Designing the input buffer and relay hardware; the system tests use them as wired in `README.md`.

## Impact

- Hardware: a Pi Zero 2 WH with a Codec Zero, a FAT32 SD card, a USB-to-UART adapter on GPIO 14/15 (or HDMI), a line-level source and headphones or a scope. For the system tests: the assembled pedal (input buffer, relay driver, footswitch, status LED, MCP3008 pots), a USB host with `tools/pedal_link.py`, spare SD cards, and a power-cut jig (relay or MOSFET on the 5 V supply).
- Code: `spikes/codec-zero/` and possibly `core/include/pedal/da7212.h` with `tests/test_da7212.cpp`, only if a run shows a register value is wrong. A test-only hang trigger for the watchdog test, a host script in `tools/` that drives the power-cut jig, and fixes for any system test that fails.
- Docs: results, final sequence and findings in `docs/dev/codec-zero.md`; system test results in `docs/dev/hardware-tests.md`.
- Planning: `add-pedal-firmware-template` tasks 2.4–2.7 and task group 22 removed; its task group 14 depends on this change.
