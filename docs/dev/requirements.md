# Requirements

This document describes the requirements for a template for effects pedal firmwares. The pedals are based on a Raspberry Pi Zero 2 WH, a Raspberry Pi Codec Zero and Circle-based firmware.

The firmware shall have an A/B update architecture with a single boot partition, using a lightweight primary bootloader (built with Circle) that chainloads the main kernel from either Partition A or Partition B based on a state file or flag.

Because the Raspberry Pi GPU bootloader only looks for kernel images (kernel8.img, kernel7l.img, etc.) on the first FAT32 boot partition, it isn't possible to natively tell the Raspberry Pi hardware to boot from a second or third partition without a small intermediary bootloader or dynamic config.txt swapping.

Using a dedicated bootloader is safer than rewriting config.txt during updates, because a power loss while writing to the boot partition can corrupt the FAT32 filesystem and brick the device.

The SD card shall have the following partitions:

- Partition 1 (FAT32 - Boot): Contains the Raspberry Pi firmware (start.elf, fixup.dat), config.txt, the small Circle bootloader (kernel8.img), and a tiny boot state (raw sector).
- Partition 2 (FAT32 - Slot A): Contains the primary application binary (app.bin).
- Partition 3 (FAT32 - Slot B): Contains the secondary/update application binary (app.bin).
- Partition 4 (FAT32 - Settings): Contains the persistent settings and logs, so updates never touch the saved state.

Write access to the partitions shall be restricted as follows:

- During normal operation, the pedal firmware shall only write to partition 4.
- During a firmware update, the new application binary shall be written to the inactive slot (partition 2 or 3). The active slot shall be switched by updating the boot state on partition 1 only after the new binary has been completely written and verified.
- The boot state shall be stored in a raw sector, redundantly and protected by a checksum, so that a power loss during the switch leaves either the old or the new slot bootable.

The default implementation of the effect in this template project shall be a simple passthrough. It shall be possible to define switches and rotary controls to adjust the effect for a specific song.

It shall be possible to attach the pedal to a computer via USB, so that it can be configured using an app and receive firmware updates. The settings shall be stored on partition 4 in JSON format. The specific effect implementation shall register a struct type that describes how the settings are serialized and deserialized. When the pedal boots, the framework shall read the settings and pass them to the effect implementation early in the boot process.

The code in this template project shall initialize the Raspberry Pi and the sound card before any code of the specific effect is called for the processing loop.

A true bypass shall be implemented using a relay and a soft-touch switch. That means the bypass state is triggered via software using a DPDT signal relay (like a TQ2-5V or G6K-2F). The relay acts as an electrically controlled mechanical switch. When unpowered, its internal contacts physically connect the input jack directly to the output jack. When the user presses a momentary footswitch connected to a GPIO pin, the Pi sends a signal (via a small transistor) to energize the relay, flipping the signal path through the Codec Zero.

Some effect implementations might need a display. This shall be taken into account in the design.
