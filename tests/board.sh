#!/bin/bash
# pico-pxa: the firmware itself, with the programs of ../PXA, on an emulated board: RP2350, 16 MB of flash, 8 MB of
# PSRAM, an SD card; then with a monitor, a keyboard, a pad, a DAC. The emulator is rp2350-run of
# https://github.com/DnCraptor/picoem.
#   tests/board.sh RUNNER IMAGE [SECOND]     IMAGE: the build whose console is the UART, .uf2, .elf or .bin
#                                            SECOND: the other build, for the mouse, which has the UART's pins
# Says what is not as it must be, and where the whole output is; the exit code is the number of such programs.
# SPDX-License-Identifier: MIT
[ -x "$1" ] && [ -f "$2" ] || { sed -n 's/^#   //p' "$0"; exit 2; }
RUN=$(realpath "$1"); IMAGE=$(realpath "$2"); SECOND=${3:+$(realpath "$3")}
cd "$(dirname "$0")" || exit 2
OUT=${BUILD:-../build-tests}/board
mkdir -p "$OUT/card"; OUT=$(realpath "$OUT"); ln -sfn "$(realpath ../PXA)" "$OUT/card/PXA"

# one PROGRAM EXIT_CODE [ARGUMENT] [WHAT IT MUST SAY]
one() {
    local log="$OUT/${1##*/}$3.txt"
    timeout 300 "$RUN" "$IMAGE" FLASH=16 PSRAM=8 "SD=$OUT/card" MS=30000 "INPUT=~C run $1.exe $3~" "UNTIL=OK run" > "$log" 2>&1
    if grep -aq "^exit code $2," "$log" && ! grep -aq WRONG "$log" && grep -aqF -- "${4:-exit code}" "$log"; then
        echo "ok     $1 $3"
    else
        echo "WRONG  $1 $3: $(realpath "$log")"
    fi
}
AV=-1073741819; ILLEGAL=-1073741795                     # an access violation, an illegal instruction
{
    echo "ce-fixed 7"; echo "ce-moved 7"; echo "copy 0"; echo "files 0"; echo "threads 0"; echo "wave 0"; echo "window 0 q"; echo "dialog 0 q"; echo "common 0 q write_over:_ok"
    echo "bench 0"; echo "bench-moved 0"; echo "bench-thumb 0"; echo "dll/dll-thumb 0 n at_the_end:_g0+_d0+_a0+_b0+"
    echo "dll/dll 0 n at_the_end:_g0+_d0+_a0+_b0+"; echo "dll/dll 42 quit at_the_end:_g0+_d0+_a0+_b0+"; echo "dll/dll $AV fault that_is_alpha.dll"
    echo "fault 0 0"; echo "fault $AV 1 address_70001234"; echo "fault $AV 2 address_00000000"; echo "fault $AV 3 stack_is_full"
    echo "fault $ILLEGAL 4"; echo "fault $ILLEGAL 5"; echo "fault $ILLEGAL 6 undefined_instruction"
    echo "fault $AV 7 address_70000000"; echo "fault $AV 8 address_70001234"
} > "$OUT/list"

# What a user sees and hears: window.exe with three pictures; wave.exe; window.exe with a mouse; dialog.exe with keys (its
# list, its menu, a message box, back) and with a mouse (a combo box comes down, its third line is taken); common.exe with keys
# (a list view, the property sheet from the menu, back) and as a Pocket PC with a mouse (the tab of the tree, its cross).
# with NAME IMAGE CHECK KEYS...: the script is $OUT/NAME.in, and CHECK is run after it
with() {
    local log="$OUT/$1.txt"
    if timeout 300 "$RUN" "$2" FLASH=16 PSRAM=8 "SD=$OUT/card" MS=30000 "SCRIPT=$OUT/$1.in" "${@:4}" > "$log" 2>&1 && eval "$3" > "$OUT/$1.check" 2>&1
    then echo "ok     $1"; else echo "WRONG  $1: $log, $OUT/$1.check"; fi
}
COLOURS='17,59=K 33,59=B 65,59=C 81,59=R 97,59=M 113,59=Y 129,59=W 170,68=Y'       # the window of window.exe
TALL='key Win+F11
key Down
key Down
key Down
key Right
key Enter
wait 100'                                               # the settings: the programs' screen is 240x320
for i in hdmi vga tall; do cat > "$OUT/$i.in" << E; done
until audio:
wait 100
$([ $i != tall ] || echo "$TALL")
console ~C run window.exe~
until wrong
wait 200
picture $OUT/$i-1.png
type mmmmmmmmmmmmmmmmmmmm
wait 100
picture $OUT/$i-2.png
console ~C video~
pad Start
wait 50
pad
until OK video
E
cat > "$OUT/sound.in" << E
until audio:
console ~C run wave.exe~
until OK run
wait 200
E
cat > "$OUT/mouse.in" << E
wait 4700
type run window.exe\\r
wait 900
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
picture $OUT/mouse.png
E
cat > "$OUT/keys.in" << E
until audio:
console ~C run dialog.exe show~
wait 500
picture $OUT/keys-1.png
key Alt+M
wait 50
key Down
key Down
wait 50
picture $OUT/keys-2.png
key Enter
key Alt+S
wait 100
picture $OUT/keys-3.png
key Esc
wait 100
picture $OUT/keys-4.png
key Enter
wait 100
key Esc
wait 100
key Esc
until OK run
E
cat > "$OUT/choose.in" << E
wait 4700
type run dialog.exe show\\r
wait 900
mouse -400 -300
wait 100
mouse 302 126
wait 50
click
wait 100
picture $OUT/choose-1.png
mouse -20 45
wait 50
click
wait 100
picture $OUT/choose-2.png
E
cat > "$OUT/bars.in" << E
until audio:
console ~C run common.exe show~
wait 1000
picture $OUT/bars-1.png
key Alt+F
wait 50
key Down
key Down
wait 50
key Enter
wait 300
picture $OUT/bars-2.png
key Esc
wait 200
picture $OUT/bars-3.png
key Esc
until OK run
E
cat > "$OUT/pocket.in" << E
wait 4700
type run common.exe ppc\\r
wait 1300
mouse -400 -300
wait 100
mouse 48 38
wait 50
click
wait 200
picture $OUT/pocket.png
E
SEEN="python3 picture.py \$OUT/\$1-1.png \$SCALE $COLOURS 150,95,30,12=W && python3 picture.py \$OUT/\$1-2.png \$SCALE $COLOURS 150,95,30,12=K && grep -a 'exit code 0,' \$log"
{
    echo "hdmi|$IMAGE|SCALE=2; $SEEN && grep -a 'late IRQs 0, FIFO found empty 0, resyncs 0' \$log|SCREEN=HDMI|KEYBOARD=1|PAD=1"
    echo "vga|$IMAGE|SCALE=2; $SEEN && grep -a 'late 0, stalls 0' \$log|SCREEN=VGA|KEYBOARD=1|PAD=1"
    echo "tall|$IMAGE|SCALE=1.5; $SEEN && grep -a 'late 0, stalls 0' \$log|SCREEN=VGA|KEYBOARD=1|PAD=1"
    echo "keys|$IMAGE|python3 picture.py \$OUT/keys-1.png 2 85,137,2,2=B 85,123=W 150,13,2,2=B && python3 picture.py \$OUT/keys-2.png 2 90,123,2,2=B 90,107=W && python3 picture.py \$OUT/keys-3.png 2 150,13,2,2=W 150,73,2,2=B 31,110,42,1=B && python3 picture.py \$OUT/keys-4.png 2 150,13,2,2=B 90,123=W 85,137,2,2=B && grep -a 'exit code 0,' \$log|SCREEN=HDMI|KEYBOARD=1"
    echo "bars|$IMAGE|python3 picture.py \$OUT/bars-1.png 2 80,112,20,4=B 80,100,20,4=W && python3 picture.py \$OUT/bars-2.png 2 150,30,20,2=B && python3 picture.py \$OUT/bars-3.png 2 80,112,20,4=B 80,100,20,4=W && grep -a 'exit code 0,' \$log|SCREEN=HDMI|KEYBOARD=1"
    echo "sound|$IMAGE|python3 wav.py \$OUT/sound.wav|SOUND=I2S|RECORD=$OUT/sound.wav"
    [ -z "$SECOND" ] || echo "mouse|$SECOND|python3 picture.py \$OUT/mouse.png 2 $COLOURS 150,158,1,5=R 150,130=W|SCREEN=HDMI|KEYBOARD=1|MOUSE=1"
    [ -z "$SECOND" ] || echo "choose|$SECOND|python3 picture.py \$OUT/choose-1.png 2 215,180,2,2=K && python3 picture.py \$OUT/choose-2.png 2 217,119,6,12=B|SCREEN=HDMI|KEYBOARD=1|MOUSE=1"
    [ -z "$SECOND" ] || echo "pocket|$SECOND|python3 picture.py \$OUT/pocket.png 2 45,53,20,2=B 90,60,4,4=W 150,10,8,8=B|SCREEN=HDMI|KEYBOARD=1|MOUSE=1"
} > "$OUT/list2"
export -f one with; export RUN IMAGE OUT
{
    sed 's/^/one /' "$OUT/list"
    sed 's/^/with /' "$OUT/list2"
} | xargs -d '\n' -P "${JOBS:-$(nproc)}" -I {} bash -c '
    if [[ $0 == one* ]]; then read -r _ a b c d <<< "$0"; one "$a" "$b" "$c" "${d//_/ }"
    else IFS="|" read -r -a a <<< "${0#with }"; with "${a[@]}"; fi' {} | tee "$OUT/result"
exit "$(grep -c ^WRONG "$OUT/result")"
