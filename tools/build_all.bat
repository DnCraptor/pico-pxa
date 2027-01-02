@echo off
rem pico-pxa: the firmware for all boards, into bin\Release, with the tools that the Raspberry Pi Pico
rem extension of VS Code has installed.
rem   tools\build_all.bat [BOARD...]   BOARD: M1 M2 PC OL Z0 C2, all of them if none is given (README.md says which is what)
rem SPDX-License-Identifier: MIT
setlocal
cd /d "%~dp0.."
set "P=%USERPROFILE%\.pico-sdk"
for /d %%D in ("%P%\cmake\v*") do if exist "%%D\bin\cmake.exe" set "PATH=%%D\bin;%PATH%"
for /d %%D in ("%P%\ninja\v*") do if exist "%%D\ninja.exe" set "PATH=%%D;%PATH%"
where cmake >nul 2>nul || (echo No cmake, neither in PATH nor in %P% & exit /b 1)
where ninja >nul 2>nul || (echo No ninja, neither in PATH nor in %P% & exit /b 1)
set "BOARDS=%*"
if not defined BOARDS set "BOARDS=M1 M2 PC OL Z0 C2"
for %%B in (%BOARDS%) do (
    cmake -S . -B build\all\%%B -G Ninja -DCMAKE_BUILD_TYPE=Release -DFRANK_BOARD=%%B || exit /b 1
    cmake --build build\all\%%B || exit /b 1
)
dir /b bin\Release\*.uf2
