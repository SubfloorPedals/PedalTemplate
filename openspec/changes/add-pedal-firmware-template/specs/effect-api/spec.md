## ADDED Requirements

### Requirement: Single effect per firmware
Each firmware build SHALL contain exactly one effect implementation, selected at build time and registered with the framework through one registration point.

#### Scenario: Effect registration
- **WHEN** the firmware is built with an effect registered
- **THEN** the framework instantiates that effect at startup without any change to framework code

#### Scenario: No effect registered
- **WHEN** the firmware is built without a registered effect or with more than one
- **THEN** the build fails with a message naming the problem

### Requirement: Audio processing function
An effect SHALL provide a processing function that receives one input block and one output block per call. The processing function SHALL NOT allocate memory, take locks, perform file or USB I/O, or block.

#### Scenario: Processing contract
- **WHEN** the framework calls the processing function with a block of N frames
- **THEN** the effect writes N frames to the output block and returns

### Requirement: Passthrough default effect
The template SHALL ship a passthrough effect as its default. The passthrough effect SHALL copy input to output unchanged, apart from an optional output level setting that defaults to unity gain.

#### Scenario: Passthrough output
- **WHEN** the passthrough effect processes a block with output level at its default
- **THEN** every output sample equals the corresponding input sample

### Requirement: Settings type registration
An effect SHALL register one settings struct type. The framework SHALL use that type to serialize the effect's settings to JSON and deserialize them from JSON, without effect-specific serialization code beyond the struct definition and optional field metadata. The settings type SHALL carry a schema version.

#### Scenario: Round-trip of effect settings
- **WHEN** a settings struct value is serialized and the result is deserialized
- **THEN** the resulting struct equals the original

#### Scenario: Older settings file
- **WHEN** stored settings carry a lower schema version than the effect's settings type
- **THEN** the framework calls the effect's migration hook with the stored version before handing the settings over

### Requirement: Live settings updates
When the settings change at runtime (from the USB link or a control), the framework SHALL hand the new settings to the effect at a block boundary, never during a processing call.

#### Scenario: Host changes a setting while audio runs
- **WHEN** the host writes new effect settings while the effect is processing
- **THEN** the current block finishes with the old settings and the next block uses the new settings

### Requirement: Device identity declaration
An effect SHALL declare the pedal's device ID as a compile-time constant of the effect class: a 32-bit vendor and a 32-bit device type, combined into the 64-bit device ID that the USB link reports. Vendor `0x00000000` SHALL be reserved for development builds; the template's passthrough effect SHALL use vendor `0x00000000` and device type `0x00000001`.

#### Scenario: Device ID reported to the host
- **WHEN** an effect declares vendor `0x00001234` and device type `0x00000002`
- **THEN** the pedal reports the device ID `0x0000123400000002` on the USB link

#### Scenario: Missing device ID
- **WHEN** an effect does not declare a device ID
- **THEN** the build fails with a message naming the missing declaration

### Requirement: Compile-time hardware declaration
An effect SHALL declare its hardware as a compile-time constant of the effect class: the GPIO of the bypass relay, the GPIO of the bypass footswitch, the optional GPIO of the status LED, its physical controls, and its optional display. The framework SHALL read this declaration without constructing the effect. The build SHALL fail when the declaration uses a pin the Codec Zero uses, uses a pin twice, puts the relay on a pin outside BCM GPIO 9 to 27, or assigns a pin of a declared bus (SPI0, GPIO 7 to 11, when an MCP3008 or an SPI display is declared) to anything else.

#### Scenario: Relay pin known before the effect exists
- **WHEN** the application starts
- **THEN** the framework drives the declared relay pin low before any effect object is constructed

#### Scenario: Pin conflict
- **WHEN** an effect declares a control on a GPIO that the Codec Zero, the relay, the footswitch or another control already uses
- **THEN** the build fails with a message naming the pin and both users

#### Scenario: Relay on a pull-up pin
- **WHEN** an effect declares the relay on GPIO 4
- **THEN** the build fails because GPIO 4 is outside BCM GPIO 9 to 27

### Requirement: Control declarations
Each control in the hardware declaration SHALL state a stable identifier, a display name, a type (switch, rotary encoder or potentiometer), its binding (GPIO pins, or an MCP3008 channel for a potentiometer), and for continuous controls the range, step and default value. The bypass footswitch SHALL NOT be declared as a control.

#### Scenario: Effect declares a rotary encoder
- **WHEN** an effect declares a rotary encoder with range 0 to 100, step 1, default 50
- **THEN** the framework configures the GPIO pins, and the effect receives values clamped to 0 to 100 as the encoder turns

### Requirement: Potentiometer reading
The framework SHALL read potentiometers through an MCP3008 ADC on SPI0. It SHALL sample each declared channel at least 100 times per second on a non-audio core, filter the readings, apply hysteresis and map them to the control's range. After a preset is selected or the pedal powers on, a potentiometer SHALL keep its stored value until the knob moves beyond the hysteresis band; it then follows the knob.

#### Scenario: Knob at rest
- **WHEN** a potentiometer is not touched and its raw reading jitters by ±2 LSB
- **THEN** the control value does not change

#### Scenario: Full turn
- **WHEN** a potentiometer is turned from one end stop to the other
- **THEN** the control value moves from the declared minimum to the declared maximum

#### Scenario: Preset selected
- **WHEN** a preset sets a potentiometer control to 30 while the knob sits at 70
- **THEN** the value stays 30 until the knob is moved, then follows the knob

#### Scenario: MCP3008 missing
- **WHEN** potentiometers are declared but the MCP3008 does not answer
- **THEN** the framework logs the error, the potentiometer controls keep their stored values, and audio and bypass work normally

### Requirement: Presets need no effect code
The framework SHALL implement presets on top of the effect's registered settings type and its control values. An effect SHALL NOT need any preset-specific code.

#### Scenario: Preset selected while audio runs
- **WHEN** a preset is selected
- **THEN** the effect receives the preset's settings at the next block boundary and reads the preset's control values from that block on

### Requirement: Control value delivery
The framework SHALL deliver control values to the effect without locks, so the processing function can read the latest value of each control at any block. The framework SHALL debounce switches and decode encoder quadrature itself.

#### Scenario: Switch bounce
- **WHEN** an effect switch bounces for 5 ms on a press
- **THEN** the effect sees exactly one state change

### Requirement: Optional display hook
An effect SHALL state in its hardware declaration whether it uses a display; the default is no display. If it declares one, the framework SHALL call the effect's render function on a non-audio core at a bounded rate.

#### Scenario: Effect without display
- **WHEN** an effect does not declare a display
- **THEN** the framework does not initialize any display and never calls a render function
