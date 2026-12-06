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
FRAMEWORK_SOURCES := main.cpp kernel.cpp cores.cpp watchdog_service.cpp io/relay.cpp \
                     storage/ram_log.cpp
CORE_SOURCES      := log_buffer.cpp startup.cpp watchdog.cpp
EFFECT_SOURCES    := $(notdir $(wildcard $(EFFECT_DIR)/*.cpp))
SOURCES           := $(notdir $(FRAMEWORK_SOURCES)) $(CORE_SOURCES) $(EFFECT_SOURCES)

ifneq ($(words $(SOURCES)),$(words $(sort $(SOURCES))))
$(error source file names must be unique across framework/, core/src/ and $(EFFECT_DIR): $(SOURCES))
endif

vpath %.cpp $(FRAMEWORK_DIR) $(addprefix $(FRAMEWORK_DIR)/,$(sort $(dir $(FRAMEWORK_SOURCES)))) \
            $(REPO_ROOT)/core/src $(EFFECT_DIR)

OBJS     = $(SOURCES:.cpp=.o)
TARGET   = app
STANDARD = -std=c++23

include $(CIRCLEHOME)/Rules.mk

INCLUDE := $(CIRCLE_STDLIB_INCLUDES) $(INCLUDE) -I $(REPO_ROOT)/core/include -I $(FRAMEWORK_DIR) \
           -I $(EFFECT_DIR)
LIBS    := $(CIRCLE_STDLIB_LIBS)

# circle-stdlib re-enables exceptions and RTTI; firmware code keeps them off
# (docs/dev/development_guidelines.md, embedded exceptions). No -Wextra:
# Circle's headers are included with -I and trip it.
CPPFLAGS += -fno-exceptions -fno-rtti -Wall -Werror

.DEFAULT_GOAL := app.bin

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

-include $(DEPS)
