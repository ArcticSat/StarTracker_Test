# Wrapper around the CMake/Ninja build.
#
#   make build [debug|release]    configure + build                 (default: debug)
#   make upload [debug|release]   build, then flash over ST-Link via SWD
#   make clean [debug|release]    remove one config's build dir, or all of build/
#   make monitor                  open the Nucleo's USB serial port (VCP) at 115200
#                                 with `screen` (quit: Ctrl-A, K, y). macOS/Linux only.
#   make info                     show which tools/paths were found
#
#   Add LOOPBACK=1 to build/upload the RS-422 loopback self-test, e.g.
#   make upload LOOPBACK=1        (plain `make upload` goes back to ST-16)
#
# Tools come from the STM32Cube for VS Code extension's "bundles" folder; the
# newest installed version of each is picked automatically. Anything not found
# there falls back to whatever is on your PATH. Override any of them, e.g.
#   make upload CUBE_BUNDLES=/path/to/bundles
#   make upload PROGRAMMER_CLI=/path/to/STM32_Programmer_CLI
#
# Windows: use make.bat in this folder instead (same commands), or run this
# Makefile from Git Bash / MSYS2.
#
# Note: CubeIDE writes its own makefiles into Debug/ and Release/; this file
# does not touch those.

PROJECT := StarTracker_Test

# --- Where the STM32Cube extension keeps its bundles, per OS -----------------
ifeq ($(OS),Windows_NT)
  HOST_OS      := Windows
  EXE          := .exe
  CUBE_BUNDLES ?= $(subst \,/,$(LOCALAPPDATA))/stm32cube/bundles
else
  HOST_OS := $(shell uname -s)
  EXE     :=
  ifeq ($(HOST_OS),Darwin)
    CUBE_BUNDLES ?= $(HOME)/Library/Application Support/stm32cube/bundles
  else
    CUBE_BUNDLES ?= $(HOME)/.local/share/stm32cube/bundles
  endif
endif

# Newest "<bundle>/<version>/<subpath>" that exists, or empty.
# (Uses the shell rather than $(wildcard) because the macOS path has a space.)
bundle_dir = $(shell ls -d "$(CUBE_BUNDLES)"/$(1)/*/$(2) 2>/dev/null | tail -n 1)

GCC_BIN   := $(call bundle_dir,gnu-tools-for-stm32,bin)
NINJA_BIN := $(call bundle_dir,ninja,bin)
CMAKE_BIN := $(or $(call bundle_dir,cmake,bin),$(call bundle_dir,cmake,CMake.app/Contents/bin))
PROG_BIN  := $(call bundle_dir,programmer,bin)

# Put bundle tools first on PATH (ST's GCC must win over any other
# arm-none-eabi-gcc); skip any that weren't found.
ifneq ($(NINJA_BIN),)
  PATH := $(NINJA_BIN):$(PATH)
endif
ifneq ($(CMAKE_BIN),)
  PATH := $(CMAKE_BIN):$(PATH)
endif
ifneq ($(GCC_BIN),)
  PATH := $(GCC_BIN):$(PATH)
endif
export PATH

PROGRAMMER_CLI ?= $(if $(PROG_BIN),$(PROG_BIN)/STM32_Programmer_CLI$(EXE),STM32_Programmer_CLI$(EXE))

# --- Build type from the extra goal: `make build release` ---------------------
ifneq ($(filter release Release,$(MAKECMDGOALS)),)
  PRESET := Release
else
  PRESET := Debug
endif

BUILD_DIR := build/$(PRESET)
ELF       := $(BUILD_DIR)/$(PROJECT).elf

# LOOPBACK=1 builds the RS-422 loopback self-test instead of the ST-16 test.
LOOPBACK ?= 0
ifeq ($(LOOPBACK),1)
  LOOPBACK_OPT := ON
else
  LOOPBACK_OPT := OFF
endif

# --- Serial port for `make monitor` -------------------------------------------
ifeq ($(HOST_OS),Darwin)
  PORT ?= $(firstword $(wildcard /dev/cu.usbmodem*))
else
  PORT ?= $(firstword $(wildcard /dev/ttyACM*))
endif
BAUD ?= 115200

.PHONY: build upload clean monitor info debug release Debug Release

build:
	@cmake --preset $(PRESET) -DRS485_LOOPBACK_TEST=$(LOOPBACK_OPT) > /dev/null
	cmake --build --preset $(PRESET)

upload: build
	"$(PROGRAMMER_CLI)" -c port=SWD mode=UR -w "$(ELF)" -v -rst

monitor:
ifeq ($(HOST_OS),Windows)
	@echo "On Windows use the VS Code Serial Monitor (or PuTTY) on the STLink COM port at $(BAUD)."
else
	@test -n "$(PORT)" || { echo "No Nucleo serial port found - plugged in? Or pass PORT=/dev/..."; exit 1; }
	screen $(PORT) $(BAUD)
endif

info:
	@echo "OS:             $(HOST_OS)"
	@echo "CUBE_BUNDLES:   $(CUBE_BUNDLES)"
	@echo "GCC:            $(or $(GCC_BIN),<not in bundles - using PATH>)"
	@echo "CMake:          $(or $(CMAKE_BIN),<not in bundles - using PATH>)"
	@echo "Ninja:          $(or $(NINJA_BIN),<not in bundles - using PATH>)"
	@echo "PROGRAMMER_CLI: $(PROGRAMMER_CLI)"
	@echo "PORT:           $(or $(PORT),<none found>)"

clean:
ifneq ($(filter debug Debug release Release,$(MAKECMDGOALS)),)
	rm -rf "$(BUILD_DIR)"
else
	rm -rf build
endif

# `debug` / `release` only pick the build type; they do nothing by themselves.
debug release Debug Release:
	@:
