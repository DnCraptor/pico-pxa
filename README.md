# pico-pxa

Windows CE programs for ARM (PXA255 and the like) on an RP2350, without emulating the board:
the program's own code, ARM and Thumb of ARMv5TE, is translated to Thumb-2 as it runs, and the API it calls is
native code. So far: threads, files, a registry, windows, dialogs, menus, the standard and the common controls
(commctrl), command bars, a Pocket PC's shell (AYGSHELL), drawing, GAPI, sound and a program's own DLLs; no network yet.

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): the design, measurements, what is and is not
  tested, the plan (in Russian)
- `src/xlat`: the translator. `src/ce`: the PE loader and COREDLL, commctrl, AYGSHELL. `src/main.c`: the firmware

Tests, on a PC (gcc-arm-none-eabi, newlib, qemu-user, qemu-system-arm, binutils-mingw-w64-x86-64; FatFs is in the submodule):

```bash
tests/run.sh
```

Any ARM program for Windows CE, to see how far it gets and what it misses:

```bash
tests/run.sh exe program.exe
```

The whole firmware (the build with `-DFRANK_CONSOLE=uart`) with all programs of `PXA`, on an emulated board, by rp2350-run of
[picoem](https://github.com/DnCraptor/picoem). It looks at the screen too, on HDMI and on VGA, types, presses the pad and compares every
sample of the sound. The mouse needs the usual build, as the UART has its pins:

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

The image is `bin/Release/m2p2p-PXA-504MHz-1.65V-P168-v1.00.uf2`: board, CPU clock, core voltage,
PSRAM clock, version. The version in `version.txt` rises with every change: v1.00 to v1.01 for a small
one, to v1.10 for a large one, to v2.00 for a radical one.

Programs are in the folder `\PXA` of the SD card. This repository's [PXA](PXA) is such a folder,
with the built tests: copy it to the card. The monitor (HDMI or VGA, whichever is connected) shows
an 80x30 console; with a PS/2 keyboard, `run bench.exe` there runs `\PXA\bench.exe`, `ls` lists the
folder, `type scummvm.ini` shows a text file, `help` the commands. A program sees `\PXA` as its root `\`,
the whole card as `\Storage Card`, and its registry is the text file `\PXA\registry.reg`. A program with
windows gets the monitor, 320x240 (or 240x320) doubled, with a PS/2 keyboard and mouse; the console comes back when it ends.
The keys, as in murm386; they work while a program runs too, and it stands still until the window is closed:

| Keys | |
|---|---|
| Win+F10 | the SD card becomes a disk of the computer at the board's USB port, and back |
| Win+F11 | settings: the monitor, the programs' screen, the sound's output (a DAC, PWM or HDMI) and volume, the clocks of the RP2350 and the PSRAM, the arrow over GAPI games, the mice (`\PXA\config.ini`) |
| Win+F12 | devices: the card, the USB disk, a program to run (or the end of the one that runs), a restart for new firmware |
| Ctrl+Alt+Del | restart, also while a program runs |

Without a mouse, switch on one of these in Win+F11, as in murm386. **NumPad Mouse** works while NumLock is off: 8/2/4/6
(and 5 as down) and 7/9/1/3 move the pointer, the keypad's Enter is the left button, its 0 the right one. **NES Mouse**: the pad's
cross moves it, B is the left button, A the right one. A short press is one pixel, a held key speeds up. **Mouse speed** is for every mouse.
What a pad does not do as a mouse are keys for the program: the cross is the arrows, A Enter, B space, Select Tab, Start Escape,
SNES's X, Y, L and R a Pocket PC's four buttons.

Games that draw through GAPI (ScummVM, for one) have a pointer of their own, as a Pocket PC shows none, so the system's arrow is
hidden over them. For a game that was made for the stylus alone, set **Arrow over GAPI games** to Shown in Win+F11; that works at once.

The code of a large program (from 1 MB) is kept in the free part of the flash, so that the PSRAM is left for its data. That
takes about 20 seconds when the program is started for the first time, or after another one has been there. The end of the
flash, where pico-launcher, murmulator-os2, frank-kickstart or frank-os live, is not touched. Of a chip of 4 MB about 3.2 MB can be used.

The same console is on the board's own USB port (CDC), where a command is `~C run bench.exe~`. With
`-DFRANK_CONSOLE=uart` it is on the UART and the USB port takes a keyboard, a mouse or a stick (`1:/`), so
Win+F10 is not there. `-DPXA_VIDEO_OUT=hdmi` or `vga` builds for one output only.

MIT License. `src/ce/coredll_ord.h` contains a list from wcecl, see `LICENSES/wcecl.txt`, and with
`commctrl_ord.h` and `aygshell_ord.h` numbers from RetDec, see `LICENSES/retdec.txt`; the font 8x16, the
regions and the scheme of the windows are from murm386, see `LICENSES/murm386.txt`; the small font (`src/ce/font_small.c`)
is made from DejaVu Sans, see `LICENSES/dejavu.txt`.
