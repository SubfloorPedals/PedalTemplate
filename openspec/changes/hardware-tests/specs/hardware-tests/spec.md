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
