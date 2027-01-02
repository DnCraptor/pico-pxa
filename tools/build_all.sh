#!/bin/bash
# pico-pxa: the firmware for all boards, into bin/Release.
#   tools/build_all.sh [--uart] [BOARD...]   BOARD: M1 M2 PC OL Z0 C2, all of them if none is given (README.md says which is what)
#                                            --uart: the images whose console is the UART, too (for tests/board.sh and tests/boards.sh)
# PICO_SDK_PATH: the Pico SDK 2.3.1. Each board has a build directory of its own, build/all/BOARD.
# SPDX-License-Identifier: MIT
set -e
cd "$(dirname "$0")/.."
UART=; [ "$1" != --uart ] || { UART=1; shift; }
case "$1" in -*) sed -n 's/^#   //p' "$0"; exit 2;; esac
one() {
    cmake -S . -B "build/all/$1$2" -DCMAKE_BUILD_TYPE=Release -DFRANK_BOARD=$1 ${2:+-DFRANK_CONSOLE=uart}
    cmake --build "build/all/$1$2" --parallel "${JOBS:-$(nproc)}"
}
for board in ${*:-M1 M2 PC OL Z0 C2}; do
    one $board
    [ -z "$UART" ] || one $board -uart
done
ls -l bin/Release/*-v"$(tr -d '\r\n' < version.txt | tr ' ' .)"*.uf2
