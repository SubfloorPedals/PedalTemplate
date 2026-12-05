## ADDED Requirements

### Requirement: Fail-safe first action
The framework SHALL configure the bypass relay GPIO, taken from the effect's compile-time hardware declaration, as an output driven to the de-energized level before any other peripheral initialization and before any effect object is constructed.

#### Scenario: Power-on
- **WHEN** the application starts
- **THEN** the relay stays unpowered and the signal path stays in bypass until the framework decides otherwise

### Requirement: Initialization order
The framework SHALL initialize in this order: Circle core services (interrupts, timer, logger), relay GPIO, watchdog servicing, SD card and partition 4 file system, settings load, I2C and the Codec Zero (DA7213) codec, I2S audio stream, controls, optional display, effect initialization, audio processing start, USB link. The effect's processing function SHALL NOT be called before the codec and I2S stream are initialized.

#### Scenario: Effect sees a ready audio path
- **WHEN** the effect's processing function is called for the first time
- **THEN** the codec has been configured and the I2S stream is running

#### Scenario: Codec initialization fails
- **WHEN** the DA7213 does not respond on I2C or rejects its configuration
- **THEN** the framework logs the error, keeps the pedal in bypass, does not start audio processing, and still starts the USB link so the host can read the log and update the firmware

### Requirement: Settings handoff before processing
The framework SHALL read the settings from partition 4 and pass the effect's settings to the effect before the effect's initialization function returns and before the first call to its processing function.

#### Scenario: Stored settings exist
- **WHEN** a valid settings file holds effect settings
- **THEN** the effect receives those values before its first processing call

#### Scenario: No stored settings
- **WHEN** no valid settings file exists
- **THEN** the effect receives its default-constructed settings before its first processing call

### Requirement: Audio loop ownership
The framework SHALL own the audio loop: it SHALL move samples between the I2S stream and the effect in fixed-size blocks, call the effect's processing function once per block on a dedicated CPU core, and run USB, storage and display work on other cores. The default stream format SHALL be 48 kHz, stereo, 32-bit float samples in the range -1.0 to 1.0 at the effect interface.

#### Scenario: Steady-state processing
- **WHEN** the pedal is engaged
- **THEN** the effect's processing function is called once per block with input and output buffers of the configured block size

#### Scenario: Background work does not disturb audio
- **WHEN** settings are saved to the SD card while audio is processed
- **THEN** no audio block is dropped

### Requirement: Watchdog servicing
The framework SHALL service the hardware watchdog only while the audio loop and the main loop are both making progress. If either stops for longer than the watchdog timeout, the watchdog SHALL reset the pedal.

#### Scenario: Audio core hangs
- **WHEN** the audio processing core stops completing blocks
- **THEN** the framework stops servicing the watchdog and the pedal resets, which drops the relay to bypass
