## ADDED Requirements

### Requirement: Codec identification
The bring-up SHALL identify the Codec Zero's DA7212 at I2C address 0x1A by writing SYSTEM_ACTIVE, issuing a soft reset through CIF_CTRL and comparing the registers of the reset signature (`kResetSignature` in `core/include/pedal/da7212.h`) with their documented defaults, because the DA7212 has no chip ID register. It SHALL also report whether the codec sees MCLK (`PLL_STATUS.PLL_MCLK_STATUS`).

#### Scenario: DA7212 present
- **WHEN** the spike runs with `test=probe` on a Pi Zero 2 WH with a Codec Zero
- **THEN** the log reports that all registers of the reset signature match and that MCLK is present

#### Scenario: No device at 0x1A
- **WHEN** no device acknowledges at I2C address 0x1A
- **THEN** the log reports the missing acknowledge, the red Codec Zero LED lights and no further codec register is written

#### Scenario: Signature mismatch
- **WHEN** a register of the reset signature reads a value other than its documented default
- **THEN** the log names the register, the value read and the expected value, and the run continues so the remaining steps can still be observed

### Requirement: Verified 48 kHz clock mode
At least one clock mode SHALL be shown to lock at 48 kHz with 64 bit clocks per frame and 24-bit samples in 32-bit I2S slots: either the codec as I2S clock master with its PLL in normal mode on the onboard 11.2896 MHz MCLK, or the Pi as I2S clock master with the codec PLL in sample-rate-matching mode. Both modes SHALL be tried and the outcome of each recorded.

#### Scenario: Codec-master mode locks
- **WHEN** the spike runs with `clock=codec-master` and any audio test
- **THEN** `PLL_STATUS` reports PLL lock within 100 ms and keeps reporting it in the once-per-second status line

#### Scenario: Pi-master mode locks
- **WHEN** the spike runs with `clock=pi-master` and any audio test
- **THEN** `PLL_STATUS` reports sample-rate-matching lock within 1 s of the Pi's I2S clocks starting and keeps reporting it

#### Scenario: Neither mode locks
- **WHEN** neither clock mode reports lock
- **THEN** the change is not complete; the register dumps of both runs are recorded and the sequence is revised before the framework's sound controller is written

### Requirement: Analog passthrough path
The codec SHALL pass a line-level signal from AUX IN through the AUX input amplifiers, the input mixers, the ADC, the DAC, the output mixers and the headphone amplifiers to AUX OUT, at 0 dB gain in every stage.

#### Scenario: Passthrough inside the codec
- **WHEN** the spike runs with `test=codec-loopback` and a line-level signal is fed to AUX IN
- **THEN** the signal is heard or measured on both AUX OUT channels at about the input level, without audible distortion

#### Scenario: Passthrough through the Pi
- **WHEN** the spike runs with `test=pi-loopback` in a clock mode that locks and a line-level signal is fed to AUX IN
- **THEN** the signal is heard or measured on both AUX OUT channels and the status line reports no dropped writes

### Requirement: I2S playback without controller probing
The Pi SHALL play audio through Circle's `CI2SSoundBaseDevice` created without an I2C master, so that Circle probes no sound controller (the WM8960 shares address 0x1A with the DA7212).

#### Scenario: Test tone
- **WHEN** the spike runs with `test=tone` in a clock mode that locks
- **THEN** a continuous 1 kHz sine at about -12 dBFS is heard or measured on both AUX OUT channels, without clicks or dropouts over at least one minute

### Requirement: Recorded register sequence
The verified register sequence, the chosen clock mode, the results of every test in both clock modes and any deviations from the datasheet SHALL be recorded in `docs/dev/codec-zero.md`, which the framework's `CDA7212SoundController` is built from.

#### Scenario: Results recorded
- **WHEN** the hardware runs are finished
- **THEN** `docs/dev/codec-zero.md` holds the filled-in results table, the final register sequence with values, the chosen clock mode with its reason, and the findings

#### Scenario: Register constants corrected
- **WHEN** a run shows that a value in `core/include/pedal/da7212.h` is wrong
- **THEN** the header and `tests/test_da7212.cpp` are corrected together and `make lint test` passes

### Requirement: Bypass without power and during boot
The assembled pedal SHALL connect its input to its output whenever the firmware does not hold the relay energized: with no power, and while the GPU firmware and the bootloader run.

#### Scenario: Unpowered pedal
- **WHEN** a signal is fed to the input jack of the unpowered pedal
- **THEN** the signal is heard or measured at the output jack

#### Scenario: Boot stages
- **WHEN** the pedal is powered on and runs the GPU firmware and the bootloader
- **THEN** the relay stays off until the app engages it, observed on the relay coil or by the signal staying in bypass

### Requirement: Audio latency and endurance
The round-trip audio latency at 64 frames per block SHALL be measured and recorded, and the audio path SHALL run without dropouts under USB traffic and preset changes.

#### Scenario: Latency recorded
- **WHEN** an impulse or square wave is fed to the input with the effect engaged
- **THEN** the delay between input and output is measured with a scope or a loopback recording and recorded in `docs/dev/hardware-tests.md`

#### Scenario: Endurance under USB polling
- **WHEN** audio runs for 30 minutes while a host script polls `settings.get` over the USB link
- **THEN** the log read with `log.get` reports no dropouts and no dropout is heard

#### Scenario: Preset selection during playback
- **WHEN** presets are selected over the USB link while audio plays
- **THEN** no dropout is heard, and each potentiometer keeps the preset's value until its knob is moved past it (pickup)

### Requirement: Watchdog drops to bypass on a hang
A hang of the audio core SHALL put the pedal into bypass within about the watchdog timeout (`kWatchdogSeconds`, 2 s). The hang trigger used for the test SHALL exist only in test builds.

#### Scenario: Core 1 stops
- **WHEN** the test-only hang trigger stops core 1 while the effect is engaged
- **THEN** the relay drops to bypass within about 2 s

#### Scenario: Release build
- **WHEN** the passthrough effect is built with `make app`
- **THEN** the hang trigger is not part of the binary

### Requirement: Power-loss robustness
A power cut at any point of a write to the SD card SHALL leave the pedal bootable with usable settings, shown over 50 runs per write path with power cut at random points by a jig.

#### Scenario: Power cut during the image write
- **WHEN** power is cut at a random point while an update writes the inactive slot, in each of 50 runs
- **THEN** the pedal boots the old slot every time

#### Scenario: Power cut during the boot-state switch
- **WHEN** power is cut at a random point while the boot state is switched, in each of 50 runs
- **THEN** the pedal boots a slot whose image passes verification every time

#### Scenario: Power cut during a settings save
- **WHEN** power is cut while settings are saved, in each of 50 runs
- **THEN** the settings load from one of the two settings files every time

### Requirement: Rollback and slot fallback
The bootloader and the trial confirmation SHALL return to a working slot when the selected one does not confirm or does not verify, and SHALL halt in bypass when no slot verifies.

#### Scenario: Firmware never confirms
- **WHEN** a firmware that never confirms its trial is installed through an update
- **THEN** after 3 trial attempts the pedal boots the previous slot

#### Scenario: Active slot corrupted
- **WHEN** `app.bin` in the active slot is corrupted by hand
- **THEN** the bootloader falls back to the other slot

#### Scenario: Both slots corrupted
- **WHEN** `app.bin` is corrupted in both slots
- **THEN** the bootloader halts, reports on the UART and the relay stays in bypass

### Requirement: Stable potentiometer readings
Potentiometer values SHALL stay stable while the knobs are not touched.

#### Scenario: Knobs untouched
- **WHEN** the pedal runs for 10 minutes with no knob touched
- **THEN** no potentiometer value in `framework.controls` of `settings.get` changes and no change is heard in the effect
