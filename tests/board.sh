#!/bin/bash
# pico-pxa: the firmware itself, with the programs of ../PXA, on an emulated board: RP2350, 16 MB of flash, 8 MB of
# PSRAM, an SD card. The emulator is rp2350-run of https://github.com/DnCraptor/picoem.
#   tests/board.sh RUNNER IMAGE      IMAGE: the build whose console is the UART, .uf2, .elf or .bin
# Says what is not as it must be, and where the whole output is; the exit code is the number of such programs.
# SPDX-License-Identifier: MIT
[ -x "$1" ] && [ -f "$2" ] || { sed -n 's/^#   //p' "$0"; exit 2; }
RUN=$(realpath "$1"); IMAGE=$(realpath "$2")
cd "$(dirname "$0")" || exit 2
OUT=${BUILD:-../build-tests}/board
mkdir -p "$OUT/card"; ln -sfn "$(realpath ../PXA)" "$OUT/card/PXA"

# one PROGRAM EXIT_CODE [ARGUMENT] [WHAT IT MUST SAY]
one() {
    local log="$OUT/$1$3.txt"
    timeout 300 "$RUN" "$IMAGE" FLASH=16 PSRAM=8 "SD=$OUT/card" MS=30000 "INPUT=~C run $1.exe $3~" "UNTIL=OK run" > "$log" 2>&1
    if grep -aq "^exit code $2," "$log" && ! grep -aq WRONG "$log" && grep -aqF -- "${4:-exit code}" "$log"; then
        echo "ok     $1 $3"
    else
        echo "WRONG  $1 $3: $(realpath "$log")"
    fi
}
AV=-1073741819; ILLEGAL=-1073741795                     # an access violation, an illegal instruction
{
    echo "ce-fixed 7"; echo "ce-moved 7"; echo "copy 0"; echo "files 0"; echo "threads 0"; echo "wave 0"; echo "window 0 q"
    echo "bench 0"; echo "bench-moved 0"
    echo "fault 0 0"; echo "fault $AV 1 address_70001234"; echo "fault $AV 2 address_00000000"; echo "fault $AV 3 stack_is_full"
    echo "fault $ILLEGAL 4"; echo "fault $ILLEGAL 5"; echo "fault $ILLEGAL 6 undefined_instruction"
    echo "fault $AV 7 address_70000000"; echo "fault $AV 8 address_70001234"
} > "$OUT/list"
export -f one; export RUN IMAGE OUT
xargs -P "${JOBS:-$(nproc)}" -L 1 bash -c 'one "$0" "$1" "$2" "${3//_/ }"' < "$OUT/list" | tee "$OUT/result"
exit "$(grep -c ^WRONG "$OUT/result")"
