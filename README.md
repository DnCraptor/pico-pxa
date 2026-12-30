# pico-pxa

Windows CE programs for ARM (PXA255 and the like) on an RP2350, without emulating the board:
the program's own code, ARM and Thumb of ARMv5TE, is translated to Thumb-2 as it runs, and the API it calls is
native code. So far: threads, files, a registry, windows, dialogs, menus, the standard and the common controls
(commctrl), command bars, a Pocket PC's shell (AYGSHELL), the icons and kinds of files, programs that start others,
drawing, TrueType fonts, GAPI, sound, a program's own DLLs, exceptions that a program catches (`__try`, C++), files
mapped into memory, and the network (Winsock, and wininet's HTTP, HTTPS and FTP) through a Wi-Fi module.

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): the design, measurements, what is and is not
  tested, the plan (in Russian)
- `src/xlat`: the translator. `src/ce`: the PE loader and COREDLL, commctrl, AYGSHELL, wininet. `src/main.c`: the firmware

Tests, on a PC (gcc-arm-none-eabi, newlib, qemu-user, qemu-system-arm, binutils-mingw-w64-x86-64; FatFs is in the submodule;
for the network's modem also the Pico SDK at `PICO_SDK_PATH`, for its lwIP, and root on Linux, for `/dev/net/tun`: without that these tests are skipped; its Mbed TLS is always needed):

```bash
tests/run.sh
```

Any ARM program for Windows CE, to see how far it gets and what it misses:

```bash
tests/run.sh exe program.exe
```

The whole firmware (the build with `-DFRANK_CONSOLE=uart`) with all programs of `PXA`, on an emulated board, by rp2350-run of
[picoem](https://github.com/DnCraptor/picoem). It looks at the screen too, on HDMI and on VGA, types, presses the pad and compares every
sample of the sound, and has a keyboard, a mouse, a stick and a computer at the USB port, and
models of the network's modules (`tests/net`). The PS/2 mouse needs the usual build, as the UART has its pins:

```bash
tests/board.sh path/to/rp2350-run path/to/image-UART.uf2 path/to/image.uf2
```

Firmware, on [murr](https://github.com/DnCraptor/murr), the submodule `frank-sdk`:

```bash
git submodule update --init
```

```bash
cmake -B build -DFRANK_BOARD=M2 && cmake --build build
```

The image is `bin/Release/m2p2p-PXA-504MHz-1.65V-P168-v1.90.uf2`: board, CPU clock, core voltage,
PSRAM clock, version. The version in `version.txt` rises with every change: v1.90 to v1.91 for a small
one, to v2.00 for a large one or a radical one.

Programs are in the folder `\PXA` of the SD card. This repository's [PXA](PXA) is such a folder,
with the built tests: copy it to the card. The monitor (HDMI or VGA, whichever is connected) shows
an 80x30 console; with a keyboard, PS/2 or USB, `run bench.exe` there runs `\PXA\bench.exe`, `ls` lists the
folder, `type scummvm.ini` shows a text file, `help` the commands. A program sees `\PXA` as its root `\`,
the whole card as `\Storage Card`, a USB stick as `\USB Disk`, and its registry is the text file `\PXA\registry.reg`. A program with
windows gets the monitor, 320x240 (or 240x320) doubled, with the keyboard and the mouse; the console comes back when it ends. There is room for one program at a time: one that starts
another, as a file manager does, is asked to close, and is started again after the other one has ended.
A program that comes as a `.cab` is installed on the board: `run game.cab`, or choose it in Win+F12, or open it in a file manager. It goes to
`\PXA\Program Files\...`, with its shortcuts and registry values, and the console says how to start it: `run "\Program Files\Games\Game\game.exe"`.
`run` and Win+F12 take shortcuts (`.lnk`) too. CABs of the LZX and Quantum kinds, or for another processor than ARM, are refused, and a CAB's own setup DLL is not run.
The keys, as in murm386; they work while a program runs too, and it stands still until the window is closed:

| Keys | |
|---|---|
| Win+F10 | the SD card becomes a disk of the computer at the board's USB port, and back; the port is the computer's for that time |
| Win+F11 | settings: the monitor, the programs' screen, the sound's output (a DAC, PWM or HDMI) and volume, the clocks of the RP2350 and the PSRAM, the arrow over GAPI games, the mice, the USB port, smooth letters, the network, the time zone (`\PXA\config.ini`) |
| Win+F12 | devices: the card, the USB disk, a program to run or a `.cab` to install (or the end of the one that runs), a restart for new firmware |
| Ctrl+Alt+Del | restart, also while a program runs |

Without a mouse, switch on one of these in Win+F11, as in murm386. **NumPad Mouse** works while NumLock is off: 8/2/4/6
(and 5 as down) and 7/9/1/3 move the pointer, the keypad's Enter is the left button, its 0 the right one. **NES Mouse**: the pad's
cross moves it, B is the left button, A the right one. A short press is one pixel, a held key speeds up. **Mouse speed** is for every mouse.
What a pad does not do as a mouse are keys for the program: the cross is the arrows, A Enter, B space, Select Tab, Start Escape,
SNES's X, Y, L and R a Pocket PC's four buttons.

Games that draw through GAPI (ScummVM, for one) have a pointer of their own, as a Pocket PC shows none, so the system's arrow is
hidden over them. Games for the stylus alone draw none, so over them it is shown: the mouse is the stylus, its left button the touch.

**Programs' screen** in Win+F11 is Auto: 240x320, upright in the middle of the monitor, for a program that cannot start without `gx.dll`, as games made for
a Pocket PC, and 320x240 for all others. The arrow, too, goes by that. Where Auto is wrong, choose `320x240` or `240x320` (for the next start), and
**Arrow over GAPI games** Shown or Hidden (at once). A game that is to be played with the device held sideways needs `240x320, turned left` or
`turned right`: its picture fills the monitor and the mouse goes the right way; between these three it changes at once.

The code of a large program (from 1 MB) is kept in the free part of the flash, so that the PSRAM is left for its data. That
takes about 20 seconds when the program is started for the first time, or after another one has been there. The end of the
flash, where pico-launcher, murmulator-os2, frank-kickstart or frank-os live, is not touched. Of a chip of 4 MB about 3.2 MB can be used.

The board's own USB port takes a keyboard, a mouse, a pad or a stick (`1:/` for the console), and Win+F10 lends it to a computer: unplug
the keyboard, connect the computer within half a minute, copy, and eject the disk there. The port goes back at once, also over a
program that stands still meanwhile; a USB keyboard is found again when it is plugged in. With **USB port: Computer** in Win+F11 the port is always the
computer's, unless none comes in the first half a minute.

The network comes from a module with Wi-Fi; which one, says **Network** in Win+F11:

- **ZiModem at USB**: an ESP32 or ESP8266 with the [ZiModem](https://github.com/bozimmerman/Zimodem) firmware behind a USB serial adapter
  (CH340, CP210x, FTDI, or CDC) in the board's USB port, as in murm386. The keyboard is then a PS/2 one (both at a USB hub is not tried yet);
- **ESP-01S, GPIO 38-39** and the like: an ESP-01S or another ESP8266 or ESP32 with Espressif's AT firmware, wired to the board as in murr: the first pin to the module's
  RX, the second to its TX, 3.3 V, ground, EN and RST to 3.3 V. 38-39 exist on an RP2350B only; 20-21 and 26-27 are taken from an NES pad, 0-1 from a PS/2 mouse, 22-23 are free.

The module's speed is found by itself, and it remembers its Wi-Fi network. To join one, at the console: `wifi NAME PASSWORD` (in quotes if there is a space in it).
`wifi` alone tells the state, `wifi /L` lists the networks around. Once online the clock is set, for the zone set in Win+F11. To try it, start `tests/net/services.py` on a
computer of the same network (Python 3) and `run sock.exe ADDRESS` or `run inet.exe ADDRESS` or `run tls.exe ADDRESS` with its address on the board.
`run tls.exe https://...` shows what a server on the internet answers. Certificates of your own, in PEM, can be put into `\PXA\roots.pem`.

While a computer is at the port, the same console is there too (CDC), where a command is `~C run bench.exe~`. With
`-DFRANK_CONSOLE=uart` it is on the UART instead, on the PS/2 mouse's pins (GP0, GP1), whatever is in the USB port.
`-DPXA_VIDEO_OUT=hdmi` or `vga` builds for one output only.

MIT License. `src/ce/coredll_ord.h` contains a list from wcecl, see `LICENSES/wcecl.txt`, and with
`commctrl_ord.h` and `aygshell_ord.h` numbers from RetDec, see `LICENSES/retdec.txt`; the font 8x16, the
regions and the scheme of the windows are from murm386, see `LICENSES/murm386.txt`; the small font (`src/ce/font_small.c`)
is made from DejaVu Sans, see `LICENSES/dejavu.txt`. The TrueType engine (`src/ce/truetype.c`, `ttinterp.c`) is from murm386 too. The fonts in
`src/ce/fonts` are Arimo, Cousine and Tinos with fewer characters, not under the MIT License but under the SIL Open Font
License 1.1, see `LICENSES/OFL-1.1.txt`. The network through a ZiModem uses lwIP from the Pico SDK, see `LICENSES/lwip.txt`, and https
uses its Mbed TLS under the Apache License 2.0, see `LICENSES/mbedtls.txt`. The certificate authorities (`src/net/roots.bin`) are made from Mozilla's list and
under the Mozilla Public License 2.0, see `LICENSES/roots.txt`.
