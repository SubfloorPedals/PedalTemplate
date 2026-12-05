# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project status

Template project for guitar effect pedal firmware. **No source code, build system or tests exist yet**: the repo holds requirements and an OpenSpec scaffold only. When a build system is added, document its build, flash and test commands here.

Authoritative inputs:
- [docs/dev/requirements.md](docs/dev/requirements.md): firmware requirements (source of truth for design decisions).
- [docs/dev/knowledge_collection.md](docs/dev/knowledge_collection.md): reference links (Circle, Glaze, Codec Zero docs).

## Target platform

- Raspberry Pi Zero 2 WH (AArch64) + Raspberry Pi Codec Zero (audio HAT).
- Bare metal on [Circle](https://github.com/rsta2/circle) (C++), no Linux.
- Settings serialized as JSON; [Glaze](https://github.com/stephenberry/glaze) is the intended JSON library.

## Architecture (from requirements)

**Boot / A/B update.** The Pi GPU firmware only loads `kernel8.img` from the first FAT32 partition, so a small Circle-built bootloader on partition 1 chainloads `app.bin` from slot A or B based on a boot state.

| Partition | FS | Contents | Written by pedal |
|---|---|---|---|
| 1 Boot | FAT32 | `start.elf`, `fixup.dat`, `config.txt`, bootloader `kernel8.img`, boot state (raw sector) | only the boot-state switch at the end of an update |
| 2 Slot A | FAT32 | `app.bin` | only during update, when inactive |
| 3 Slot B | FAT32 | `app.bin` | only during update, when inactive |
| 4 Settings | FAT32 | settings JSON, logs | normal operation |

Invariants to preserve in any design or code:
- Normal operation writes partition 4 only. Never rewrite `config.txt` to switch slots.
- Update order: write new binary to inactive slot → verify → then switch boot state. Power loss at any step must leave a bootable slot.
- Boot state lives in a raw sector, stored redundantly with a checksum per copy (not a file on FAT32).

**Framework vs. effect split.** The framework initializes the Pi and the Codec Zero, reads settings from partition 4 and hands them to the effect early in boot, all before any effect code runs in the processing loop. An effect implementation:
- provides the audio processing (template default: passthrough);
- registers a struct type describing serialization/deserialization of its settings;
- declares its switches and rotary controls (per-song adjustments).

**USB.** Pedal connects to a computer via USB for configuration by a companion app and for firmware updates.

**True bypass.** Momentary footswitch on a GPIO → software toggles a DPDT signal relay (e.g. TQ2-5V, G6K-2F) via a transistor. Unpowered relay = input wired directly to output; energized = signal routed through the Codec Zero. So with no power the pedal is always in bypass.

**Display.** Optional per effect; keep the framework design open for one.

## Workflow: OpenSpec

Changes are planned with OpenSpec (`openspec/`, schema `spec-driven`). `openspec/specs/` and `openspec/changes/` are currently empty.
- `/opsx:propose` create a change (proposal, design, specs, tasks)
- `/opsx:explore` think through ideas before or during a change
- `/opsx:apply` implement a change's tasks
- `/opsx:update` revise a change's planning artifacts
- `/opsx:sync` merge delta specs into main specs
- `/opsx:archive` archive a completed change

Project context and per-artifact rules can be added to [openspec/config.yaml](openspec/config.yaml).

## Notes

- Directory is not a git repository yet.
- The make process shall check whether a toolchain is available. If there is none, the toolchain shall be downloaded and install in the subdirectory toolchain that is not committed and pushed.
