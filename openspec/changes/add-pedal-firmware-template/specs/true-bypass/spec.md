## ADDED Requirements

### Requirement: Relay-based true bypass
Bypass SHALL be implemented with a non-latching DPDT signal relay driven through a transistor from the GPIO named in the effect's hardware declaration. With the relay unpowered, the input jack SHALL connect directly to the output jack. With the relay energized, the signal SHALL pass through the Codec Zero.

#### Scenario: Pedal unpowered
- **WHEN** the pedal has no power
- **THEN** the input jack is connected to the output jack through the relay's rest contacts

#### Scenario: Effect engaged
- **WHEN** the framework engages the effect
- **THEN** the relay GPIO drives the transistor on and the signal is routed through the Codec Zero

### Requirement: Fail-safe relay GPIO
The relay GPIO SHALL be one of BCM GPIO 9 to 27, whose reset default pull is pull-down, enforced at build time. The hardware SHALL include an external pull-down on the transistor input, so the relay stays unpowered from power-on until the framework drives the pin. Neither the GPU firmware stage nor the bootloader drives the pin. Any reset SHALL return the relay to bypass.

#### Scenario: During boot
- **WHEN** the GPU firmware and the bootloader are running
- **THEN** no software drives the relay pin and the pull-downs keep the relay unpowered

#### Scenario: Firmware hang
- **WHEN** the application hangs while engaged
- **THEN** the watchdog resets the pedal within its timeout (default 2 seconds) and the relay returns to bypass

### Requirement: Footswitch toggles bypass
A momentary footswitch on the GPIO named in the effect's hardware declaration SHALL toggle between bypass and engaged on each debounced press. The footswitch SHALL be owned by the framework.

#### Scenario: Single press
- **WHEN** the footswitch is pressed and released once, with contact bounce up to 10 ms
- **THEN** the bypass state toggles exactly once

#### Scenario: Press while audio path unavailable
- **WHEN** the footswitch is pressed while the codec failed to initialize or an update is in progress
- **THEN** the pedal stays in bypass

### Requirement: Click suppression
When switching, the framework SHALL ramp the codec output to silence before changing the relay state and SHALL ramp it back up only after the relay's operate time has passed, so the switch produces no audible pop from the digital path.

#### Scenario: Engage
- **WHEN** the effect is engaged
- **THEN** the codec output stays muted until the relay has settled, then fades in over a few milliseconds

#### Scenario: Bypass
- **WHEN** the effect is bypassed
- **THEN** the codec output fades out before the relay is de-energized

### Requirement: Power-on bypass state
The framework settings SHALL define the bypass state at power-on as one of: always bypass, always engaged, or last state. The default SHALL be last state. Under "last state", each toggle SHALL be saved to partition 4 through the deferred settings writer.

#### Scenario: Last state after power cycle
- **WHEN** the power-on mode is "last state", the effect was engaged, and the pedal is power-cycled after the save completed
- **THEN** the pedal engages the effect once startup is complete

### Requirement: Status indication
When the effect's hardware declaration names a status LED, the framework SHALL light it while the effect is engaged and blink it in a distinct pattern for each fault state the application can detect (codec failure, update in progress). Bootloader errors are reported on the UART only.

#### Scenario: Engaged indication
- **WHEN** the effect is engaged
- **THEN** the status LED is lit steadily
