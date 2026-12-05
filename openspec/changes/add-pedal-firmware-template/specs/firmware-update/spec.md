## ADDED Requirements

### Requirement: Update session over USB
The pedal SHALL accept a firmware update over the USB link as a session made of begin (image size, SHA-256, version), data chunks with offsets, and commit. Only one update session SHALL be active at a time. The pedal SHALL reject a begin request whose size exceeds the kernel size limit.

#### Scenario: Begin accepted
- **WHEN** the host sends begin with a size within the limit and no session is active
- **THEN** the pedal accepts it, reports which slot will be written, and the update is in progress

#### Scenario: Image too large
- **WHEN** the host sends begin with a size above the kernel size limit
- **THEN** the pedal rejects it with an error and writes nothing

#### Scenario: Out-of-order chunk
- **WHEN** a chunk arrives whose offset is not the next expected offset
- **THEN** the pedal rejects the chunk and reports the expected offset so the host can resume

### Requirement: Write only to the inactive slot
The update SHALL write the new image as `app.bin` on the inactive slot partition. The active slot SHALL stay untouched throughout.

#### Scenario: Slot B active
- **WHEN** slot B is active and an update runs
- **THEN** the new image is written to partition 2 and partition 3 is not written

### Requirement: Bypass during update
The framework SHALL put the pedal into bypass for the duration of an update session, so the guitar signal keeps passing while audio processing is paused.

#### Scenario: Update starts while engaged
- **WHEN** an update begins while the effect is engaged
- **THEN** the relay switches to bypass before the first chunk is written

### Requirement: Verify before switch
After the last chunk, the pedal SHALL flush the file, read `app.bin` back from the SD card, compute its SHA-256 and compare it with the value from begin. The boot state SHALL be switched only if the values match.

#### Scenario: Verification passes
- **WHEN** the read-back SHA-256 matches
- **THEN** the pedal writes a boot-state record that makes the new slot active, records the old slot as previous, stores the new image's size and CRC32, sets the trial flag with 3 attempts, and reports success

#### Scenario: Verification fails
- **WHEN** the read-back SHA-256 does not match
- **THEN** the pedal leaves the boot state unchanged, reports the failure and ends the session

### Requirement: Power loss at any update step
A power loss at any step of an update SHALL leave the pedal bootable from a slot whose image passes verification.

#### Scenario: Power loss while writing the image
- **WHEN** power fails while chunks are written to the inactive slot
- **THEN** the next boot starts the unchanged active slot

#### Scenario: Power loss while switching the boot state
- **WHEN** power fails while the new boot-state record is written
- **THEN** the next boot starts either the old slot or the new slot, and both pass verification

### Requirement: Abort
The host SHALL be able to abort an update session. A session SHALL also be aborted when the USB link is lost or no data arrives for 30 seconds. An aborted session SHALL leave the boot state unchanged.

#### Scenario: Cable unplugged mid-update
- **WHEN** the USB cable is removed during the data phase
- **THEN** the session ends, the boot state is unchanged and the pedal returns to its previous bypass state

### Requirement: Reboot and trial confirmation
After a successful switch the pedal SHALL reboot into the new slot on host request or after reporting success. The new firmware SHALL confirm the trial by writing a boot-state record with the trial flag cleared once framework startup has completed and audio processing has run for at least 10 seconds without a fault. Until it confirms, it SHALL keep feeding the watchdog only while healthy.

#### Scenario: Healthy new firmware
- **WHEN** the new firmware completes startup and processes audio for 10 seconds
- **THEN** it writes a boot-state record with the trial flag cleared and the update is complete

#### Scenario: Faulty new firmware
- **WHEN** the new firmware fails during startup
- **THEN** it does not confirm, the watchdog resets the pedal, and the bootloader's trial logic eventually restores the previous slot

### Requirement: Update status reporting
The pedal SHALL report the active slot, the version of each slot's image, whether a trial is pending, and the result of the last update when the host asks.

#### Scenario: Host queries after rollback
- **WHEN** a trial ended in rollback and the host asks for status
- **THEN** the pedal reports the previous slot as active and the last update result as rolled back
