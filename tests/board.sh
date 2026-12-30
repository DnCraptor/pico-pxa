#!/bin/bash
# pico-pxa: the firmware itself, with the programs of ../PXA, on an emulated board: RP2350, 16 MB of flash, 8 MB of
# PSRAM, an SD card; then with a monitor, a keyboard, a pad, a DAC, and with a keyboard, a mouse, a stick or a computer in the
# USB port, if the emulator has one. That is rp2350-run of https://github.com/DnCraptor/picoem.
#   tests/board.sh RUNNER IMAGE [SECOND]     IMAGE: the build whose console is the UART, .uf2, .elf or .bin
#                                            SECOND: the usual build, for the PS/2 mouse, which has the UART's pins
# Says what is not as it must be, and where the whole output is; the exit code is the number of such programs.
# SPDX-License-Identifier: MIT
[ -x "$1" ] && [ -f "$2" ] || { sed -n 's/^#   //p' "$0"; exit 2; }
RUN=$(realpath "$1"); IMAGE=$(realpath "$2"); SECOND=${3:+$(realpath "$3")}
cd "$(dirname "$0")" || exit 2
OUT=${BUILD:-../build-tests}/board
mkdir -p "$OUT/card"; OUT=$(realpath "$OUT"); ln -sfn "$(realpath ../PXA)" "$OUT/card/PXA"

# one PROGRAM EXIT_CODE [ARGUMENT, - for none] [WHAT IT MUST SAY]
one() {
    local log="$OUT/${1##*/}$3.txt"
    timeout 300 "$RUN" "$IMAGE" FLASH=16 PSRAM=8 "SD=$OUT/card" MS=30000 "INPUT=~C run $1.exe $3~" "UNTIL=OK run" > "$log" 2>&1
    if grep -aq "^exit code $2," "$log" && ! grep -aq WRONG "$log" && grep -aqF -- "${4:-exit code}" "$log"; then
        echo "ok     $1 $3"
    else
        echo "WRONG  $1 $3: $(realpath "$log")"
    fi
}
AV=-1073741819; ILLEGAL=-1073741795; CXX=-529697949      # an access violation, an illegal instruction, C++'s
{
    echo "ce-fixed 7"; echo "ce-moved 7"; echo "copy 0"; echo "files 0 - stays:_Яё_—,_Latin-1_does_not:_ä"; echo "threads 0"; echo "code 0"; echo "shell 0 - by_its_name_alone:_ok"; echo "cab/cab 0 - nor_in_the_list:_ok"; echo "wave 0"; echo "window 0 q"; echo "font 0 q"; echo "dialog 0 q"; echo "common 0 q write_over:_ok"
    echo "bench 0"; echo "bench-moved 0"; echo "bench-thumb 0"; echo "dll/dll-thumb 0 n at_the_end:_g0+_d0+_a0+_b0+"
    echo "dll/dll 0 n at_the_end:_g0+_d0+_a0+_b0+"; echo "dll/dll 42 quit at_the_end:_g0+_d0+_a0+_b0+"; echo "dll/dll $AV fault that_is_alpha.dll"
    echo "fault 0 0"; echo "fault $AV 1 address_70001234"; echo "fault $AV 2 address_00000000"; echo "fault $AV 3 stack_is_full"
    echo "fault $AV 4 went_to_00000000"; echo "fault $AV 5 went_to_7ffffff0"; echo "fault $ILLEGAL 6 undefined_instruction"
    echo "fault $AV 7 address_70000000"; echo "fault $AV 8 address_70001234"
    echo "map 0"; echo "map $AV fault address_70000000"
    echo "seh 0"; echo "seh 4660 raise exception_1234,_seh.exe"; echo "seh $CXX throw .?AVthing@@,_seh.exe"; echo "seh 3 terminate own_end"; echo "seh $AV filter address_70000000"
} > "$OUT/list"

# What a user sees and hears: window.exe with three pictures; wave.exe; window.exe with a mouse; dialog.exe with keys (its
# list, its menu, a message box, back) and with a mouse (a combo box comes down, its third line is taken); common.exe with keys
# (a list view, the property sheet from the menu, back) and as a Pocket PC with a mouse (the tab of the tree, its cross).
# At the USB port: a keyboard types in window.exe, Win+F10 gives the port to a computer, which writes a block of the card and
# ejects it, and the keyboard types on; a mouse draws; a program runs from a stick; the setting "USB port: Computer" gives a
# computer the console and the card.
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
cat > "$OUT/usb.in" << E
until USB keyboard connected
wait 200
type run window.exe\\r
until wrong
wait 200
key Win+F10
wait 100
picture $OUT/usb-1.png
plug computer
until a disk of
disk write 500000 $OUT/block
disk read 500000 1 $OUT/block.back
disk eject
wait 200
plug keyboard
until USB keyboard connected
wait 100
type mmmmmmmmmmmmmmmmmmmm
wait 100
picture $OUT/usb-2.png
key Esc
until OK run
E
yes 'a block of the card' | head -c 512 > "$OUT/block"
# (three times the way: src/input.c takes a USB mouse for one with more dots to the inch)
awk '$1 == "mouse" { $2 *= 3; $3 *= 3; print; print "wait 100"; next } { sub("mouse.png", "usbmouse.png"); print }' "$OUT/mouse.in" > "$OUT/usbmouse.in"
mkdir -p "$OUT/stick"; cp ../PXA/ce-fixed.exe "$OUT/stick/"
cat > "$OUT/stick.in" << E
until 1: mounted
console ~C run 1:/ce-fixed.exe~
until OK run
unplug
until 1: gone
console ~C ls 1:/~
until OK ls
E
cat > "$OUT/serial.in" << E
wait 4700
key Win+F11
wait 50
key Up
key Up
key Up
key Up
key Up
key Right
key Enter
until a serial port
wait 100
console ~C run ce-fixed.exe~
until OK run
key Win+F10
until a disk of
key Esc
until the disk is empty
console ~C ls~
until OK ls
E
# The network: a module with Espressif's AT firmware at the pins, and one with ZiModem behind an adapter in the USB port
# (net/*.py say what they are). Some of the adapter's packets are said twice.
# net-tls: https, without the other two programs.
# net NAME MODEL CONFIG KEYS...: MODEL is started first, at a PORT of its own; CONFIG is the settings' "network"
net() {
    local d="$OUT/$1" port=$((10000 + $$ % 10000 * 2)) i k=("${@:4}") n=134 less= runs=2
    [ $1 != net-tls ] || { n=25; runs=1; }
    [[ $3 != usb ]] || { less=" short"; n=131; }
    rm -rf "$d"; mkdir -p "$d/PXA"; cp ../PXA/{sock,inet,tls}.exe "$d/PXA/"; printf 'network = %s\r\ntime_zone = 3\r\n' "$3" > "$d/PXA/config.ini"
    python3 net/$2 tcp:$port > "$d/model" 2>&1 & local model=$!
    for i in $(seq 100); do grep -q '^ready\|^no way' "$d/model" && break; sleep .1; done
    if ! grep -q '^ready' "$d/model"; then echo "skip   $1  $(tail -1 "$d/model")"; kill $model 2> /dev/null; return; fi
    { echo "until network: it is"
      local at=$(sed -n 's/^ready //p' "$d/model")
      if [ $1 = net-tls ]; then echo "console ~C run tls.exe $at short~"; echo "until OK run"
      else
          echo "console ~C run sock.exe $at short~"; echo "until a name: ok"
          [[ $3 != usb ]] || for i in 1 2 3 4; do echo "noise 1"; echo "wait 400"; done; echo "until OK run"
          echo "console ~C run inet.exe $at$less~"; echo "until OK run"; echo "console ~C wifi~"; echo "until OK wifi"
      fi; } > "$OUT/$1.in"
    timeout 480 "$RUN" "$IMAGE" FLASH=16 PSRAM=8 "SD=$d" MS=40000 "SCRIPT=$OUT/$1.in" "${k[@]/PORT/$port}" > "$OUT/$1.txt" 2>&1
    kill $model 2> /dev/null
    if [ "$(grep -ac '^exit code 0,' "$OUT/$1.txt")" = $runs ] && [ "$(grep -ac ': ok' "$OUT/$1.txt")" = $n ]; then echo "ok     $1  $(grep -a 'KB/s\|^[0-9]* ms' "$OUT/$1.txt" | tr -d '\r' | paste -sd,)"; else echo "WRONG  $1: $OUT/$1.txt"; fi
}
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
    if "$RUN" 2>&1 | grep -q ' USB='; then
        echo "usb|$IMAGE|python3 picture.py \$OUT/usb-1.png 2 80,100,2,2=B && python3 picture.py \$OUT/usb-2.png 2 $COLOURS 150,95,30,12=K && cmp \$OUT/block \$OUT/block.back && grep -a 'exit code 0,' \$log|SCREEN=HDMI|USB=KEYBOARD"
        echo "usbmouse|$IMAGE|python3 picture.py \$OUT/usbmouse.png 2 $COLOURS 150,158,1,5=R 150,130=W|SCREEN=HDMI|KEYBOARD=1|USB=MOUSE"
        echo "stick|$IMAGE|grep -a 'exit code 7,' \$log && grep -a 'cannot read' \$log|USB=STICK|STICK=$OUT/stick"
        [ -z "$SECOND" ] || echo "serial|$SECOND|grep -a 'exit code 7,' \$log && grep -a 'ce-fixed.exe .*ce-moved.exe' \$log|KEYBOARD=1|USB=COMPUTER"
    fi
} > "$OUT/list2"
if "$RUN" 2>&1 | grep -q ' SERIAL='; then
    echo "net-pins|esp.py 2.2|gpio38|SERIAL=38:PORT"; echo "net-tls|esp.py 2.2|gpio38|SERIAL=38:PORT"; echo "net-pad|esp.py 1.7|gpio20|SERIAL=20:PORT|PAD=0"
    echo "net-ch340|modem.py 4.0.4|usb|USB=CH340|USB_SERIAL=PORT"; echo "net-acm|modem.py 4.0.2|usb|USB=ACM|USB_SERIAL=PORT"
fi > "$OUT/list3"
export -f one with net; export RUN IMAGE OUT
{
    sed 's/^/net /' "$OUT/list3"
    sed 's/^/one /' "$OUT/list"
    sed 's/^/with /' "$OUT/list2"
} | xargs -d '\n' -P "${JOBS:-$(nproc)}" -I {} bash -c '
    if [[ $0 == one* ]]; then read -r _ a b c d <<< "$0"; one "$a" "$b" "${c#-}" "${d//_/ }"
    else IFS="|" read -r -a a <<< "${0#* }"; ${0%% *} "${a[@]}"; fi' {} | tee "$OUT/result"
exit "$(grep -c ^WRONG "$OUT/result")"
