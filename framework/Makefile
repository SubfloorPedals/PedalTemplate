# SPDX-License-Identifier: Apache-2.0
#
# Application image app.bin (design D1, D6): the framework, the core library
# and one effect, built against the multi-core circle-stdlib tree. Built
# through the top-level `make app EFFECT=<name>`, which provisions the
# toolchain and circle-stdlib first and runs this Makefile in the build
# directory (make -C <build dir> -f framework/Makefile): objects and the image
# stay out of the source tree, one directory per effect.

REPO_ROOT ?= $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
EFFECT    ?= passthrough

# Image size limit in MiB, from core/include/pedal/limits.h (top-level Makefile).
ifeq ($(KERNEL_MAX_SIZE_MB),)
$(error KERNEL_MAX_SIZE_MB is not set; build through the top-level `make app`)
endif

FRAMEWORK_DIR := $(REPO_ROOT)/framework
EFFECT_DIR    := $(REPO_ROOT)/effects/$(EFFECT)
ifeq ($(wildcard $(EFFECT_DIR)/*.cpp),)
$(error no effect sources in $(EFFECT_DIR))
endif

include $(REPO_ROOT)/external/circle-stdlib/Config.mk

# Every source by file name; vpath finds it, its object lands here.
FRAMEWORK_SOURCES := main.cpp kernel.cpp cores.cpp watchdog_service.cpp syscalls.cpp \
                     io/relay.cpp io/status_led.cpp io/controls.cpp io/mcp3008.cpp \
                     audio/da7212_controller.cpp audio/sound_device.cpp audio/audio_engine.cpp \
                     storage/ram_log.cpp storage/sd_card.cpp storage/settings_volume.cpp \
                     storage/settings_store.cpp storage/log_writer.cpp \
                     storage/boot_state_store.cpp storage/slot_writer.cpp \
                     storage/fatfs/diskio.cpp \
                     io/i2c_bus.cpp \
                     usb/cdc_gadget.cpp usb/usb_link.cpp
CORE_SOURCES      := $(notdir $(wildcard $(REPO_ROOT)/core/src/*.cpp))
EFFECT_SOURCES    := $(notdir $(wildcard $(EFFECT_DIR)/*.cpp))
SOURCES           := $(notdir $(FRAMEWORK_SOURCES)) $(CORE_SOURCES) $(EFFECT_SOURCES)

# Display library (design D13, task 21.7): the display service and Circle's
# SSD1306 driver, archived instead of linked as objects. The linker takes an
# archive member only for a symbol something refers to, and only the
# registration of an effect that declares a display refers to
# pedal::CreateDisplayService (core/include/pedal/effect_registration.h).
# Every build compiles the library, so it keeps building; only a build with
# a display links it into app.bin.
DISPLAY_SOURCES   := display_service.cpp ssd1306display.cpp
DISPLAY_OBJS      := $(DISPLAY_SOURCES:.cpp=.o)
DISPLAY_LIB       := libpedaldisplay.a

ALL_SOURCES       := $(SOURCES) $(DISPLAY_SOURCES)
ifneq ($(words $(ALL_SOURCES)),$(words $(sort $(ALL_SOURCES))))
$(error source file names must be unique across framework/, core/src/ and $(EFFECT_DIR): $(ALL_SOURCES))
endif

vpath %.cpp $(FRAMEWORK_DIR) $(addprefix $(FRAMEWORK_DIR)/,$(sort $(dir $(FRAMEWORK_SOURCES)))) \
            $(REPO_ROOT)/core/src $(EFFECT_DIR) $(FRAMEWORK_DIR)/display $(CIRCLEHOME)/addon/display

# FatFs (design D10): compiled here with the framework's configuration
# (framework/storage/fatfs/ffconf.h: volumes "boot", "slota", "slotb" and
# "settings" = partitions 1 to 4, every write through CSdCard). The upstream
# sources are copied into this build directory; ff.h's #include "ffconf.h"
# misses its own directory and finds ours through -I.
FATFS_UPSTREAM := $(CIRCLEHOME)/addon/fatfs
FATFS_COPIED   := fatfs/ff.c fatfs/ff.h fatfs/diskio.h fatfs/ffunicode.c
FATFS_CONFIG   := $(FRAMEWORK_DIR)/storage/fatfs/ffconf.h

OBJS     = $(SOURCES:.cpp=.o) fatfs/ff.o fatfs/ffunicode.o
TARGET   = app
STANDARD = -std=c++23

include $(CIRCLEHOME)/Rules.mk

INCLUDE := $(CIRCLE_STDLIB_INCLUDES) $(INCLUDE) -I $(REPO_ROOT)/core/include -I $(FRAMEWORK_DIR) \
           -I fatfs -I $(FRAMEWORK_DIR)/storage/fatfs -I $(EFFECT_DIR) \
           -isystem $(REPO_ROOT)/external/glaze/include

# circle-stdlib builds Circle with STDLIB_SUPPORT=3, so libcircle takes its
# C library from newlib, and malloc from libcirclenewlib. Its file syscalls
# are replaced by syscalls.cpp, so the glue that needs Circle's FatFs is never
# linked; Circle's FatFs library itself is left out, ours replaces it.
LIBS := $(DISPLAY_LIB) \
        $(CIRCLEHOME)/addon/SDCard/libsdcard.a \
        $(CIRCLEHOME)/lib/usb/gadget/libusbgadget.a \
        $(CIRCLEHOME)/lib/usb/libusb.a \
        $(CIRCLEHOME)/lib/sound/libsound.a \
        $(CIRCLEHOME)/lib/fs/libfs.a \
        $(CIRCLEHOME)/lib/libcircle.a \
        $(CIRCLE_STDLIB_INSTALL_DIR)/lib/libc.a \
        $(CIRCLE_STDLIB_INSTALL_DIR)/lib/libcirclenewlib.a \
        $(CIRCLE_STDLIB_INSTALL_DIR)/lib/libm.a

# circle-stdlib re-enables exceptions and RTTI; firmware code keeps them off
# (docs/dev/development_guidelines.md, embedded exceptions). No -Wextra:
# Circle's headers are included with -I and trip it. C files (FatFs) keep
# Circle's warning level.
CPPFLAGS += -fno-exceptions -fno-rtti -Wall -Werror

.DEFAULT_GOAL := app.bin

$(FATFS_COPIED): fatfs/%: $(FATFS_UPSTREAM)/%
	@mkdir -p fatfs
	@echo "  COPY  $@"
	@cp $< $@

# Rules.mk's link rule took its prerequisites before LIBS was set here.
$(TARGET).img: $(DISPLAY_LIB)

$(DISPLAY_LIB): $(DISPLAY_OBJS)
	@echo "  AR    $@"
	@rm -f $@
	@$(AR) cr $@ $(DISPLAY_OBJS)

# Every object may include ff.h (kernel.h does); also the .d files, which
# Circle generates first, with the compiler.
$(OBJS) $(DEPS): $(FATFS_COPIED) $(FATFS_CONFIG)

# Size check (task 12.7). The bootloader loads app.bin into a KERNEL_MAX_SIZE
# buffer, and Circle places the kernel stacks right after KERNEL_MAX_SIZE
# bytes from the load address, so both the file and the image in memory up to
# _end (code, data and BSS) must fit.
KERNEL_MAX_SIZE_BYTES := $(shell echo $$(( $(KERNEL_MAX_SIZE_MB) * 1024 * 1024 )))

app.bin: $(TARGET).img
	@rm -f $@
	@file_size=$$(wc -c < $<); \
	end=$$($(PREFIX)nm $(TARGET).elf | awk '$$3 == "_end" { print $$1 }'); \
	[ -n "$$end" ] || { echo "app.bin: no _end symbol in $(TARGET).elf" >&2; exit 1; }; \
	memory_size=$$(( 0x$$end - $(LOADADDR) )); \
	echo "  SIZE  app.bin: $$file_size bytes, $$memory_size bytes in memory (limit $(KERNEL_MAX_SIZE_BYTES))"; \
	if [ $$file_size -gt $(KERNEL_MAX_SIZE_BYTES) ]; then \
	    echo "app.bin: $$file_size bytes exceed KERNEL_MAX_SIZE ($(KERNEL_MAX_SIZE_BYTES) bytes)" >&2; exit 1; \
	fi; \
	if [ $$memory_size -gt $(KERNEL_MAX_SIZE_BYTES) ]; then \
	    echo "app.bin: code, data and BSS ($$memory_size bytes) exceed KERNEL_MAX_SIZE ($(KERNEL_MAX_SIZE_BYTES) bytes)" >&2; exit 1; \
	fi
	@cp $< $@

# Circle writes the .d files with -M -MG but without -MP: a header that was
# moved or deleted would stop the next build (make 3.81 fails without a
# message). An empty rule for headers does what -MP would; the compiler still
# reports a header that is really missing.
%.h: ;
%.hpp: ;

-include $(DEPS)
ifeq ($(strip $(CHECK_DEPS)),1)
-include $(DISPLAY_OBJS:.o=.d)
endif
