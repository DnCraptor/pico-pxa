#!/bin/bash
# pico-pxa: the translator against qemu's PXA255.
#   tests/run.sh [SEEDS]     random instruction tests with that many seeds (default 20)
#   ARENA_KB=24 tests/run.sh           a small arena: many flushes
#   DEFS=-DTRAP_HIST tests/run.sh      also says which instructions are interpreted, and how often
# Needs gcc-arm-none-eabi, newlib, qemu-user and qemu-system-arm.
# SPDX-License-Identifier: MIT
set -e -o pipefail
cd "$(dirname "$0")"
SEEDS=${1:-20}; CASES=${CASES:-400}
B=${BUILD:-../build-tests}
mkdir -p "$B"
G="arm-none-eabi-gcc -marm -march=armv5te -mfloat-abi=soft --specs=rdimon.specs -O2 -Wall"
M="arm-none-eabi-gcc -mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=softfp -O2 -g -Wall -Wextra -ffreestanding -fno-tree-loop-distribute-patterns -nostartfiles"
LOW=-Wl,-Ttext-segment=0x10000,--build-id=none        # a fixed EXE: 0x00010000
HIGH=-Wl,-Ttext-segment=0x80100000,--build-id=none    # relocated: guest address = host address
SMALL=${ARENA_KB:-160}

$M -DARENA_KB="$SMALL" ${DEFS:-} -I../src/xlat -T m33/link.ld m33/start.S m33/main.c ../src/xlat/{xlat.c,xlat_interp.c,xlat_rt.S} -o "$B/xlat.elf" -lgcc

m33() { qemu-system-arm -M mps2-an505 -nographic -monitor none -serial none -icount shift=0 \
        -semihosting-config enable=on,target=native,arg=xlat,arg="$1" -kernel "$B/xlat.elf"; }
pxa() { qemu-arm -cpu pxa255 "$1"; }
check() { # name [the name of the one whose output is expected]
    [ -n "$2" ] || pxa "$B/$1.elf" > "$B/$1.want" 2>/dev/null
    [ -z "$2" ] || cp "$B/$2.want" "$B/$1.want"
    timeout 120 bash -c "m33 '$B/$1.elf'" > "$B/$1.out" 2>&1 || true
    grep -v '^\[xlat\]' "$B/$1.out" | sed -e :a -e '/^\n*$/{$d;N;ba' -e '}' > "$B/$1.got"
    if diff -q "$B/$1.want" "$B/$1.got" > /dev/null; then echo "ok   $1  $(grep '^\[xlat\]' "$B/$1.out")"
    else echo "FAIL $1"; diff "$B/$1.want" "$B/$1.got" | head -${LINES_SHOWN:-6}; return 1; fi
}

one_prog() { # both, in turn: the second is compared with the first one's output
    local at L ref bad=0
    for at in low high; do
        L=$LOW; ref=; [ $at = high ] && { L=$HIGH; ref=prog-low; }      # qemu-user has no heap for an ELF up there
        $G $L guest/prog.c -o "$B/prog-$at.elf" -lm
        check prog-$at $ref || bad=1
    done
    return $bad
}
one_seed() {
    # a stack inside a fixed EXE's own data is what the low window cannot have (docs, 3.4)
    local s=$1 at=low L=$LOW SP=; [ $((s % 2)) = 0 ] && { at=high; L="$HIGH -DOWN_STACK"; SP=sp; }
    python3 guest/gen_random.py "$s" "$CASES" $SP > "$B/r$s.S"
    $G $L guest/random_main.c guest/random_rt.S "$B/r$s.S" -o "$B/r$s-$at.elf"
    check "r$s-$at"
}
export -f m33 pxa check one_prog one_seed
export B G LOW HIGH CASES
{ echo one_prog; seq -f 'one_seed %.0f' 1 "$SEEDS"; } | xargs -P "$(nproc)" -I{} bash -c '{}'
