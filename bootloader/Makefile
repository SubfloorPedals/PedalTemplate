# SPDX-License-Identifier: Apache-2.0
#
# Bootloader (design D4): a single-core Circle app built as kernel8.img. It
# reads the boot state from partition 1, verifies app.bin of the chosen slot and
# chainloads it. Built through the top-level `make bootloader`, which
# provisions the toolchain and circle-stdlib first.

REPO_ROOT := $(abspath ..)

# The bootloader's own single-core circle-stdlib tree, created by the
# top-level `make circle-stdlib-boot` (design D4).
STDLIB_DIR ?= $(REPO_ROOT)/build/circle-stdlib-boot

include $(STDLIB_DIR)/Config.mk

# Core sources used here are freestanding (boot-state codec, CRC32).
vpath %.cpp $(REPO_ROOT)/core/src

# FatFs is compiled here with its own configuration (fatfs/ffconf.h:
# read-only, volumes 0: and 1: = slots A and B). ff.c includes "ff.h", which
# includes "ffconf.h" from its own directory, so the upstream sources are
# copied next to our ffconf.h at build time.
FATFS_UPSTREAM := $(CIRCLEHOME)/addon/fatfs
FATFS_COPIED   := fatfs/ff.c fatfs/ff.h fatfs/diskio.h

OBJS     = main.o kernel.o boot_media.o syscalls.o boot_state.o crc32.o \
           fatfs/ff.o fatfs/diskio.o
STANDARD = -std=c++23

# circle-stdlib builds Circle with STDLIB_SUPPORT=3, so libcircle takes its
# C library (strlen, sprintf, ...) from newlib, and malloc from
# libcirclenewlib. Its file syscalls are replaced by syscalls.cpp, so the glue
# that needs Circle's read-write FatFs is never linked; Circle's FatFs library
# itself is left out, our read-only FatFs replaces it.
LIBS = $(CIRCLEHOME)/addon/SDCard/libsdcard.a \
       $(CIRCLEHOME)/lib/fs/libfs.a \
       $(CIRCLEHOME)/lib/libcircle.a \
       $(CIRCLE_STDLIB_INSTALL_DIR)/lib/libc.a \
       $(CIRCLE_STDLIB_INSTALL_DIR)/lib/libcirclenewlib.a \
       $(CIRCLE_STDLIB_INSTALL_DIR)/lib/libm.a

EXTRACLEAN = fatfs/*.o fatfs/*.d $(FATFS_COPIED)

include $(CIRCLEHOME)/Rules.mk

INCLUDE := -I $(REPO_ROOT)/core/include -I fatfs $(INCLUDE)

# circle-stdlib re-enables exceptions and RTTI; firmware code keeps them off
# (docs/dev/development_guidelines.md, embedded exceptions). No -Wextra:
# Circle's headers are included with -I and trip it. C files (FatFs) keep
# Circle's warning level.
CPPFLAGS += -fno-exceptions -fno-rtti -Wall -Werror

$(FATFS_COPIED): fatfs/%: $(FATFS_UPSTREAM)/%
	@echo "  COPY  $@"
	@cp $< $@

# Also the .d files: Circle generates them first, with the compiler.
fatfs/ff.o fatfs/ff.d fatfs/diskio.o fatfs/diskio.d boot_media.o boot_media.d: \
    $(FATFS_COPIED) fatfs/ffconf.h

-include $(DEPS)
