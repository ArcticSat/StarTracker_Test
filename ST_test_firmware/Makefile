# Wrapper around the CMake/Ninja build.
#
#   make build [debug|release]    configure (if needed) + build   (default: debug)
#   make upload [debug|release]   build, then flash over ST-Link via SWD
#   make clean [debug|release]    remove one config's build dir, or all of build/
#
#   make monitor                  open the Nucleo's USB serial port (VCP) at 115200
#                                 (quit: Ctrl-A then K, then y)
#
#   Add LOOPBACK=1 to build/upload the RS-422 loopback self-test, e.g.
#   make upload LOOPBACK=1        (plain `make upload` goes back to ST-16)
#
# Note: CubeIDE writes its own makefiles into Debug/ and Release/; this file
# does not touch those.

PROJECT := StarTracker_Test

# --- Toolchain (STM32Cube bundles installed by the VS Code extension) ---------
CUBE_BUNDLES   := $(HOME)/Library/Application Support/stm32cube/bundles
GCC_BIN        := $(CUBE_BUNDLES)/gnu-tools-for-stm32/14.3.1+st.2/bin
PROGRAMMER_CLI := $(CUBE_BUNDLES)/programmer/2.24.0+st.1/bin/STM32_Programmer_CLI

# Put the ST GCC first so CMake picks it over any other arm-none-eabi-gcc.
export PATH := $(GCC_BIN):$(PATH)

# --- Build type from the extra goal: `make build release` ---------------------
ifneq ($(filter release Release,$(MAKECMDGOALS)),)
  PRESET := Release
else
  PRESET := Debug
endif

BUILD_DIR := build/$(PRESET)
ELF       := $(BUILD_DIR)/$(PROJECT).elf

.PHONY: build upload clean monitor debug release Debug Release

# LOOPBACK=1 builds the RS-422 loopback self-test instead of the ST-16 test.
LOOPBACK ?= 0
ifeq ($(LOOPBACK),1)
  LOOPBACK_OPT := ON
else
  LOOPBACK_OPT := OFF
endif

build:
	@cmake --preset $(PRESET) -DRS485_LOOPBACK_TEST=$(LOOPBACK_OPT) > /dev/null
	cmake --build --preset $(PRESET)

upload: build
	"$(PROGRAMMER_CLI)" -c port=SWD mode=UR -w "$(ELF)" -v -rst

# Nucleo ST-LINK virtual COM port; override with `make monitor PORT=/dev/cu.xxx`
PORT ?= $(firstword $(wildcard /dev/cu.usbmodem*))
BAUD ?= 115200

monitor:
	@test -n "$(PORT)" || { echo "No /dev/cu.usbmodem* found - is the Nucleo plugged in?"; exit 1; }
	screen $(PORT) $(BAUD)

clean:
ifneq ($(filter debug Debug release Release,$(MAKECMDGOALS)),)
	rm -rf "$(BUILD_DIR)"
else
	rm -rf build
endif

# `debug` / `release` only pick the build type; they do nothing by themselves.
debug release Debug Release:
	@:
