## ADDED Requirements

### Requirement: JSON settings on partition 4
Settings SHALL be stored as JSON on partition 4. A settings document SHALL contain a format version, a generation counter, a CRC32 of the payload text, and a payload with a framework section (bypass behavior, live control values, active preset), an effect section (the live values of the effect's registered settings type) and a presets list.

#### Scenario: Readable by the companion app
- **WHEN** partition 4 is mounted on a host computer
- **THEN** each settings file is valid UTF-8 JSON with `framework`, `effect` and `presets` sections inside its payload

### Requirement: Named presets
The settings document SHALL hold a list of named presets, one per song or sound. Each preset SHALL have a stable numeric identifier, a name, the effect settings with their schema version, and the control values. The number of presets SHALL be limited by a build-time maximum (default 32), and a settings document SHALL NOT exceed 64 KiB; a change that would exceed either limit SHALL be rejected. The identifier of the active preset SHALL be stored, together with a flag that tells whether the live state was changed after selection.

#### Scenario: Power cycle with a preset active
- **WHEN** preset "Song A" was selected, a control was then changed, and the pedal is power-cycled after the save completed
- **THEN** the pedal starts with the changed live state, reports "Song A" as active and marked modified, and the stored preset "Song A" is unchanged

#### Scenario: Preset limit reached
- **WHEN** 32 presets exist and another preset is saved under a new identifier
- **THEN** the save is rejected with an error and the stored document is unchanged

#### Scenario: Preset from an older effect schema
- **WHEN** a stored preset carries a lower effect schema version than the current settings type
- **THEN** the framework runs the effect's migration hook on that preset's effect settings when loading

### Requirement: Power-loss-safe saving
The framework SHALL keep two settings files and SHALL write each save to the file that does not hold the newest valid document, with the generation counter incremented. On load it SHALL use the valid document with the highest generation. A document is valid when it parses, its format version is supported and its payload CRC32 matches.

#### Scenario: Power loss during save
- **WHEN** power fails while a settings file is written
- **THEN** at the next boot the framework loads the other file, which holds the previous complete settings

#### Scenario: Normal load
- **WHEN** both files are valid with generations 41 and 42
- **THEN** the framework loads generation 42

### Requirement: Defaults on missing or invalid settings
When no valid settings document exists, the framework SHALL use default framework settings and the effect's default-constructed settings, SHALL log the reason, and SHALL write a fresh valid document on the next save.

#### Scenario: Empty partition 4
- **WHEN** partition 4 holds no settings files
- **THEN** the pedal boots with defaults and logs that no settings were found

### Requirement: Tolerant parsing
Deserialization SHALL ignore unknown keys and SHALL keep default values for missing keys, so settings written by an older or newer firmware still load. Out-of-range values SHALL be clamped to the declared range and logged.

#### Scenario: Newer firmware wrote an extra field
- **WHEN** a settings document contains a key the current settings type does not know
- **THEN** the document loads, the unknown key is ignored, and no error is raised

#### Scenario: Value out of range
- **WHEN** a control value in the document lies outside its declared range
- **THEN** the value is clamped to the nearest bound and a warning is logged

### Requirement: Deferred, coalesced writes
Saves SHALL happen on a non-audio core and SHALL be coalesced, so a burst of changes produces at most one write per 2 seconds. Pending changes SHALL be written before a reboot requested by the framework.

#### Scenario: Turning an encoder
- **WHEN** an encoder produces 50 value changes within one second
- **THEN** at most one settings write follows within 2 seconds of the last change

### Requirement: Logs on partition 4
The framework SHALL write log messages to a log file on partition 4, buffered in RAM and flushed by a non-audio core. The log SHALL rotate when it reaches a size limit, keeping one previous file. Code on the audio core SHALL only enqueue log messages, never write files.

#### Scenario: Log rotation
- **WHEN** the current log file reaches the size limit
- **THEN** it is renamed to the previous-log name, replacing any older one, and a new log file is started

#### Scenario: Log after a crash
- **WHEN** the pedal resets after a fault
- **THEN** the log messages flushed before the fault are still present on partition 4
