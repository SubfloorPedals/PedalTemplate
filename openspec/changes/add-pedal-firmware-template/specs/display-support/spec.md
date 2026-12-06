## ADDED Requirements

### Requirement: Optional display service
The framework SHALL provide a display service that is compiled in only when the effect declares a display. The display model and its bus (I2C or SPI) SHALL be build-time choices among the drivers Circle provides.

#### Scenario: Effect declares an SSD1306
- **WHEN** the effect declares an SSD1306 display on I2C
- **THEN** the framework initializes that display during startup, before effect initialization

#### Scenario: Display missing at runtime
- **WHEN** a declared display does not respond during initialization
- **THEN** the framework logs the error and continues startup without a display; audio and bypass work normally

### Requirement: Effect-facing drawing interface
The display service SHALL give the effect a drawing surface independent of the display model, with the surface size, pixel format and basic primitives (clear, pixel, line, rectangle, text). The framework SHALL push the surface to the display after the effect's render function returns.

#### Scenario: Render a value
- **WHEN** the effect draws text showing a control value in its render function
- **THEN** the text appears on the display after the frame is pushed

### Requirement: Rendering never blocks audio
Rendering and display bus transfers SHALL run on a non-audio core at a rate the effect chooses, capped at 30 frames per second. A display on the I2C bus shared with the DA7212 SHALL use bus access serialized with codec control.

#### Scenario: Slow SPI display
- **WHEN** pushing a frame takes 20 ms
- **THEN** no audio block is dropped

### Requirement: Framework status on display
When a display is present, the framework SHALL be able to show its own status screens (update in progress, fault) in place of the effect's frame.

#### Scenario: Update in progress
- **WHEN** a firmware update session is active
- **THEN** the display shows update progress instead of the effect's frame
