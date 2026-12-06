# PedalTemplate

This is a project template for guitar effect pedals based on
Raspberry Pi Zero 2, Raspberry Pi Codec Zero and a Circle baremetal OS.

The firmware runs bare metal on [Circle](https://github.com/rsta2/circle)
through [circle-stdlib](https://github.com/smuehlst/circle-stdlib) and stores
its settings as JSON with [Glaze](https://github.com/stephenberry/glaze).
Requirements: [docs/dev/requirements.md](docs/dev/requirements.md).

## Repository layout

```
bootloader/          bootloader → kernel8.img
framework/           Circle-dependent framework, linked into app.bin
core/                Circle-free C++, tested on the host
effects/passthrough/ default effect
tests/               host unit tests (CMake + doctest)
tools/               toolchain setup, coverage check, SD image builder
external/            circle-stdlib and Glaze (git submodules)
toolchain/           compiler and Raspberry Pi firmware (not in git)
```

## Prerequisites

| Host | Supported |
|---|---|
| macOS on Apple silicon | yes |
| Linux x86_64, Linux aarch64 | yes |
| macOS on Intel, Windows | no (Arm publishes no matching compiler build) |

Tools: `git`, `curl`, `tar`, GNU `make`, CMake 3.20 or later, and a host C++
compiler with C++23 support for the unit tests and the image tool. On Linux,
also `xz`. `make image` needs [mtools](https://www.gnu.org/software/mtools/)
(Debian/Ubuntu: `apt install mtools`).

On macOS, circle-stdlib's `configure` needs a newer bash and GNU getopt than
macOS ships, and mtools comes from Homebrew too:

```sh
brew install bash gnu-getopt mtools
```

The Makefile finds bash and getopt through Homebrew; you don't need to change
your `PATH`.

## Getting started

```sh
git clone --recurse-submodules <repository-url>
cd PedalTemplate
make test          # host unit tests
make circle-stdlib # installs the toolchain on first use, then builds circle-stdlib
```

In an existing clone, fetch the submodules with
`git submodule update --init --recursive`.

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
| `make test` | Build and run the host unit tests |
| `make coverage` | Run the host tests and fail below 80 % line coverage of `core/` |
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
