# SPDX-License-Identifier: Apache-2.0
#
# Top-level build of the PedalTemplate firmware.
#
#   make toolchain      install/verify the pinned compiler and Pi firmware
#   make circle-stdlib  configure and build circle-stdlib (Circle, newlib)
#   make bootloader     build kernel8.img
#   make app            build app.bin for EFFECT (default: passthrough)
#   make image          build the SD card image
#   make spike          Codec Zero bring-up spike as an SD card folder
#                       (SPIKE_CLOCK=codec-master|pi-master,
#                        SPIKE_TEST=probe|codec-loopback|tone|pi-loopback)
#   make test           build and run the host unit tests (ASan + UBSan)
#   make coverage       host tests with line coverage of core/ (>= 80 %)
#   make lint           clang-format check and clang-tidy over the C/C++ sources
#   make format         reformat the C/C++ sources with clang-format
#   make clean          remove build outputs (keeps toolchain/, circle-stdlib)
#   make distclean      clean, plus circle-stdlib's build and configuration
#
# Works with GNU make 3.81 (the macOS default) and later.

REPO_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

# Toolchain directory (design D15). Override to share one installation.
PEDAL_TOOLCHAIN ?= $(REPO_ROOT)/toolchain
export PEDAL_TOOLCHAIN

LOCK_FILE    := $(REPO_ROOT)/tools/toolchain.lock
FIRMWARE_TAG := $(shell awk '$$1 == "firmware-tag" { print $$2 }' $(LOCK_FILE))
FIRMWARE_DIR := $(PEDAL_TOOLCHAIN)/rpi-firmware/$(FIRMWARE_TAG)
PREFIX64     := $(PEDAL_TOOLCHAIN)/gcc-aarch64/bin/aarch64-none-elf-

# Single source of truth for the image size limit: core/include/pedal/limits.h
KERNEL_MAX_SIZE_MB := $(shell sed -n 's/^inline constexpr std::uint32_t kKernelMaxSizeMb = \([0-9][0-9]*\);.*/\1/p' \
                        $(REPO_ROOT)/core/include/pedal/limits.h)
ifeq ($(KERNEL_MAX_SIZE_MB),)
$(error could not read kKernelMaxSizeMb from core/include/pedal/limits.h)
endif

EFFECT ?= passthrough

# circle-stdlib (Circle + newlib + libstdc++) for the Pi Zero 2 W: RASPPI=3,
# AArch64 (implied by the aarch64 compiler). The configure arguments are
# remembered in a stamp file; configure runs again only when they change.
CIRCLE_STDLIB         := $(REPO_ROOT)/external/circle-stdlib
STDLIB_CONFIGURE_ARGS := -r 3 -p $(PREFIX64) --kernel-max-size $(KERNEL_MAX_SIZE_MB)
STDLIB_STAMP          := $(CIRCLE_STDLIB)/.pedal-configure-args

# circle-stdlib's configure needs bash >= 4 and GNU getopt. macOS ships
# neither; Homebrew's bash and gnu-getopt provide them.
ifeq ($(shell uname -s),Darwin)
BREW_PREFIX := $(shell brew --prefix 2>/dev/null || echo /opt/homebrew)
STDLIB_PATH := $(BREW_PREFIX)/opt/gnu-getopt/bin:$(BREW_PREFIX)/bin:$(PATH)
else
STDLIB_PATH := $(PATH)
endif
STDLIB_ENV := env PATH="$(STDLIB_PATH)"

BUILD_DIR          ?= $(REPO_ROOT)/build
HOST_BUILD_DIR     := $(BUILD_DIR)/host
COVERAGE_BUILD_DIR := $(BUILD_DIR)/coverage

# Codec Zero bring-up spike (task group 2). Its log goes to the PL011 UART on
# GPIO 14/15 (115200 baud); SPIKE_LOGDEV=tty1 logs to HDMI instead.
SPIKE_DIR    := $(REPO_ROOT)/spikes/codec-zero
SPIKE_SDCARD := $(BUILD_DIR)/spike-codec-zero/sdcard
SPIKE_CLOCK  ?= codec-master
SPIKE_TEST   ?= tone
SPIKE_LOGDEV ?= ttyS1

CMAKE ?= cmake
CTEST ?= ctest

# clang-format and clang-tidy: from PATH, else Homebrew's LLVM on macOS.
CLANG_FORMAT ?= $(shell command -v clang-format 2>/dev/null || echo $(BREW_PREFIX)/opt/llvm/bin/clang-format)
CLANG_TIDY   ?= $(shell command -v clang-tidy 2>/dev/null || echo $(BREW_PREFIX)/opt/llvm/bin/clang-tidy)

# Our C/C++ sources (never external/ or toolchain/).
SOURCE_DIRS  := $(wildcard $(addprefix $(REPO_ROOT)/,bootloader core effects framework spikes tests tools))
CXX_SOURCES  := $(shell find $(SOURCE_DIRS) -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.h' -o -name '*.hpp' \))
# clang-tidy needs compile commands; for now only the host build provides them.
# Headers are checked through the files that include them (.clang-tidy).
TIDY_SOURCES := $(filter $(REPO_ROOT)/core/% $(REPO_ROOT)/tests/%,$(filter %.c %.cpp,$(CXX_SOURCES)))

.PHONY: all help toolchain circle-stdlib bootloader app image spike test coverage lint format clean distclean

all: image

help:
	@sed -n 's/^#   //p' $(firstword $(MAKEFILE_LIST))

# Installs what is missing, verifies everything; a no-op when up to date.
toolchain:
	@$(REPO_ROOT)/tools/setup-toolchain.sh

circle-stdlib: toolchain
	@$(STDLIB_ENV) bash -c '[ "$${BASH_VERSINFO[0]}" -ge 4 ]' || \
	    { echo "circle-stdlib needs bash >= 4 (macOS: brew install bash)" >&2; exit 1; }
	@$(STDLIB_ENV) getopt --test >/dev/null 2>&1; [ $$? -eq 4 ] || \
	    { echo "circle-stdlib needs GNU getopt (macOS: brew install gnu-getopt)" >&2; exit 1; }
	@if [ "$$(cat $(STDLIB_STAMP) 2>/dev/null)" != "$(STDLIB_CONFIGURE_ARGS)" ]; then \
	    echo "circle-stdlib: configure $(STDLIB_CONFIGURE_ARGS)"; \
	    rm -f $(STDLIB_STAMP); \
	    cd $(CIRCLE_STDLIB) && $(STDLIB_ENV) bash ./configure $(STDLIB_CONFIGURE_ARGS) >/dev/null && \
	    echo "$(STDLIB_CONFIGURE_ARGS)" > $(STDLIB_STAMP); \
	fi
	@# MAKEINFO=true: git checkouts can make newlib's .texi look newer than its
	@# .info files, which would otherwise require texinfo.
	$(STDLIB_ENV) $(MAKE) -C $(CIRCLE_STDLIB) MAKEINFO=true

bootloader: circle-stdlib
	@echo "bootloader: not implemented yet"

app: circle-stdlib
	@echo "app ($(EFFECT)): not implemented yet"

image: bootloader app
	@echo "image: not implemented yet"

# Copy the contents of $(SPIKE_SDCARD) to a FAT32-formatted SD card.
spike: circle-stdlib
	$(STDLIB_ENV) $(MAKE) -C $(SPIKE_DIR)
	rm -rf $(SPIKE_SDCARD)
	mkdir -p $(SPIKE_SDCARD)
	cp $(FIRMWARE_DIR)/* $(SPIKE_SDCARD)/
	cp $(CIRCLE_STDLIB)/libs/circle/boot/config64.txt $(SPIKE_SDCARD)/config.txt
	cp $(SPIKE_DIR)/kernel8.img $(SPIKE_SDCARD)/
	echo "logdev=$(SPIKE_LOGDEV) clock=$(SPIKE_CLOCK) test=$(SPIKE_TEST)" > $(SPIKE_SDCARD)/cmdline.txt
	@echo "spike: SD card files in $(SPIKE_SDCARD)"

test:
	$(CMAKE) -S $(REPO_ROOT)/tests -B $(HOST_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug -DPEDAL_SANITIZE=ON
	$(CMAKE) --build $(HOST_BUILD_DIR) --parallel
	$(CTEST) --test-dir $(HOST_BUILD_DIR) --output-on-failure

coverage:
	$(CMAKE) -S $(REPO_ROOT)/tests -B $(COVERAGE_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug -DPEDAL_COVERAGE=ON -DPEDAL_SANITIZE=OFF
	$(CMAKE) --build $(COVERAGE_BUILD_DIR) --parallel
	$(CMAKE) --build $(COVERAGE_BUILD_DIR) --target coverage

lint:
	$(CMAKE) -S $(REPO_ROOT)/tests -B $(HOST_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug -DPEDAL_SANITIZE=ON >/dev/null
	$(CLANG_FORMAT) --dry-run --Werror $(CXX_SOURCES)
	$(CLANG_TIDY) -p $(HOST_BUILD_DIR) --quiet $(TIDY_SOURCES)

format:
	$(CLANG_FORMAT) -i $(CXX_SOURCES)

clean:
	rm -rf $(BUILD_DIR)
	-@[ -f $(CIRCLE_STDLIB)/Config.mk ] && $(MAKE) -C $(SPIKE_DIR) clean >/dev/null

distclean: clean
	-$(STDLIB_ENV) $(MAKE) -C $(CIRCLE_STDLIB) mrproper
	rm -f $(STDLIB_STAMP)
