# PedalTemplate

PedalTemplate is a starting point for guitar effect pedals built on a
Raspberry Pi Zero 2 W and a Raspberry Pi Codec Zero. The firmware runs bare
metal, without Linux, on [Circle](https://github.com/rsta2/circle) through
[circle-stdlib](https://github.com/smuehlst/circle-stdlib), and stores its
settings as JSON with [Glaze](https://github.com/stephenberry/glaze).

The template provides:
- a framework that starts the Pi and the codec, runs audio on its own core,
  and handles controls, settings, presets, USB and firmware updates;
- a passthrough effect, which you replace with your own.

What the template gives a pedal:
- **True bypass.** A relay connects input to output while the pedal is
  unpowered, booting or bypassed. A momentary footswitch toggles the effect,
  with a click-free relay sequence.
- **Controls.** Switches, rotary encoders, and potentiometers on an MCP3008
  ADC. They are declared per effect and checked at build time.
- **Settings and presets.** Stored on the SD card, crash-safe, and edited
  over USB.
- **Safe updates.** A/B firmware slots, written over USB. New firmware runs
  on trial; if it does not run healthily, the pedal rolls back to the old
  firmware.
- **Optional display.** An SSD1306 OLED on I2C.

Requirements: [docs/dev/requirements.md](docs/dev/requirements.md).
Writing an effect: [docs/dev/effect-authoring.md](docs/dev/effect-authoring.md).
USB protocol: [docs/dev/usb-protocol.md](docs/dev/usb-protocol.md).

> **Status.** All firmware logic is unit-tested on the host, but nothing has
> been verified on the hardware yet; that is the OpenSpec change
> `hardware-tests`. Until then, treat these as provisional: the DA7212 codec
> register sequence, and the wiring below.

## Hardware

| Part | Notes |
|---|---|
| Raspberry Pi Zero 2 WH | Zero 2 W with soldered header |
| Raspberry Pi Codec Zero | Audio HAT: DA7212 codec, 3.5 mm AUX in and out |
| microSD card, 512 MB or larger | The image is 452 MiB |
| DPDT signal relay, 5 V coil, non-latching | TQ2-5V or G6K-2F-Y 5V |
| NPN transistor and flyback diode | e.g. 2N3904 or BC547, 1N4148 |
| Momentary footswitch (SPST, normally open) | Soft-touch stomp switch |
| Status LED and resistor | Optional |
| Input buffer | Op-amp or JFET buffer; see below |
| MCP3008 | Optional: 8-channel 10-bit ADC for potentiometers |
| Potentiometers (10 kΩ linear), rotary encoders, switches | Optional, as the effect declares |
| SSD1306 OLED, 128x64 or 128x32, I2C | Optional display |
| 9 V DC jack and a 5 V buck regulator (2 A or more) | Pedal power supply |
| 3.3 V USB-serial adapter | Optional: reads the log on the UART |

## Wiring

The GPIO numbers below are the passthrough effect's defaults
(`effects/passthrough/passthrough_effect.h`). Your effect declares its own,
and the build checks them (see
[effect authoring](docs/dev/effect-authoring.md#pin-assignment)).

The Codec Zero takes GPIO 0–3, 18–21, 23, 24 and 27. The framework keeps
GPIO 14/15 for the log UART (115200 baud, 8N1).

> **Reference wiring.** This is a starting point; it has not been verified on
> hardware yet.

### Signal path and relay

```mermaid
flowchart TB
    IN[Input jack] -->|"pole A: NC → COM"| OUT[Output jack]
    IN -.->|"pole B: NO → COM"| BUF["Input buffer<br/>(1 MΩ to ground at its input)"]
    GND[Ground] -->|"pole B: NC → COM"| BUF
    BUF --> AUXIN[Codec Zero AUX IN]
    AUXIN --> PI[Pi: effect]
    PI --> AUXOUT[Codec Zero AUX OUT]
    AUXOUT --> R["1 kΩ in series,<br/>100 kΩ to ground"]
    R -.->|"pole A: NO → COM"| OUT
```

Solid lines are the contacts of the unpowered relay (NC), dashed lines those
of the energized relay (NO). Pole A's common goes to the output jack, pole B's
common to the buffer input.

- **Unpowered relay** (NC contacts): the input jack connects straight to the
  output jack. Pole B grounds the buffer input. This is the state while
  unpowered, booting, bypassed, or after a fault.
- **Energized relay** (NO contacts): the signal goes through the buffer and
  the codec.
- **Pull-downs.** The 1 MΩ pull-down keeps the buffer input from floating
  while it switches; the 100 kΩ on the codec side discharges the output
  coupling. Both reduce switching pops. The firmware also mutes the codec and
  fades the audio around every relay switch.

**Relay driver** (GPIO 17):

```mermaid
flowchart TB
    GPIO[GPIO 17] --> RB[1 kΩ] -->|base| Q[NPN transistor]
    RB --- PD[100 kΩ to ground]
    V5[+5 V] --> COIL["Relay coil<br/>(1N4148 across it, cathode to +5 V)"]
    COIL -->|collector| Q
    Q -->|emitter| GND[Ground]
```

GPIO 17 is low with a pull-down from reset until the firmware drives it, so
the relay stays off while the Pi boots. The build rejects a relay GPIO
outside 9–27, the pins that reset to pull-down.

### Input buffer

The Codec Zero's AUX IN is a line input. A passive guitar pickup needs a
high-impedance load (about 1 MΩ), so put a unity-gain buffer between relay
pole B and AUX IN. One way to build it:
- a TL072 or similar op-amp as a voltage follower;
- a 1 MΩ bias resistor to a half-supply reference;
- AC coupling at the input and the output.

Power it from the pedal's 9 V supply. The template makes no assumption about
the circuit, as long as its output stays within the codec's line level.

### Footswitch (GPIO 5)

A momentary switch between GPIO 5 and ground. The firmware enables the
internal pull-up and debounces for 20 ms. The pedal toggles when the switch
closes. A switch held down at power-on counts only after it is released.

### Status LED (GPIO 22)

GPIO 22 ── 330 Ω to 1 kΩ ── LED anode; cathode to ground.

| LED | Meaning |
|---|---|
| Off | Bypassed |
| On | Effect engaged |
| Two short flashes per second | Audio fault: the pedal stays in bypass |
| Even 4 Hz blinking | Firmware update in progress |

### MCP3008 and potentiometers (SPI0)

| MCP3008 pin | Connect to |
|---|---|
| VDD, VREF | 3.3 V |
| AGND, DGND | Ground |
| CLK | GPIO 11 (SPI0 SCLK) |
| DOUT | GPIO 9 (SPI0 MISO) |
| DIN | GPIO 10 (SPI0 MOSI) |
| CS/SHDN | GPIO 8 (CE0) or GPIO 7 (CE1) |
| CH0–CH7 | Potentiometer wipers |

- **Potentiometers.** Wire each 10 kΩ linear pot between 3.3 V and ground,
  with the wiper on a channel. A 100 nF capacitor from each channel to ground
  helps against noise.
- **SPI0 pins.** While an MCP3008 is declared, GPIO 7–11 belong to SPI0.

### Encoders and switches

Encoder contacts A and B and switch contacts go to ground; the firmware
enables the internal pull-ups. Free GPIOs: 4, 6, 12, 13, 16, 25, 26, plus 7
when no MCP3008 or SPI display uses SPI0.

### Display (optional)

An SSD1306 module goes on the HAT header's I2C pins, which it shares with the
codec:
- 3.3 V and ground;
- SDA to GPIO 2, SCL to GPIO 3;
- I2C address 0x3C by default.

With a display declared, the I2C bus runs at 400 kHz.

### Power

- **Supply.** Feed the pedal from a 9 V DC jack. A buck regulator makes 5 V
  for the Pi (header pins 2 and 4) and the relay coil.
- **USB port.** The USB link uses the Pi's USB data port, not PWR IN. On the
  Pi Zero, that port's 5 V is connected to the board's 5 V rail. With a
  pedal supply of its own, use a USB cable or adapter without the 5 V line,
  so the computer and the regulator do not feed each other.

## Prerequisites

| Host | Supported |
|---|---|
| macOS on Apple silicon | yes |
| Linux x86_64, Linux aarch64 | yes |
| macOS on Intel, Windows | no (Arm publishes no matching compiler build) |

Tools: `git`, `curl`, `tar`, GNU `make`, CMake 3.20 or later, and a host C++
compiler with C++23 support for the unit tests and the image tool. On Linux,
also `xz`. `make image` needs [mtools](https://www.gnu.org/software/mtools/)
(Debian/Ubuntu: `apt install mtools`). The USB bench tool needs Python 3 and
pyserial (`pip install pyserial`).

On macOS, circle-stdlib's `configure` needs a newer bash and GNU getopt than
macOS ships, and mtools comes from Homebrew too:

```sh
brew install bash gnu-getopt mtools
```

The Makefile finds bash and getopt through Homebrew; you don't need to change
your `PATH`.

## Build

```sh
git clone --recurse-submodules <repository-url>
cd PedalTemplate
make test                       # host unit tests
make app EFFECT=passthrough     # build/app/passthrough/app.bin
make image                      # build/pedal.img: bootloader, firmware, both slots
```

- **First build.** The first firmware build downloads the pinned toolchain
  and builds circle-stdlib (see [Toolchain](#toolchain)); that takes a while.
- **Submodules.** In an existing clone, fetch them with
  `git submodule update --init --recursive`.
- **Another effect.** `make image EFFECT=<name>` builds the image for the
  effect in `effects/<name>/`.

## Flash

`build/pedal.img` is a complete SD card:
- partition 1: Raspberry Pi firmware, `config.txt`, the bootloader and the
  boot state;
- partitions 2 and 3: the firmware in slots A and B;
- partition 4: settings and logs.

Write it to the card as a whole, never file by file. Either use
[Raspberry Pi Imager](https://www.raspberrypi.com/software/) ("Use custom"),
or use `dd`.

> **Warning.** `dd` overwrites the target device without asking. Check the
> device name twice: a wrong one erases another disk.

macOS:

```sh
diskutil list                          # find the card, e.g. /dev/disk4
diskutil unmountDisk /dev/disk4
sudo dd if=build/pedal.img of=/dev/rdisk4 bs=4m
diskutil eject /dev/disk4
```

Linux:

```sh
lsblk                                  # find the card, e.g. /dev/sdb
sudo dd if=build/pedal.img of=/dev/sdb bs=4M conv=fsync status=progress
```

Flashing the image again resets the settings and presets.

## Configure and update over USB

Connect the Pi's USB data port to the computer. The pedal shows up as a USB
serial port: `/dev/cu.usbmodem*` on macOS, `/dev/ttyACM*` on Linux. The
bench tool `tools/pedal_link.py` talks to it:

```sh
tools/pedal_link.py /dev/cu.usbmodem1101 info
tools/pedal_link.py /dev/cu.usbmodem1101 settings-get > settings.json
tools/pedal_link.py /dev/cu.usbmodem1101 settings-put settings.json
tools/pedal_link.py /dev/cu.usbmodem1101 controls
tools/pedal_link.py /dev/cu.usbmodem1101 presets list
tools/pedal_link.py /dev/cu.usbmodem1101 log -o pedal.log
```

`framework.bypass.powerOn` in the settings picks the state at power-on:
- `last` (default): the state saved last;
- `bypassed`;
- `engaged`.

**Firmware update.** Pass the new `app.bin` and its version:

```sh
make app EFFECT=passthrough
tools/pedal_link.py /dev/cu.usbmodem1101 update build/app/passthrough/app.bin 1.1.0
```

The update runs in these steps:
1. The pedal switches to bypass.
2. It writes the image to the inactive slot, reads it back and checks its
   SHA-256.
3. Only then does it switch the boot state and reboot.
4. The new firmware runs on trial. It confirms itself after 10 s of healthy
   audio.

If it hangs or its audio fails, the watchdog resets the pedal. After three
failed attempts, the bootloader goes back to the previous slot. A power cut at
any point leaves a bootable slot. `update-status` shows both slots, their
versions and the last result.

The protocol is documented in [docs/dev/usb-protocol.md](docs/dev/usb-protocol.md)
for companion apps.

## Repository layout

```
bootloader/          bootloader → kernel8.img (partition 1), picks slot A or B
framework/           Circle-dependent framework, linked into app.bin
core/                Circle-free C++, tested on the host
effects/passthrough/ default effect; copy it to start your own
tests/               host unit tests (CMake + doctest)
tools/               toolchain setup, coverage check, SD image builder, USB bench tool
docs/dev/            requirements, effect authoring, USB protocol, licensing, codec notes
openspec/            design and specifications (OpenSpec)
external/            circle-stdlib and Glaze (git submodules)
toolchain/           compiler and Raspberry Pi firmware (not in git)
```

## Toolchain

`tools/setup-toolchain.sh` downloads everything the firmware build needs from
outside the repository and installs it into one toolchain directory:

```
$PEDAL_TOOLCHAIN/
  gcc-aarch64/          Arm GNU Toolchain, aarch64-none-elf
  rpi-firmware/<tag>/   bootcode.bin, start.elf, fixup.dat, bcm2710-rpi-zero-2-w.dtb
```

- **`PEDAL_TOOLCHAIN`** selects the directory. The default is `toolchain/` at
  the repository root, which git ignores. Point it at a shared directory to use
  one installation for several checkouts:
  `export PEDAL_TOOLCHAIN=$HOME/.cache/pedal-toolchain`.
- **Pinned versions.** [`tools/toolchain.lock`](tools/toolchain.lock) names the
  compiler release, the Raspberry Pi firmware release tag and a SHA-256 for
  every file. The script refuses to install anything whose checksum differs.
- **Reruns.** Running the script again with an unchanged lock file downloads
  nothing. A missing or altered file is fetched again.
- **Check only.** `tools/setup-toolchain.sh --check` downloads nothing and exits
  with status 1 if anything is missing or does not match the lock file.

You rarely call the script yourself: every make target that needs the
toolchain runs it first (`make toolchain` runs only that step). The build uses
the compiler from the toolchain directory, never one from your `PATH`.

To upgrade the compiler or the firmware, change the version and all checksums
of that group in `tools/toolchain.lock`, run `make toolchain`, then retest boot
and audio.

## Make targets

| Target | Does |
|---|---|
| `make toolchain` | Install or verify the pinned compiler and Raspberry Pi firmware |
| `make circle-stdlib` | Configure circle-stdlib (`RASPPI=3`, AArch64) and build it |
| `make bootloader` | Build the bootloader `bootloader/kernel8.img` |
| `make app EFFECT=passthrough` | Build `build/app/<effect>/app.bin` for an effect; fails above `KERNEL_MAX_SIZE` |
| `make image` | Build the SD card image `build/pedal.img` from the bootloader and `app.bin` (`APP_BIN=<file>` picks another app image) |
| `make spike` | Build the Codec Zero bring-up spike as an SD card folder ([docs/dev/codec-zero.md](docs/dev/codec-zero.md)) |
| `make test` | Build and run the host unit tests and the negative compile tests |
| `make coverage` | Run the host tests and fail below 80 % line coverage of `core/` |
| `make lint` | clang-format check and clang-tidy (`make format` reformats) |
| `make clean` | Remove `build/` (except the bootloader's circle-stdlib tree) |
| `make distclean` | Also remove circle-stdlib's build and configuration |

## License

The sources of this template are licensed under the
[Apache License 2.0](LICENSE).

Circle and circle-stdlib are licensed under the GPL-3.0, and every firmware
binary (`kernel8.img`, `app.bin`) links against them. A distributed firmware
binary is therefore a combined work under the GPL-3.0: whoever distributes one
must offer its complete corresponding source, including the effect's code.
[NOTICE](NOTICE) lists all third-party components and their licenses.

What this means for effect authors, and how to get USB IDs for a pedal you
ship: [docs/dev/licensing.md](docs/dev/licensing.md).
