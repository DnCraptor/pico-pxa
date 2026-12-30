#!/bin/bash
# pico-pxa: the translator against qemu's PXA255, and CE programs on the native API.
#   tests/run.sh [SEEDS]     random instruction tests with that many seeds (default 20), as many of Thumb code
#   ARENA_KB=24 tests/run.sh           a small arena: many flushes
#   DEFS=-DTRAP_HIST tests/run.sh      also says which instructions are interpreted, and how often
#   tests/run.sh exe FILE [ARGUMENTS]  runs a CE program (ARM), whatever it needs. FILE.img, 2 MB or more, is its card,
#                                      FILE.input what the keyboard and the mouse do (m33/ce.c); shot.py: its pictures;
#                                      FILE.wav, if it is there, gets the sound; FILE.net: a network (m33/wire.c)
#   tests/run.sh sweep FILE            translates all of a program of Microsoft's compiler, runs nothing
#   tests/run.sh bench                 host instructions run for one guest instruction
#   tests/run.sh pxa                   builds the programs in ../PXA, for the SD card
# Needs gcc-arm-none-eabi, newlib, qemu-user, qemu-system-arm and, for the resources of a program, windres of MinGW
# (binutils-mingw-w64-x86-64). For the modem of tests/net: the Pico SDK's lwIP (PICO_SDK_PATH), root, /dev/net/tun.
# SPDX-License-Identifier: MIT
set -e -o pipefail
MODE=; case "$1" in exe|sweep) MODE=$1; FILE=$(realpath "$2");; bench|pxa) MODE=$1;; esac
cd "$(dirname "$0")"
if [ "$MODE" = pxa ]; then
    exe() { python3 ../tools/cepe.py -o "../PXA/$1.exe" "${@:2}"; }
    exe ce-fixed ce/hello.c; exe ce-moved --reloc ce/hello.c
    exe bench ce/bench.c; exe bench-moved --reloc ce/bench.c; exe bench-thumb --thumb ce/bench.c
    exe copy ce/copy.c; exe threads ce/threads.c; exe files ce/files.c; exe fault ce/fault.c; exe window ce/window.c; exe wave ce/wave.c; exe code ce/code.c; exe seh ce/seh.S ce/seh.c; exe map ce/map.c; exe font ce/font.c; exe sock ce/sock.c; exe inet ce/inet.c; exe tls ce/tls.c
    exe dialog --rc ce/dialog.rc ce/dialog.c; exe common --rc ce/common.rc ce/common.c; exe shell --rc ce/shell.rc ce/shell.c
    mkdir -p ../PXA/cab; exe cab/cab ce/cab.c; python3 cab.py ../PXA/cab
    mkdir -p ../PXA/dll; bash dlls.sh ../PXA/dll "dll.exe dll-thumb.exe"
    exit
fi
SEEDS=${1:-20}; CASES=${CASES:-400}
B=${BUILD:-../build-tests}
mkdir -p "$B"
G="arm-none-eabi-gcc -marm -march=armv5te -mfloat-abi=soft --specs=rdimon.specs -O2 -Wall"
M="arm-none-eabi-gcc -mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=softfp -O2 -g -Wall -Wextra -nostartfiles"
LOW=-Wl,-Ttext-segment=0x10000,--build-id=none        # a fixed EXE: 0x00010000
HIGH=-Wl,-Ttext-segment=0x80100000,--build-id=none    # relocated: guest address = host address

X="../src/xlat/xlat.c ../src/xlat/xlat_interp.c ../src/xlat/xlat_rt.S m33/start.S m33/host.c"
I="-I../src/xlat -I../src/ce -Im33 -DARENA_KB=${ARENA_KB:-160} ${DEFS:-}"
build_elf() { $M $I -T m33/link.ld m33/elf.c $X -o "$B/xlat.elf" -lc -lgcc; }
FAT=../frank-sdk/drivers/storage/fatfs                  # git submodule update --init
build_fat() { $M -w -DFF_USE_CHMOD=1 -c $FAT/ff.c -o "$B/ff.o"; $M -w -c $FAT/ffunicode.c -o "$B/ffunicode.o"; }
SDK=${PICO_SDK_PATH:-~/.pico-sdk/sdk/2.3.1}; NET="$(ls ../src/net/*.c | grep -v stack.c)"
if [ -f "$SDK/lib/lwip/src/core/tcp.c" ]; then
    NET="-DWITH_LWIP -isystem $SDK/lib/lwip/src/include -isystem $SDK/src/rp2_common/pico_lwip/include ../src/net/*.c"
    for f in init def dns inet_chksum ip mem memp netif pbuf tcp tcp_in tcp_out timeouts udp ipv4/icmp ipv4/ip4 ipv4/ip4_addr; do NET="$NET $SDK/lib/lwip/src/core/$f.c"; done
fi
TLS="$SDK/lib/mbedtls"; TLS_FLAGS=("-DMBEDTLS_CONFIG_FILE=<tls_config.h>" -I../src/net -isystem "$TLS/include")
[ -f "$TLS/library/ssl_tls12_client.c" ] || { echo "no Mbed TLS in the Pico SDK, $SDK. There: git submodule update --init lib/mbedtls"; exit 1; }
build_tls() { # its files are those of CMakeLists.txt
    local f; mkdir -p "$B/tls"; rm -f "$B"/tls/*.o "$B/tls.a"
    for f in $(sed -n '/^set(TLS_FILES/,/)/p' ../CMakeLists.txt | tr -d '()' | sed 's/^set *TLS_FILES//'); do echo "$f"; done | xargs -P 4 -I@ $M "${TLS_FLAGS[@]}" -c "$TLS/library/@.c" -o "$B/tls/@.o" && arm-none-eabi-ar rcs "$B/tls.a" "$B"/tls/*.o; }
build_ce() { $M $I $2 "${TLS_FLAGS[@]}" '-DTLS_ROOTS="../src/net/roots.bin"' m33/wire.c $NET -isystem $FAT -DBLOCK_TEST -DCE_MAP_FROM=65536 -DCE_ROM_LEAST=65536 '-DCE_FONTS="../src/ce/fonts/"' -T m33/link.ld m33/ce.c $X ../src/ce/*.c "$B/ff.o" "$B/ffunicode.o" "$B/tls.a" -o "$B/$1.elf" -lm -lc -lgcc; }

m33() { # harness program [arguments, "" for none]
    qemu-system-arm -M mps2-an505 -nographic -monitor none -serial none -icount shift=0,sleep=off \
        -semihosting-config enable=on,target=native,arg=x,arg="$2${3+ $3}" -kernel "$B/$1.elf"; }
[ -f $FAT/ff.c ] || { echo "no FatFs: git submodule update --init"; exit 1; }
build_fat; build_tls
case $MODE in
exe) build_ce ce; m33 ce "$FILE" "${@:3}"; exit;;
sweep) build_ce sweep -DXLAT_SWEEP; m33 sweep "$FILE"; exit;;
esac
build_elf & P1=$!
build_ce ce & P2=$!
# Threads change after some thousand instructions, a "millisecond" is 5050 long, the arena is small
# and the program is stopped for the menus, with its files closed, again and again; freed memory is overwritten
[ -n "$MODE" ] || ARENA_KB=24 I="$I -UARENA_KB -DARENA_KB=24" build_ce hard "-DMS=101 -DCE_QUANTUM=1 -DPAUSE_EVERY=61 -DROM_MOST=0x30000 -DPOISON" & P3=$!
wait $P1; wait $P2; wait $P3
if [ -n "$MODE" ]; then
    # Rounds 2 to 5, so that starting and translating do not count. The timer: 50 instructions.
    for n in 1 5; do for at in low high low-thumb high-thumb; do
        case $at in low*) L=$LOW;; *) L=$HIGH;; esac; case $at in *thumb) L="$L -mthumb";; esac
        $G $L -DN=$n guest/bench.c -o "$B/bench-$at-$n.elf"
        m33 xlat "$B/bench-$at-$n.elf" 2>&1 | sed -n 's/.*timer //p' > "$B/bench-$at-$n.t" &
    done; for t in '' -thumb; do qemu-arm -cpu pxa255 -one-insn-per-tb -d exec,nochain -D /dev/stderr "$B/bench-low$t-$n.elf" 2>&1 >/dev/null | grep -c '^Trace' > "$B/bench$t-$n.g" & done; done
    wait
    for at in high low high-thumb low-thumb; do
        t=; case $at in *thumb) t=-thumb;; esac
        g=$(($(cat "$B/bench$t-5.g") - $(cat "$B/bench$t-1.g")))
        h=$((($(cat "$B/bench-$at-5.t") - $(cat "$B/bench-$at-1.t")) * 50))
        echo "$at: $g guest instructions, $h host, $((h * 100 / g))/100"
    done
    exit
fi

pxa() { qemu-arm -cpu pxa255 "$1"; }
verdict() { # name expected
    if diff -q "$2" "$B/$1.got" > /dev/null; then echo "ok   $1  $(grep '^\[xlat\]' "$B/$1.out")"
    else echo "FAIL $1"; diff "$2" "$B/$1.got" | head -${LINES_SHOWN:-6}; return 1; fi
}
check() { # name [the name of the one whose output is expected]
    [ -n "$2" ] || pxa "$B/$1.elf" > "$B/$1.want" 2>/dev/null
    timeout 120 bash -c "m33 xlat '$B/$1.elf'" > "$B/$1.out" 2>&1 || true
    grep -v '^\[xlat\]' "$B/$1.out" | sed -e :a -e '/^\n*$/{$d;N;ba' -e '}' > "$B/$1.got"
    verdict $1 "$B/${2:-$1}.want"
}
one_prog() { # all, in turn: the others are compared with the first one's output
    local at L ref= bad=0
    for at in low high thumb thumb-high; do
        L=$LOW; case $at in *high) L=$HIGH;; esac                       # qemu-user has no heap for an ELF up there
        case $at in thumb*) L="$L -mthumb";; esac                       # with newlib as Thumb code, too
        $G $L guest/prog.c -o "$B/prog-$at.elf" -lm
        check prog-$at $ref || bad=1
        ref=prog-low
    done
    return $bad
}
one_seed() { # seed [thumb]
    # a stack inside a fixed EXE's own data is what the low window cannot have (docs, 3.4)
    local s=$1 n=${2:0:1}$1 at=low L=$LOW SP=; [ $((s % 2)) = 0 ] && { at=high; L="$HIGH -DOWN_STACK"; SP=sp; }
    n=${n/#$s/r$s}
    python3 guest/gen_random.py "$s" "$CASES" $SP $2 > "$B/$n.S"
    $G $L guest/random_main.c guest/random_rt.S "$B/$n.S" -o "$B/$n-$at.elf"
    check "$n-$at"
}
one_ce() { # a CE program (PE), against a text checked by hand
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:2}" ce/hello.c || { echo "FAIL $1"; return 1; }
    timeout 60 bash -c "m33 ce '$B/$1.exe'" > "$B/$1.out" 2>&1 || true
    grep -v '^\[xlat\]\|^\[ce\] at' "$B/$1.out" | sed -e 's/instance [0-9a-f]*/instance X/' \
        -e 's/(.*) is not there/(...) is not there/' -e '/^$/d' > "$B/$1.got"
    verdict $1 ce/hello.want
}
one_copy() { # large blocks: src/ce/block.c
    python3 ../tools/cepe.py -o "$B/copy.exe" ce/copy.c && m33 ce "$B/copy.exe" > "$B/copy.out" 2>&1 || true
    if grep -q ': 0 bytes wrong' "$B/copy.out" && grep -q '^\[xlat\] 259 copies' "$B/copy.out"; then echo "ok   copy  $(grep wrong "$B/copy.out")"
    else echo "FAIL copy"; cat "$B/copy.out"; return 1; fi
}
one_flash() { # name harness blocks: an EXE whose first part goes into flash
    python3 ../tools/cepe.py -o "$B/$1.exe" ce/flash.c && timeout 60 bash -c "m33 $2 '$B/$1.exe'" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && grep -q "^\[ce\] 000${3}0000 bytes in flash, $3 blocks written, then 0" "$B/$1.out"; then echo "ok   $1  $(grep right "$B/$1.out")"
    else echo "FAIL $1"; cat "$B/$1.out"; return 1; fi
}
one_threads() { # name harness [--reloc]: ce/threads.c, or ce/code.c for a name that starts with "code"
    local f=threads; case $1 in code*) f=code;; esac
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/$f.c && timeout 60 bash -c "m33 $2 '$B/$1.exe'" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out"; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_window() { # name harness [--reloc]
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/window.c && timeout 60 bash -c "m33 $2 '$B/$1.exe' quick" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && [ "$(grep '^\[pointer\]\|^over' "$B/$1.out" | tr -d '\r' | paste -sd,)" = '[pointer] 1,[pointer] 0,over GAPI,[pointer] 1,over a window,[pointer] 0,over GAPI,[pointer] 1' ]; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_dialog() { # name harness [--reloc]
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" --rc ce/dialog.rc ce/dialog.c && timeout 60 bash -c "m33 $2 '$B/$1.exe' quick" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out"; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_common() { # name harness [--reloc]: with a card, for the dialogs that ask for a file
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" --rc ce/common.rc ce/common.c && rm -f "$B/$1.exe.img" && truncate -s 2M "$B/$1.exe.img" && timeout 60 bash -c "m33 $2 '$B/$1.exe' quick" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && grep -q 'to write over: ok' "$B/$1.out"; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_dll() { # name harness [--reloc] [--thumb]: with its DLLs on the card; the program ends by itself, by another thread, by a DLL's fault
    local d="$B/$1" i; rm -rf "$d"; mkdir -p "$d"; bash dlls.sh "$d" dll.exe "${@:3}" || { echo "FAIL $1"; return 1; }
    for i in "$d"/*.dll; do realpath "$i"; done > "$d/dll.exe.card"
    for i in normal quit fault; do truncate -s 0 "$d/dll.exe.img"; truncate -s 2M "$d/dll.exe.img"; timeout 60 bash -c "m33 $2 '$d/dll.exe' $i" > "$B/$1-$i.out" 2>&1 || true; done
    if grep -q '^exit code 0' "$B/$1-normal.out" && grep -q '^exit code 42' "$B/$1-quit.out" && [ "$(grep -c '^at the end: g0+ d0+ a0+ b0+' "$B/$1-normal.out" "$B/$1-quit.out" | sed 's/.*://' | paste -sd,)" = 1,1 ] &&
        grep -q '^that is alpha.dll + 1' "$B/$1-fault.out"; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1-normal.out")"
    else echo "FAIL $1"; grep -v ': ok' "$B/$1-normal.out" "$B/$1-quit.out"; cat "$B/$1-fault.out"; return 1; fi
}
one_shell() { # name harness [--reloc] [--thumb]: it starts itself three times
    local d="$B/$1"; mkdir -p "$d"
    python3 ../tools/cepe.py -o "$d/shell.exe" "${@:3}" --rc ce/shell.rc ce/shell.c && realpath "$d/shell.exe" > "$d/shell.exe.card" && truncate -s 0 "$d/shell.exe.img" && truncate -s 2M "$d/shell.exe.img" && timeout 60 bash -c "m33 $2 '$d/shell.exe' ''" > "$B/$1.out" 2>&1 || true
    if [ "$(grep -a '^exit code\|^\[next\]\|WRONG' "$B/$1.out" | tr -d '\r' | paste -sd,)" = 'exit code 0,[next] \shell.exe opened "\a shell test.pxt",exit code 0,[next] \Storage Card\PXA\test.exe ,exit code 0,[next] \Storage Card\PXA\shell.exe last,exit code 0' ]; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"
    else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_cab() { # name harness [--reloc] [--thumb]: it opens the CABs of cab.py, and each is installed in between
    local d="$B/$1"; mkdir -p "$d" && python3 cab.py "$d" && python3 ../tools/cepe.py -o "$d/cab.exe" "${@:3}" ce/cab.c && realpath "$d"/*.cab > "$d/cab.exe.card" && rm -f "$d/cab.exe.img" && truncate -s 2M "$d/cab.exe.img" && timeout 60 bash -c "m33 $2 '$d/cab.exe' ''" > "$B/$1.out" 2>&1 || true
    if [ "$(grep -a '^exit code\|^installed:\|WRONG' "$B/$1.out" | tr -d '\r' | paste -sd,)" = 'exit code 0,installed: 1,exit code 0,installed: 1,exit code 0,installed: 1,exit code 0,installed: 0,exit code 0,installed: 0,exit code 0,installed: 0,exit code 0' ]
    then echo "ok   $1  $(grep -c ': ok' "$B/$1.out") lines"; else echo "FAIL $1"; grep -av ': ok' "$B/$1.out"; return 1; fi
}
one_wave() { # name harness [--reloc]: what it says itself, and what was heard
    rm -f "$B/$1.exe.wav"; touch "$B/$1.exe.wav"
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/wave.c && timeout 60 bash -c "m33 $2 '$B/$1.exe'" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && python3 wav.py "$B/$1.exe.wav" >> "$B/$1.out" 2>&1; then echo "ok   $1  $(tail -1 "$B/$1.out")"
    else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_files() { # name harness [--reloc]: twice with the same card, on which the registry stays
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/files.c && rm -f "$B/$1.exe.img" && truncate -s 2M "$B/$1.exe.img" || return 1
    for i in 1 2; do timeout 60 bash -c "m33 $2 '$B/$1.exe'" || true; done > "$B/$1.out" 2>&1
    if [ "$(grep -c '^exit code 0' "$B/$1.out")" = 2 ] && grep -q 'this was run 2' "$B/$1.out"; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out" | tail -1)"
    else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_map() { # name harness [--reloc] [--thumb]: a view that is left open is in the file afterwards, also if the program falls
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/map.c && rm -f "$B/$1.exe.img" && truncate -s 2M "$B/$1.exe.img" || return 1
    for i in '' fault ''; do timeout 60 bash -c "m33 $2 '$B/$1.exe' '$i'" || true; done > "$B/$1.out" 2>&1
    if [ "$(grep '^exit code\|wrong;' "$B/$1.out" | tr -d '\r' | paste -sd,)" = '0 wrong; this was run 1,exit code 0,0 wrong; this was run 2,exit code 3221225477,0 wrong; this was run 3,exit code 0' ]
    then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out" | tail -1)"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_font() { # name harness [--reloc] [--thumb]: with a card, for the font that it writes
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/font.c && rm -f "$B/$1.exe.img" && truncate -s 2M "$B/$1.exe.img" && timeout 60 bash -c "m33 $2 '$B/$1.exe' quick" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && [ "$(grep -c ': ok' "$B/$1.out")" = 34 ]; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_sock() { # name harness [--reloc] [--thumb]: between the threads of the program
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/sock.c && timeout 60 bash -c "m33 $2 '$B/$1.exe' none" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && [ "$(grep -c ': ok' "$B/$1.out")" = 44 ]; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_inet() { # name harness [--reloc] [--thumb]: with a server in the program
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/inet.c && timeout 60 bash -c "m33 $2 '$B/$1.exe'" > "$B/$1.out" 2>&1 || true
    if grep -q '^exit code 0' "$B/$1.out" && [ "$(grep -c ': ok' "$B/$1.out")" = 37 ]; then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out")"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
one_net() { # name esp|modem VERSION [falls|cold|inet|tls]: over a model of a module (net/), in real time; inet, tls: wininet.dll
    local d="$B/$1" i n=58 w=pins words= net= p=sock; [ $2 = esp ] || w=usb; [ "$4" != inet ] || { p=inet; n=90; }; [ "$4" != tls ] || { p=tls; n=25; }
    case $3$4 in 1.3) n=57; words=old;; *falls) n=43; words=breaks;; *cold) net="list\njoin home secret"; [ $2 = modem ] || net="$net, word";; esac
    rm -rf "$d"; mkdir -p "$d"; : > "$d/model"; python3 ../tools/cepe.py -o "$d/$p.exe" ce/$p.c || { echo "FAIL $1"; return 1; }
    printf "$w\n$net\n" > "$d/$p.exe.net"; [ $p = sock ] || truncate -s 2M "$d/$p.exe.img"
    python3 net/$2.py $3 "$d/wire" "$d/control" $(echo $4 | grep "falls\|cold") > "$d/model" 2>&1 & local model=$!
    for i in $(seq 100); do grep -q '^ready\|^no way' "$d/model" && break; sleep .1; done
    [ $w = pins ] || [ -f "$SDK/lib/lwip/src/core/tcp.c" ] || echo "no way: no lwIP" >> "$d/model"
    if grep -q '^no way' "$d/model"; then echo "skip $1  $(grep '^no way' "$d/model")"; kill $model 2> /dev/null; return 0; fi
    timeout 100 qemu-system-arm -M mps2-an505 -nographic -monitor none -serial "unix:$d/wire" -serial "unix:$d/control" \
        -semihosting-config enable=on,target=native,arg=x,arg="$d/$p.exe $(sed -n 's/^ready //p' "$d/model") $words" -kernel "$B/ce.elf" > "$B/$1.out" 2>&1 || true
    kill $model 2> /dev/null; wait $model 2> /dev/null
    if grep -q '^exit code 0' "$B/$1.out" && [ "$(grep -c ': ok' "$B/$1.out")" = $n ] && ! grep -q 'joined: no' "$B/$1.out"; then echo "ok   $1  $(grep 'KB/s\|a break\|^[0-9]* ms' "$B/$1.out" | tr -d '\r' | paste -sd,)"
    else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; grep Error "$d/model"; return 1; fi
}
one_fault() { # name [--thumb]: the program ends, its file is closed, and the next one runs
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:2}" ce/fault.c && rm -f "$B/$1.exe.img" && truncate -s 2M "$B/$1.exe.img" || return 1
    for i in 1 2 3 4 5 6 7 8 0; do timeout 60 bash -c "m33 ce '$B/$1.exe' $i" || true; done > "$B/$1.out" 2>&1
    if grep '^the last\|^exit' "$B/$1.out" | sed 's/^exit code //' | diff - ce/fault.want > "$B/$1.got"; then echo "ok   $1  $(grep -c '^fault: ' "$B/$1.out") faults"
    else echo "FAIL $1"; cat "$B/$1.got" "$B/$1.out"; return 1; fi
}
one_seh() { # name harness [--reloc] [--thumb]: it catches its exceptions, then what nobody catches ends it
    python3 ../tools/cepe.py -o "$B/$1.exe" "${@:3}" ce/seh.S ce/seh.c && for i in "" raise throw terminate filter; do timeout 60 bash -c "m33 $2 '$B/$1.exe' $i" || true; done > "$B/$1.out" 2>&1
    if [ "$(grep '^exit code\|wrong$\|WRONG\|^\[ce\] exc\|own end' "$B/$1.out" | tr -d '\r' | sed 's/, test.exe + [0-9a-f]*$//' | paste -sd,)" = '0 wrong,exit code 0,[ce] exception 1234,exit code 4660,[ce] exception e06d7363, C++ .?AVthing@@,exit code 3765269347,the program'"'"'s own end,exit code 3,exit code 3221225477' ]
    then echo "ok   $1  $(grep '^\[xlat\] regions' "$B/$1.out" | head -1)"; else echo "FAIL $1"; grep -v ': ok' "$B/$1.out"; return 1; fi
}
export -f m33 pxa verdict check one_prog one_seed one_ce one_copy one_flash one_threads one_files one_map one_font one_sock one_inet one_net one_seh one_fault one_window one_dialog one_common one_dll one_wave one_shell one_cab
export B G LOW HIGH CASES SDK
{ echo one_net net-modem-falls modem 4.0.4 falls; echo one_net net-esp-falls esp 1.7 falls; echo one_net net-modem modem 4.0.2; echo one_net net-modem-joins modem 4.0.4 cold
  for i in 1.3 1.7 2.2 5.0; do echo one_net net-esp-$i esp $i; done; echo one_net net-esp-joins esp 2.2 cold
  echo one_net tls-modem modem 4.0.4 tls; echo one_net tls-esp-1.3 esp 1.3 tls; echo one_net tls-esp-2.2 esp 2.2 tls; echo one_net inet-modem modem 4.0.4 inet; echo one_net inet-esp-1.3 esp 1.3 inet; echo one_net inet-esp-1.7 esp 1.7 inet; echo one_net inet-esp-2.2 esp 2.2 inet
  echo one_prog; echo one_copy; echo one_flash flash ce 4; echo one_flash flash-hard hard 3; echo one_fault fault; echo one_ce ce-fixed; echo one_ce ce-moved --reloc; echo one_ce ce-named --reloc --by-name
  echo one_files files ce; echo one_files files-hard hard --reloc
  echo one_map map ce; echo one_map map-hard hard --reloc; echo one_map map-thumb hard --thumb
  echo one_font font ce; echo one_font font-hard hard --reloc; echo one_font font-thumb hard --thumb
  echo one_sock sock ce; echo one_sock sock-hard hard --reloc; echo one_sock sock-thumb hard --thumb
  echo one_inet inet ce; echo one_inet inet-hard hard --reloc; echo one_inet inet-thumb hard --thumb
  echo one_window window ce; echo one_window window-hard hard; echo one_window window-hard-moved hard --reloc
  echo one_dialog dialog ce; echo one_dialog dialog-hard hard; echo one_dialog dialog-hard-moved hard --reloc
  echo one_common common ce; echo one_common common-hard hard; echo one_common common-hard-moved hard --reloc
  echo one_dll dll ce; echo one_dll dll-hard hard; echo one_dll dll-hard-moved hard --reloc
  echo one_shell shell ce; echo one_shell shell-hard hard --reloc; echo one_shell shell-thumb hard --thumb
  echo one_cab cab ce; echo one_cab cab-hard hard --reloc; echo one_cab cab-thumb hard --thumb
  echo one_wave wave ce; echo one_wave wave-hard hard --reloc
  echo one_threads threads ce; echo one_threads threads-hard hard; echo one_threads threads-hard-moved hard --reloc
  echo one_seh seh ce; echo one_seh seh-hard hard; echo one_seh seh-hard-moved hard --reloc; echo one_seh seh-thumb hard --thumb
  echo one_threads code ce; echo one_threads code-hard hard --reloc; echo one_threads code-thumb hard --thumb
  echo one_ce thumb --thumb; echo one_ce thumb-moved --reloc --thumb; echo one_files files-thumb hard --thumb; echo one_window window-thumb hard --thumb
  echo one_dialog dialog-thumb hard --reloc --thumb; echo one_common common-thumb hard --thumb; echo one_dll dll-thumb hard --thumb
  echo one_threads threads-thumb hard --thumb; echo one_threads threads-thumb-moved hard --reloc --thumb; echo one_fault fault-thumb --thumb
  seq -f 'one_seed %.0f' 1 "$SEEDS"; seq -f 'one_seed %.0f thumb' 1 "$SEEDS"; } | xargs -P "$(nproc)" -I{} bash -c '{}'
