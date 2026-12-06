## ADDED Requirements

### Requirement: Four-partition MBR layout
The SD card SHALL use an MBR partition table with exactly four primary FAT32 partitions in this order: 1 Boot, 2 Slot A, 3 Slot B, 4 Settings. Each partition SHALL start on a 4 MiB boundary. The partition sizes SHALL be fixed: 64 MiB for Boot, 64 MiB for Slot A, 64 MiB for Slot B and 256 MiB for Settings. Neither the image tool nor the firmware SHALL grow partition 4 to fill the card.

#### Scenario: Image tool creates the layout
- **WHEN** the SD image tool builds a card image
- **THEN** the image contains an MBR with four primary FAT32 partitions in the order Boot, Slot A, Slot B, Settings, each starting at an offset that is a multiple of 4 MiB, with sizes 64, 64, 64 and 256 MiB

#### Scenario: Larger card
- **WHEN** the image is written to a 32 GB card and the pedal boots
- **THEN** partition 4 is still 256 MiB and the rest of the card stays unallocated

#### Scenario: Unexpected layout at boot
- **WHEN** the bootloader or the framework finds fewer than four partitions or a non-FAT32 partition in slots 1 to 4
- **THEN** it logs the fault where possible and SHALL NOT write to any partition

### Requirement: Partition contents
Partition 1 SHALL contain the Raspberry Pi firmware files the Pi Zero 2 W needs (`bootcode.bin`, `start.elf`, `fixup.dat`, `bcm2710-rpi-zero-2-w.dtb`), `config.txt` and the bootloader `kernel8.img`, plus the boot-state record in raw sectors that belong to no file. Partitions 2 and 3 SHALL each contain one application image named `app.bin`. Partition 4 SHALL contain the settings files and log files.

#### Scenario: Fresh image contents
- **WHEN** a freshly built card image is mounted on a host computer
- **THEN** partition 1 holds `bootcode.bin`, `start.elf`, `fixup.dat`, `bcm2710-rpi-zero-2-w.dtb`, `config.txt` and `kernel8.img`, partitions 2 and 3 each hold `app.bin`, and partition 4 holds a default settings file

#### Scenario: Boot state is not a file
- **WHEN** the files of partition 1 are listed
- **THEN** no file represents the boot state, and the boot-state sectors lie inside the FAT32 reserved region of partition 1

### Requirement: Pinned Raspberry Pi firmware
The image tool SHALL take the Raspberry Pi firmware files for partition 1 only from the toolchain directory, where they were downloaded from the `boot/` folder of the `raspberrypi/firmware` GitHub repository at the release tag pinned in the repository's toolchain lock file. The image tool SHALL verify each file's SHA-256 against the lock file before copying it.

#### Scenario: Firmware installed
- **WHEN** the toolchain setup has installed the pinned firmware and `make image` runs
- **THEN** partition 1 receives exactly those files, byte-for-byte equal to the pinned release

#### Scenario: Firmware missing or altered
- **WHEN** a firmware file is missing from the toolchain directory or its SHA-256 differs from the lock file
- **THEN** the image build fails with a message that names the file and tells the user to run the toolchain setup

### Requirement: Write access in normal operation
During normal operation the firmware SHALL write only to partition 4. All writes to the SD card SHALL pass through a single write policy that rejects any write outside the partitions allowed in the current mode.

#### Scenario: Settings saved during normal operation
- **WHEN** the framework saves settings or appends to a log in normal operation
- **THEN** the write lands on partition 4 and no sector of partitions 1, 2 or 3 changes

#### Scenario: Forbidden write is rejected
- **WHEN** any code requests a write to partition 1, 2 or 3 while no update is in progress
- **THEN** the write policy rejects the write, returns an error and logs the attempt

### Requirement: Write access during an update
While a firmware update transfers a new image, from the update's start until the boot state is switched to the new slot or the update is aborted, the firmware SHALL be allowed to write the inactive slot partition and the boot-state sectors of partition 1, in addition to partition 4. While new firmware runs on trial, until it confirms a healthy boot, it SHALL be allowed to write only partition 4 and the boot-state sectors, and SHALL NOT write either slot partition, so that the rollback target stays intact. In neither phase SHALL the firmware write the active slot partition or any file on partition 1.

#### Scenario: Update writes only the inactive slot
- **WHEN** an update is in progress and slot A is active
- **THEN** writes to partition 3 are allowed and writes to partition 2 are rejected

#### Scenario: Firmware on trial cannot overwrite its rollback target
- **WHEN** new firmware in slot B runs on trial and any code requests a write to partition 2, which holds the previous firmware
- **THEN** the write policy rejects the write, while writes to partition 4 and the boot-state sectors are still allowed

#### Scenario: config.txt is never rewritten
- **WHEN** an update switches the active slot
- **THEN** `config.txt` and every other file on partition 1 remain byte-for-byte unchanged

### Requirement: Bootloader write access
The bootloader SHALL write only the boot-state sectors of partition 1, and only to record trial-boot bookkeeping or a rollback. It SHALL NOT write to any file system.

#### Scenario: Normal boot without trial
- **WHEN** the bootloader starts a confirmed slot
- **THEN** it writes nothing to the SD card
