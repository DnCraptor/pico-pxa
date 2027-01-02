#!/bin/bash
# pico-pxa: the firmware of each board, on that board emulated: the picture by HDMI and by VGA, a keyboard and a pad, a PS/2
# mouse, the sound, a network module at the pins. What is not the board's is board.sh's. RUNNER is rp2350-run of
# https://github.com/DnCraptor/picoem, one that knows the key BOARD.
#   tests/boards.sh RUNNER DIR [BOARD|CASE...]    DIR: with both images of each board, as tools/build_all.sh --uart makes them;
#                                             BOARD: m1 m2 PC ol z0 c2, all of them if none is given; or one case, as z0-vga
# Says what is not as it must be, and where the output is; the exit code is the number of such cases.
# SPDX-License-Identifier: MIT
[ -x "$1" ] && [ -d "$2" ] || { sed -n 's/^#   //p' "$0"; exit 2; }
"$1" 2>&1 | grep -q ' BOARD=' || { echo "$1 knows no boards"; exit 2; }
RUN=$(realpath "$1"); DIR=$(realpath "$2"); shift 2
cd "$(dirname "$0")" || exit 2
VERSION=v$(tr -d "\r\n" < ../version.txt | tr " " .)
OUT=${BUILD:-../build-tests}/boards
mkdir -p "$OUT/card"; OUT=$(realpath "$OUT"); ln -sfn "$(realpath ../PXA)" "$OUT/card/PXA"
# On the PiZero murr takes an adapter with a monitor for HDMI (its "strict" probe), so there it is the setting that says VGA
mkdir -p "$OUT/vga/PXA"; cp ../PXA/window.exe "$OUT/vga/PXA/"; printf 'video = vga\r\n' > "$OUT/vga/PXA/config.ini"
COLOURS='17,59=K 33,59=B 65,59=C 81,59=R 97,59=M 113,59=Y 129,59=W 170,68=Y'       # the window of window.exe

# run NAME IMAGE CHECK KEYS...: the script is $OUT/NAME.in, and CHECK is run after it
run() {
    local log="$OUT/$1.txt" image
    image=$(ls "$DIR"/${1%%-*}p2p-PXA-*-$VERSION$2.uf2 2> /dev/null | head -1)
    [ -n "$image" ] || { echo "WRONG  $1: no image of $VERSION in $DIR"; return; }
    if timeout 900 "$RUN" "$image" PSRAM=8 "SD=${CARD:-$OUT/card}" MS=30000 "SCRIPT=$OUT/$1.in" "${@:4}" > "$log" 2>&1 && eval "$3" > "$OUT/$1.check" 2>&1
    then echo "ok     $1"; else echo "WRONG  $1: $log, $OUT/$1.check"; fi
}
SEEN="python3 picture.py \$OUT/\$1-1.png 2 $COLOURS 150,95,30,12=W && python3 picture.py \$OUT/\$1-2.png 2 $COLOURS 150,95,30,12=K && grep -a 'exit code 0,' \$log"
window() {      # window.exe, something typed in it, and its end by Start, if there is a pad, or Escape
    cat << E2
until audio:
wait 1000
console ~C run window.exe~
until wrong
wait 200
picture $OUT/$1-1.png
type mmmmmmmmmmmmmmmmmmmm
wait 200
picture $OUT/$1-2.png
console ~C video~
$([ "$2" ] && printf 'pad Start\nwait 50\npad' || echo 'key Esc')
until OK video
E2
}
# net NAME BOARD GPIO KEYS...: a module with Espressif's AT firmware at that pin and the next one
net() {
    local image=-UART; [ $1 != c2-net ] || { image=; set -- "$@" USB=COMPUTER; }    # its free pins are all of the console's UART
    local d="$OUT/$1" port=$((10000 + $$ % 10000 * 2)) model i
    rm -rf "$d"; mkdir -p "$d/PXA"; cp ../PXA/sock.exe "$d/PXA/"; printf 'network = gpio%s\r\nusb = %s\r\n' "$3" $([ $1 = c2-net ] && echo device || echo host) > "$d/PXA/config.ini"
    python3 net/esp.py 2.2 tcp:$port > "$d/model" 2>&1 & model=$!
    for i in $(seq 100); do grep -q '^ready\|^no way' "$d/model" && break; sleep .1; done
    if grep -q '^ready' "$d/model"; then
        printf 'until network: it is\nconsole ~C run sock.exe %s short~\nuntil OK run\n' "$(sed -n 's/^ready //p' "$d/model")" > "$OUT/$1.in"
        CARD="$d" run "$1" "$image" "grep -a 'exit code 0,' \$log" BOARD=$2 "SERIAL=$3:$port" "${@:4}"
    else echo "skip   $1  $(tail -1 "$d/model")"; fi
    kill $model 2> /dev/null
}
# all PREFIX BOARD FLASH VGA PAD PS2 SOUNDS GPIO; 0 is for what the board has not
all() {
    local b=$1 k="BOARD=$2 FLASH=$3" pad= s
    local vga=; [ $b != z0 ] || vga=SD=$OUT/vga
    [ $5 = 0 ] || pad=PAD=1
    window $b-hdmi $pad > "$OUT/$b-hdmi.in"
    echo "run|$b-hdmi|-UART|$SEEN|SCREEN=HDMI|USB=KEYBOARD|$k|$pad"
    if [ $4 = 1 ]; then window $b-vga > "$OUT/$b-vga.in"; echo "run|$b-vga|-UART|$SEEN|SCREEN=VGA|USB=KEYBOARD|$k|$vga"; fi
    if [ $6 = 1 ]; then
        cat > "$OUT/$b-ps2.in" << E2
wait 6000
type run window.exe\\r
wait 1500
mouse -400 -300
wait 100
mouse 100 160
wait 50
hold
wait 50
mouse 100 0
wait 50
drop
mouse 0 60
wait 50
picture $OUT/$b-ps2.png
E2
        echo "run|$b-ps2||python3 picture.py \$OUT/\$1.png 2 $COLOURS 150,158,1,5=R 150,130=W|SCREEN=VGA|KEYBOARD=1|MOUSE=1|$k|$vga"
    fi
    for s in ${7//,/ }; do
        printf 'until audio:\nconsole ~C run wave.exe~\nuntil OK run\nwait 200\n' > "$OUT/$b-$s.in"
        echo "run|$b-$s|-UART|python3 wav.py \$OUT/\$1.wav $([ $s = pwm ] && echo 8)|SOUND=$s|RECORD=$OUT/$b-$s.wav|$k"
    done
    echo "net|$b-net|$2|$8|FLASH=$3"
}
{
    all m2 M2 16 1 1 1 i2s,pwm 38
    all m1 M1 4 1 1 1 i2s,pwm 20        # a Pico 2 in the socket: 4 MB of flash
    all PC PC 4 1 1 1 pwm 10
    all ol RP2350PC 16 0 0 0 i2s 4
    all z0 PIZERO 16 1 1 1 i2s,pwm 22
    all c2 CORE2 16 0 0 0 i2s 2
} > "$OUT/list"
export -f run net; export RUN DIR OUT VERSION
B=${*:-.*}; grep -E "^[a-z]+\|(${B// /|})[-|]" "$OUT/list" | sed 's/|BOARD=\([^ |]*\) /|BOARD=\1|/; s/|$//' |
    xargs -d '\n' -P "${JOBS:-$(nproc)}" -I {} bash -c 'IFS="|" read -r -a a <<< "$0"; "${a[@]}"' {} | tee "$OUT/result"
exit "$(grep -c ^WRONG "$OUT/result")"
