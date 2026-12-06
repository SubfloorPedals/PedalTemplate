# SPDX-License-Identifier: Apache-2.0
#
# Codec Zero bring-up spike (task group 2 of add-pedal-firmware-template).
# Built through the top-level `make spike`, which provisions the toolchain and
# circle-stdlib first and assembles an SD-card folder.

REPO_ROOT := $(abspath ../..)

include $(REPO_ROOT)/external/circle-stdlib/Config.mk

OBJS     = main.o kernel.o codec_bus.o
STANDARD = -std=c++23

include $(CIRCLEHOME)/Rules.mk

INCLUDE  := $(CIRCLE_STDLIB_INCLUDES) $(INCLUDE) -I $(REPO_ROOT)/core/include
LIBS     := $(CIRCLEHOME)/lib/sound/libsound.a $(CIRCLE_STDLIB_LIBS)

# circle-stdlib re-enables exceptions and RTTI; firmware code keeps them off
# (docs/dev/development_guidelines.md, embedded exceptions). No -Wextra:
# Circle's headers are included with -I and trip it.
CPPFLAGS += -fno-exceptions -fno-rtti -Wall -Werror

-include $(DEPS)
