# SPDX-License-Identifier: Apache-2.0
#
# Top-level build of the PedalTemplate firmware.
#
#   make toolchain      install/verify the pinned compiler and Pi firmware
#   make circle-stdlib  configure and build circle-stdlib (Circle, newlib)
#   make bootloader     build kernel8.img (own single-core circle-stdlib tree)
#   make app            build app.bin for EFFECT (default: passthrough)
#   make image          build the SD card image build/pedal.img
#                       (APP_BIN=<file> overrides the app image; needs mtools)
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
# remembered in a stamp file; configure runs again only when they change,
# after a mrproper, as neither newlib nor Circle rebuild on changed defines.
# The app's tree is built multi-core (ARM_ALLOW_MULTI_CORE, design D6), the
# bootloader's single-core with the base arguments.
CIRCLE_STDLIB         := $(REPO_ROOT)/external/circle-stdlib
STDLIB_BASE_ARGS      := -r 3 -p $(PREFIX64) --kernel-max-size $(KERNEL_MAX_SIZE_MB)
STDLIB_CONFIGURE_ARGS := $(STDLIB_BASE_ARGS) -o ARM_ALLOW_MULTI_CORE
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
TOOLS_BUILD_DIR    := $(BUILD_DIR)/tools

# SD card image (task group 11): tools/mkimage/mkimage.sh with the host
# helper pedal_image, built from the host CMake project without sanitizers.
IMAGE            := $(BUILD_DIR)/pedal.img
APP_BIN          ?= $(BUILD_DIR)/app/$(EFFECT)/app.bin
PEDAL_IMAGE_TOOL := $(TOOLS_BUILD_DIR)/pedal_image

# The bootloader needs a single-core Circle (EnableChainBoot refuses
# multi-core), the app a multi-core one, and ARM_ALLOW_MULTI_CORE is compiled
# into the library. The bootloader therefore builds against its own copy of
# circle-stdlib: the submodule's tracked files, copied again whenever the
# submodule revision changes, configured without ARM_ALLOW_MULTI_CORE (design D4).
BOOT_STDLIB_NAME    := circle-stdlib-boot
BOOT_STDLIB         := $(BUILD_DIR)/$(BOOT_STDLIB_NAME)
BOOT_SOURCE_STAMP   := $(BOOT_STDLIB)/.pedal-source
BOOT_STDLIB_STAMP   := $(BOOT_STDLIB)/.pedal-configure-args
BOOT_CONFIGURE_ARGS := $(STDLIB_BASE_ARGS)

# Application (task group 12): framework/ plus effects/$(EFFECT)/ and core/,
# built out of tree by framework/Makefile, one directory per effect so that
# objects of another effect never mix in.
APP_BUILD_DIR := $(BUILD_DIR)/app/$(EFFECT)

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
# The bootloader build copies FatFs sources from Circle into bootloader/fatfs;
# they are not ours to format.
CXX_SOURCES  := $(shell find $(SOURCE_DIRS) -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.h' -o -name '*.hpp' \) \
                  ! -path '*/bootloader/fatfs/ff.[ch]' ! -path '*/bootloader/fatfs/diskio.h')
# clang-tidy needs compile commands; for now only the host build provides them.
# Headers are checked through the files that include them (.clang-tidy).
# The negative compile tests are meant not to compile.
TIDY_SOURCES := $(filter-out $(REPO_ROOT)/tests/compile_fail/%, \
                  $(filter $(REPO_ROOT)/core/% $(REPO_ROOT)/tests/% $(REPO_ROOT)/tools/%,$(filter %.c %.cpp,$(CXX_SOURCES))))

.PHONY: all help toolchain stdlib-tools circle-stdlib circle-stdlib-boot bootloader app image \
        image-tool spike test coverage lint format clean distclean

all: image

help:
	@sed -n 's/^#   //p' $(firstword $(MAKEFILE_LIST))

# Installs what is missing, verifies everything; a no-op when up to date.
toolchain:
	@$(REPO_ROOT)/tools/setup-toolchain.sh

# Host tools circle-stdlib's configure needs.
stdlib-tools: toolchain
	@$(STDLIB_ENV) bash -c '[ "$${BASH_VERSINFO[0]}" -ge 4 ]' || \
	    { echo "circle-stdlib needs bash >= 4 (macOS: brew install bash)" >&2; exit 1; }
	@$(STDLIB_ENV) getopt --test >/dev/null 2>&1; [ $$? -eq 4 ] || \
	    { echo "circle-stdlib needs GNU getopt (macOS: brew install gnu-getopt)" >&2; exit 1; }

circle-stdlib: stdlib-tools
	@if [ ! -f $(CIRCLE_STDLIB)/Config.mk ] || \
	   [ "$$(cat $(STDLIB_STAMP) 2>/dev/null)" != "$(STDLIB_CONFIGURE_ARGS)" ]; then \
	    echo "circle-stdlib: configure $(STDLIB_CONFIGURE_ARGS)"; \
	    rm -f $(STDLIB_STAMP); \
	    if [ -f $(CIRCLE_STDLIB)/Config.mk ]; then \
	        $(STDLIB_ENV) $(MAKE) -C $(CIRCLE_STDLIB) mrproper >/dev/null 2>&1; \
	    fi; \
	    cd $(CIRCLE_STDLIB) && $(STDLIB_ENV) bash ./configure $(STDLIB_CONFIGURE_ARGS) >/dev/null && \
	    echo "$(STDLIB_CONFIGURE_ARGS)" > $(STDLIB_STAMP); \
	fi
	@# MAKEINFO=true: git checkouts can make newlib's .texi look newer than its
	@# .info files, which would otherwise require texinfo.
	$(STDLIB_ENV) $(MAKE) -C $(CIRCLE_STDLIB) MAKEINFO=true

# The bootloader's own circle-stdlib tree (see BOOT_STDLIB). The copy takes
# the working tree of every tracked file, so local edits in the submodule come
# along; a new submodule revision replaces the whole tree.
circle-stdlib-boot: stdlib-tools
	@source="$$(git -C $(CIRCLE_STDLIB) rev-parse HEAD) $$(git -C $(CIRCLE_STDLIB) submodule status --recursive | awk '{ print $$1 }' | tr '\n' ' ')"; \
	if [ "$$(cat $(BOOT_SOURCE_STAMP) 2>/dev/null)" != "$$source" ]; then \
	    echo "circle-stdlib-boot: copy $(CIRCLE_STDLIB) to $(BOOT_STDLIB)"; \
	    rm -rf "$(BUILD_DIR)/$(BOOT_STDLIB_NAME)" && mkdir -p $(BOOT_STDLIB) && \
	    (cd $(CIRCLE_STDLIB) && git ls-files --recurse-submodules -z | tar --null -T - -cf -) | \
	        tar -xf - -C $(BOOT_STDLIB) && \
	    echo "$$source" > $(BOOT_SOURCE_STAMP); \
	fi
	@if [ ! -f $(BOOT_STDLIB)/Config.mk ] || \
	   [ "$$(cat $(BOOT_STDLIB_STAMP) 2>/dev/null)" != "$(BOOT_CONFIGURE_ARGS)" ]; then \
	    echo "circle-stdlib-boot: configure $(BOOT_CONFIGURE_ARGS)"; \
	    rm -f $(BOOT_STDLIB_STAMP); \
	    if [ -f $(BOOT_STDLIB)/Config.mk ]; then \
	        $(STDLIB_ENV) $(MAKE) -C $(BOOT_STDLIB) mrproper >/dev/null 2>&1; \
	    fi; \
	    cd $(BOOT_STDLIB) && $(STDLIB_ENV) bash ./configure $(BOOT_CONFIGURE_ARGS) >/dev/null && \
	    echo "$(BOOT_CONFIGURE_ARGS)" > $(BOOT_STDLIB_STAMP); \
	fi
	$(STDLIB_ENV) $(MAKE) -C $(BOOT_STDLIB) MAKEINFO=true

# Output: bootloader/kernel8.img (partition 1 of the SD card image).
bootloader: circle-stdlib-boot
	$(STDLIB_ENV) $(MAKE) -C $(REPO_ROOT)/bootloader STDLIB_DIR=$(BOOT_STDLIB)

# Output: $(APP_BUILD_DIR)/app.bin; fails when it exceeds KERNEL_MAX_SIZE.
app: circle-stdlib
	@mkdir -p $(APP_BUILD_DIR)
	$(STDLIB_ENV) $(MAKE) -C $(APP_BUILD_DIR) -f $(REPO_ROOT)/framework/Makefile \
	    REPO_ROOT=$(REPO_ROOT) EFFECT=$(EFFECT) KERNEL_MAX_SIZE_MB=$(KERNEL_MAX_SIZE_MB)

image-tool:
	$(CMAKE) -S $(REPO_ROOT)/tests -B $(TOOLS_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release -DPEDAL_SANITIZE=OFF >/dev/null
	$(CMAKE) --build $(TOOLS_BUILD_DIR) --target pedal_image --parallel

# Flash build/pedal.img to the SD card as a whole (dd, Raspberry Pi Imager).
image: toolchain bootloader app image-tool
	$(REPO_ROOT)/tools/mkimage/mkimage.sh --output $(IMAGE) \
	    --bootloader $(REPO_ROOT)/bootloader/kernel8.img --app $(APP_BIN) \
	    --tool $(PEDAL_IMAGE_TOOL)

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

# Keeps the bootloader's circle-stdlib tree, as it keeps the shared one.
clean:
	-@[ -f $(BOOT_STDLIB)/Config.mk ] && \
	    $(STDLIB_ENV) $(MAKE) -C $(REPO_ROOT)/bootloader STDLIB_DIR=$(BOOT_STDLIB) clean >/dev/null
	-@[ -d $(BUILD_DIR) ] && \
	    find $(BUILD_DIR) -mindepth 1 -maxdepth 1 ! -name $(BOOT_STDLIB_NAME) -exec rm -rf {} +
	-@[ -f $(CIRCLE_STDLIB)/Config.mk ] && $(MAKE) -C $(SPIKE_DIR) clean >/dev/null

distclean: clean
	-$(STDLIB_ENV) $(MAKE) -C $(CIRCLE_STDLIB) mrproper
	rm -f $(STDLIB_STAMP)
	rm -rf "$(BUILD_DIR)/$(BOOT_STDLIB_NAME)"
