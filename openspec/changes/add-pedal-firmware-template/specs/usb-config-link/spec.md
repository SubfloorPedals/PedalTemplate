## ADDED Requirements

### Requirement: USB serial gadget
The pedal SHALL present itself to a host computer as a USB CDC serial device on the Pi Zero 2 W's USB data port. The USB vendor and product IDs SHALL be build-time settings.

#### Scenario: Plug into a computer
- **WHEN** the pedal is connected to a computer by USB
- **THEN** the computer enumerates a serial port without a vendor driver on Linux, macOS and Windows 10 or later

### Requirement: Framed messages with integrity check
Every message SHALL be sent as one frame containing a message type, a request identifier, a payload and a CRC32, encoded so that frame boundaries can be found again after corrupted or lost bytes. Both the pedal and the host SHALL start every frame with a delimiter as well as end it with one, so bytes that precede a frame cannot corrupt it. Frames larger than the maximum frame size SHALL be discarded.

#### Scenario: Corrupted frame
- **WHEN** a frame arrives whose CRC32 does not match
- **THEN** the pedal discards it and answers with an error that names the request identifier if it can be read

#### Scenario: Resynchronization
- **WHEN** random bytes arrive between two valid frames
- **THEN** the pedal discards the bytes and processes the second valid frame normally

### Requirement: Request and response
Every request from the host SHALL receive exactly one response with the same request identifier, carrying either a result or an error code with a message.

#### Scenario: Unknown request type
- **WHEN** the host sends a request type the firmware does not know
- **THEN** the pedal answers with an "unsupported" error and stays connected

### Requirement: Device identification on connect
The pedal SHALL carry a 64-bit device ID. Its upper 32 bits SHALL hold the vendor and its lower 32 bits the device type (`0xmmmmmmmmdddddddd`). The device ID SHALL be a build-time constant. When the host opens the serial port, the pedal SHALL send one unsolicited identification message carrying the device ID and the protocol version, so the companion app knows which pedal is connected before it sends a request. In JSON payloads the device ID SHALL be written as a string of `0x` followed by exactly 16 hexadecimal digits, because JSON numbers lose precision above 2^53 in common parsers.

#### Scenario: Companion app opens the port
- **WHEN** the companion app opens the pedal's serial port
- **THEN** the first frame the pedal sends is the identification message, for example with device ID `"0x0000123400000001"` for vendor `0x00001234` and device type `0x00000001`

#### Scenario: App reconnects
- **WHEN** the companion app closes the serial port and opens it again while the pedal keeps running
- **THEN** the pedal sends the identification message again

#### Scenario: Identification message is missed
- **WHEN** the app opened the port before the pedal finished starting and did not receive the identification message
- **THEN** it gets the same device ID from the device information request

### Requirement: Device information
The pedal SHALL answer a device information request with the device ID, the framework version, the protocol version, the effect name and version, the active slot and the settings schema version.

#### Scenario: Companion app connects
- **WHEN** the companion app sends a device information request
- **THEN** it receives all listed fields in one response

### Requirement: Read and write settings
The pedal SHALL return the current settings payload as JSON on request. It SHALL accept a new settings payload as JSON, validate it by deserializing it into the framework and effect settings types, apply it live and save it. An invalid payload SHALL be rejected without changing the current settings.

#### Scenario: Valid settings write
- **WHEN** the host sends a valid settings payload
- **THEN** the effect uses the new settings from the next audio block and the pedal saves them to partition 4

#### Scenario: Invalid settings write
- **WHEN** the host sends a payload that is not valid JSON or has a value of the wrong type
- **THEN** the pedal answers with an error that points to the failing location and keeps the current settings

### Requirement: Control description
The pedal SHALL return the effect's control declarations on request, so the companion app can build a matching user interface.

#### Scenario: Companion app builds its UI
- **WHEN** the host requests the control description
- **THEN** it receives each control's identifier, name, type, range, step and current value

### Requirement: Preset management
The link SHALL let the companion app manage presets with these requests:
- list: identifier, name, active flag and modified flag of every preset
- get: one preset's full content
- save: create a preset or overwrite one by identifier, with a name and with either a given payload or the current live state
- select: make a preset live
- delete: remove a preset

A saved payload SHALL be validated like a settings write. Selecting a preset SHALL apply it live and persist the active identifier. Deleting the active preset SHALL keep the live state and clear the active identifier.

#### Scenario: Save the live state as a new preset
- **WHEN** the host saves the live state under a new identifier with the name "Song B"
- **THEN** the preset list contains "Song B" with the current effect settings and control values, and the document is saved to partition 4

#### Scenario: Select a preset during playback
- **WHEN** the host selects preset "Song A" while audio runs
- **THEN** the effect uses "Song A" from the next audio block, no block is dropped, and "Song A" is reported active and not modified

#### Scenario: Invalid preset payload
- **WHEN** the host saves a preset whose effect settings contain a value of the wrong type
- **THEN** the pedal rejects it with an error pointing to the failing location and the presets are unchanged

#### Scenario: Delete the active preset
- **WHEN** the host deletes the active preset
- **THEN** the live state stays as it is and no preset is reported active

### Requirement: Firmware update and maintenance commands
The link SHALL carry the firmware update session messages, an update status request, a log download request and a reboot request.

#### Scenario: Log download
- **WHEN** the host requests the log
- **THEN** the pedal returns the current and previous log files in chunks

### Requirement: Link does not disturb audio
USB handling SHALL run outside the audio core. Traffic on the link SHALL NOT cause dropped audio blocks.

#### Scenario: Settings polling
- **WHEN** the host requests the settings ten times per second while audio runs
- **THEN** no audio block is dropped
