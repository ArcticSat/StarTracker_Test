# ST_test_firmware

STM32F303K8 (Nucleo-F303K8) firmware for the ST-16 star tracker RS-485 test.
It builds with **CubeIDE** (`.cproject`, `Debug/`) or with **CMake** (VS Code / command line).
Both use the same source files.

## Command-line build (Makefile)

> NOTE: I vibe-coded this using Claude, so cross-platform compatibility might not be perfect

The `Makefile` is a thin wrapper around CMake. Run it from this folder.

| Command | What it does |
|---|---|
| `make build` | Build Debug → `build/Debug/StarTracker_Test.elf` |
| `make build release` | Build Release → `build/Release/` |
| `make upload` | Build, then flash over ST-Link (SWD), verify, reset |
| `make clean` | Delete `build/` (`make clean debug` / `release` deletes one) |
| `make monitor` | Open the Nucleo USB serial port (VCP) at 115200 with `screen` (quit: Ctrl-A, K, y) |
| `make info` | Show which compiler, CMake, Ninja, programmer and serial port were found |

Add `LOOPBACK=1` to `build`/`upload` to build the RS-422 loopback self-test instead of the
ST-16 test (e.g. `make upload LOOPBACK=1`). Plain `make upload` goes back to the ST-16 test.

### Windows

Use `make.bat` from Command Prompt or PowerShell in this folder. It takes the same commands, with
`loopback` written as a plain word:

```bat
make build
make upload release
make upload loopback
make clean
make info
```

(From Git Bash / MSYS2 you can use the `Makefile` instead.) For serial output, use the VS Code
Serial Monitor on the "STLink Virtual COM Port" at 115200.

### First-time setup

Building and flashing needs four tools: the ARM GCC compiler, **CMake**, **Ninja** and
**STM32_Programmer_CLI**. You normally don't install them yourself: the
**STM32Cube for VS Code** extension downloads all of them as "bundles".

1. Install VS Code, then the **STM32Cube for VS Code** extension (`stmicroelectronics.stm32-vscode-extension`).
2. Open the `ST_test_firmware` folder in VS Code. The extension reads
   `.settings/bundles.store.json` and offers to install the pinned GCC, CMake and Ninja versions.
   Accept.
3. `STM32_Programmer_CLI` arrives with the extension's flash/debug support. If `make info` still
   shows `PROGRAMMER_CLI: STM32_Programmer_CLI` (not a full path), either start one debug session
   with **F5** so the extension installs it, or install ST's standalone
   [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html) and put its
   `bin` folder on `PATH`.
4. `make` itself:
   - **macOS:** comes with the Xcode command line tools (`xcode-select --install`).
   - **Linux:** install it from your package manager (e.g. `sudo apt install make`).
   - **Windows:** nothing to install. `make.bat` is built into the repo.
5. Run `make info`. Every line should show a real path, not "using PATH". Then run `make build`.

You don't need CubeIDE or separately installed CMake/Ninja/GCC. If you already have them on `PATH`,
the scripts use them only when no bundle is found.

### Where the scripts look for tools

- Both scripts find the bundles automatically and use the newest version of each:
  - macOS: `~/Library/Application Support/stm32cube/bundles`
  - Linux: `~/.local/share/stm32cube/bundles`
  - Windows: `%LOCALAPPDATA%\stm32cube\bundles`
- If a tool isn't found there, they use whatever is on `PATH`. Run `make info` to check.
  To override, set `CUBE_BUNDLES` or `PROGRAMMER_CLI` (`make upload CUBE_BUNDLES=...`, or
  `set CUBE_BUNDLES=...` on Windows).

## Adding source files

CubeIDE picks up new `.c` files automatically. CMake does not: add them to
`target_sources` in `CMakeLists.txt`. (`cmake/files.cmake` is generated; don't edit it.)

## Serial output

`printf` goes to USART2 = the ST-LINK virtual COM port, 115200 8N1.
On macOS it shows up as `/dev/cu.usbmodem*`.

See `../ST_test_docs/Nov26 VS Code + Loopback.md` for the history behind these changes.
