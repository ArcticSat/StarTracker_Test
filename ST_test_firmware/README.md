# ST_test_firmware

STM32F303K8 (Nucleo-F303K8) firmware for the ST-16 star tracker RS-485 test.
It builds with **CubeIDE** (`.cproject`, `Debug/`) or with **CMake** (VS Code / command line).
Both use the same source files.

## Command-line build (Makefile)

The `Makefile` is a thin wrapper around CMake. Run it from this folder.

| Command | What it does |
|---|---|
| `make build` | Build Debug → `build/Debug/StarTracker_Test.elf` |
| `make build release` | Build Release → `build/Release/` |
| `make upload` | Build, then flash over ST-Link (SWD), verify, reset |
| `make clean` | Delete `build/` (`make clean debug` / `release` deletes one) |
| `make monitor` | Open the Nucleo USB serial port (VCP) at 115200 with `screen` (quit: Ctrl-A, K, y) |

Add `LOOPBACK=1` to `build`/`upload` to build the RS-422 loopback self-test instead of the
ST-16 test (e.g. `make upload LOOPBACK=1`). Plain `make upload` goes back to the ST-16 test.

### Requirements

- The **STM32Cube for VS Code** extension, which installs the toolchain "bundles"
  (GCC 14.3.1, CMake, Ninja, STM32_Programmer_CLI).
- The bundle paths at the top of the `Makefile` are **macOS paths with version numbers**.
  On Windows/Linux, or after the extension updates its bundles, edit `GCC_BIN` and
  `PROGRAMMER_CLI` there.

## Adding source files

CubeIDE picks up new `.c` files automatically. CMake does not: add them to
`target_sources` in `CMakeLists.txt`. (`cmake/files.cmake` is generated; don't edit it.)

## Serial output

`printf` goes to USART2 = the ST-LINK virtual COM port, 115200 8N1.
On macOS it shows up as `/dev/cu.usbmodem*`.

See `../ST_test_docs/Nov26 VS Code + Loopback.md` for the history behind these changes.
