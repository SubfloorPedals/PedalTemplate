## ADDED Requirements

### Requirement: Bootloader as primary kernel
The GPU firmware SHALL load the bootloader as `kernel8.img` from partition 1. The bootloader SHALL be a single-core Circle application whose only job is to select a slot, verify its image and chainload it.

#### Scenario: Power-on
- **WHEN** the pedal is powered on
- **THEN** the GPU firmware starts the bootloader, and the bootloader starts the application of the selected slot without user interaction

### Requirement: Redundant boot-state record
The boot state SHALL be stored as two copies of a fixed-size record, each in its own raw sector on partition 1, at least 4 MiB apart. Each record SHALL contain a magic number, a format version, a sequence number, the active slot, the previous slot, for each slot the image size and CRC32 of its `app.bin`, a trial flag, a remaining-attempts counter, and a CRC32 over all preceding fields.

#### Scenario: Record round-trip
- **WHEN** a record is encoded and then decoded
- **THEN** every field is preserved and the decoded record is reported valid

#### Scenario: Corrupted copy
- **WHEN** any byte of a stored copy differs from what was written
- **THEN** the CRC check fails and that copy is treated as invalid

### Requirement: Boot-state selection
The bootloader SHALL use the valid copy with the highest sequence number. If neither copy is valid it SHALL try slot A, then slot B, accepting any image that fits the size limit, and SHALL log that the boot state is missing.

#### Scenario: Both copies valid
- **WHEN** copy 0 has sequence 7 and copy 1 has sequence 8, both valid
- **THEN** the bootloader uses copy 1

#### Scenario: Newer copy torn by power loss
- **WHEN** copy 1 was being written with sequence 9 when power failed and its CRC no longer matches, and copy 0 is valid with sequence 8
- **THEN** the bootloader uses copy 0

#### Scenario: Both copies invalid
- **WHEN** neither copy passes its CRC check
- **THEN** the bootloader tries slot A first and slot B second

### Requirement: Power-loss-safe record update
Whoever writes the boot state SHALL write the new record, with sequence number incremented by one, over the copy that is not the current newest valid copy, and SHALL never overwrite the newest valid copy in the same operation.

#### Scenario: Alternating writes
- **WHEN** copy 0 is the newest valid copy and the boot state changes
- **THEN** the new record is written to copy 1 and copy 0 is left untouched

#### Scenario: Power loss during the write
- **WHEN** power fails at any moment while a boot-state copy is written
- **THEN** at the next power-on the bootloader finds at least one valid copy describing a bootable slot

### Requirement: Image verification before chainload
Before chainloading, the bootloader SHALL read `app.bin` from the selected slot and SHALL check that its size equals the recorded size, does not exceed the kernel size limit, and that its CRC32 equals the recorded CRC32. If the check fails it SHALL try the other slot with the same check.

#### Scenario: Valid image
- **WHEN** the active slot's `app.bin` matches its recorded size and CRC32
- **THEN** the bootloader chainloads it

#### Scenario: Corrupted active image
- **WHEN** the active slot's `app.bin` fails the CRC32 check and the other slot's image passes
- **THEN** the bootloader chainloads the other slot and logs the fallback

#### Scenario: No bootable slot
- **WHEN** neither slot passes verification
- **THEN** the bootloader reports the error on the UART and halts without configuring any GPIO, so the bypass relay stays unpowered

### Requirement: Bootloader leaves GPIOs untouched
The bootloader SHALL NOT configure any GPIO except the UART pins it uses for diagnostics, because relay, footswitch and LED pins are chosen by each effect and are unknown to it. It SHALL report every slot decision, fallback and error over the UART.

#### Scenario: Any boot
- **WHEN** the bootloader runs, whether it boots a slot or halts
- **THEN** every GPIO other than the UART pins stays in its reset state, and the decision is printed on the UART

### Requirement: Trial boot and rollback
When the boot-state trial flag is set, the bootloader SHALL decrement the remaining-attempts counter in a new boot-state record before chainloading and SHALL start the hardware watchdog. When the counter is already zero, the bootloader SHALL instead write a record that makes the previous slot active with the trial flag cleared, and SHALL boot the previous slot.

#### Scenario: First boot after update
- **WHEN** the trial flag is set with 3 attempts remaining
- **THEN** the bootloader writes a record with 2 attempts remaining, starts the watchdog and chainloads the new slot

#### Scenario: New firmware hangs
- **WHEN** the new slot never confirms and the watchdog resets the pedal on every attempt
- **THEN** after the attempts are used up the bootloader makes the previous slot active and boots it

### Requirement: Chainload handoff
The bootloader SHALL load the verified image into RAM and start it at the kernel load address using Circle's chainboot facility, so that the application starts as if the GPU firmware had loaded it.

#### Scenario: Application starts normally
- **WHEN** the bootloader chainloads a verified image
- **THEN** the application runs its normal Circle startup, including multi-core startup if it uses it
