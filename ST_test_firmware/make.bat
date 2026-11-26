@echo off
rem Windows equivalent of the Makefile (wraps CMake/Ninja + STM32_Programmer_CLI).
rem
rem   make build   [debug^|release] [loopback]   configure + build    (default: debug)
rem   make upload  [debug^|release] [loopback]   build, then flash over ST-Link (SWD)
rem   make clean   [debug^|release]              remove one build dir, or all of build\
rem   make info                                 show which tools/paths were found
rem
rem "loopback" builds the RS-422 loopback self-test instead of the ST-16 test
rem (same as LOOPBACK=1 in the Makefile).
rem
rem Tools come from the STM32Cube for VS Code extension's bundles folder; the
rem newest installed version of each is used. Anything not found there falls
rem back to PATH. Override with environment variables, e.g.
rem   set CUBE_BUNDLES=D:\stm32cube\bundles
rem   set PROGRAMMER_CLI=C:\path\to\STM32_Programmer_CLI.exe

setlocal EnableExtensions
cd /d "%~dp0"

set "PROJECT=StarTracker_Test"
if not defined CUBE_BUNDLES set "CUBE_BUNDLES=%LOCALAPPDATA%\stm32cube\bundles"

rem --- Arguments --------------------------------------------------------------
set "CMD=%~1"
if "%CMD%"=="" set "CMD=help"
set "PRESET=Debug"
set "PRESET_GIVEN="
set "LOOPBACK=OFF"

:parse_args
shift
if "%~1"=="" goto args_done
if /i "%~1"=="debug"    (set "PRESET=Debug"   & set "PRESET_GIVEN=1")
if /i "%~1"=="release"  (set "PRESET=Release" & set "PRESET_GIVEN=1")
if /i "%~1"=="loopback" set "LOOPBACK=ON"
goto parse_args
:args_done

rem --- Find the newest version of each bundle ---------------------------------
call :newest gnu-tools-for-stm32 GCC_DIR
call :newest cmake               CMAKE_DIR
call :newest ninja               NINJA_DIR
call :newest programmer          PROG_DIR

rem Put bundle tools first on PATH so ST's GCC wins over any other toolchain.
if defined NINJA_DIR if exist "%NINJA_DIR%\bin\" set "PATH=%NINJA_DIR%\bin;%PATH%"
if defined NINJA_DIR if exist "%NINJA_DIR%\ninja.exe" set "PATH=%NINJA_DIR%;%PATH%"
if defined CMAKE_DIR if exist "%CMAKE_DIR%\bin\" set "PATH=%CMAKE_DIR%\bin;%PATH%"
if defined GCC_DIR   if exist "%GCC_DIR%\bin\"   set "PATH=%GCC_DIR%\bin;%PATH%"

if not defined PROGRAMMER_CLI set "PROGRAMMER_CLI=STM32_Programmer_CLI.exe"
if defined PROG_DIR if exist "%PROG_DIR%\bin\STM32_Programmer_CLI.exe" set "PROGRAMMER_CLI=%PROG_DIR%\bin\STM32_Programmer_CLI.exe"

set "BUILD_DIR=build\%PRESET%"
set "ELF=%BUILD_DIR%\%PROJECT%.elf"

rem --- Dispatch ---------------------------------------------------------------
if /i "%CMD%"=="build"   goto do_build
if /i "%CMD%"=="upload"  goto do_upload
if /i "%CMD%"=="clean"   goto do_clean
if /i "%CMD%"=="info"    goto do_info
if /i "%CMD%"=="monitor" goto do_monitor
goto do_help

:do_build
call :build || goto fail
goto end

:do_upload
call :build || goto fail
"%PROGRAMMER_CLI%" -c port=SWD mode=UR -w "%ELF%" -v -rst || goto fail
goto end

:do_clean
if defined PRESET_GIVEN (
    if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
) else (
    if exist build rmdir /s /q build
)
goto end

:do_info
echo CUBE_BUNDLES:   %CUBE_BUNDLES%
if defined GCC_DIR   (echo GCC:            %GCC_DIR%\bin)   else (echo GCC:            ^<not in bundles - using PATH^>)
if defined CMAKE_DIR (echo CMake:          %CMAKE_DIR%)     else (echo CMake:          ^<not in bundles - using PATH^>)
if defined NINJA_DIR (echo Ninja:          %NINJA_DIR%)     else (echo Ninja:          ^<not in bundles - using PATH^>)
echo PROGRAMMER_CLI: %PROGRAMMER_CLI%
goto end

:do_monitor
echo Use the VS Code Serial Monitor (or PuTTY) on the "STMicroelectronics STLink
echo Virtual COM Port" shown in Device Manager, at 115200 baud.
goto end

:do_help
echo Usage: make ^<build^|upload^|clean^|info^|monitor^> [debug^|release] [loopback]
goto end

rem --- Subroutines ------------------------------------------------------------
:build
cmake --preset %PRESET% -DRS485_LOOPBACK_TEST=%LOOPBACK% >nul || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
exit /b 0

rem :newest <bundle> <var>  ->  var = newest "%CUBE_BUNDLES%\<bundle>\<version>"
:newest
set "%~2="
if not exist "%CUBE_BUNDLES%\%~1\" exit /b 0
for /f "delims=" %%v in ('dir /b /ad /o:n "%CUBE_BUNDLES%\%~1" 2^>nul') do set "%~2=%CUBE_BUNDLES%\%~1\%%v"
exit /b 0

:fail
echo.
echo *** make %CMD% failed ***
endlocal & exit /b 1

:end
endlocal & exit /b 0
