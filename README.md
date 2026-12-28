# pico-pxa

Windows CE programs for ARM (PXA255 and the like) on an RP2350, without emulating the board:
the program's own code is translated from ARMv5TE to Thumb-2 as it runs, and the API it calls is
native code. First sketch: console programs, no windows or threads yet.

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): the design, measurements, what is and is not
  tested, the plan (in Russian)
- `src/xlat`: the translator. `src/ce`: the PE loader and COREDLL. `src/main.c`: the firmware

Tests, on a PC (gcc-arm-none-eabi, newlib, qemu-user, qemu-system-arm):

```bash
tests/run.sh
```

Any ARM program for Windows CE, to see how far it gets and what it misses:

```bash
tests/run.sh exe program.exe
```

Firmware, on [murr](https://github.com/DnCraptor/murr), the submodule `frank-sdk`:

```bash
git submodule update --init
```

```bash
cmake -B build -DFRANK_BOARD=M2 && cmake --build build
```

The image is `bin/Release/m2p2p-PXA-504MHz-1.65V-P168-v0.01.uf2`: board, CPU clock, core voltage,
PSRAM clock, version (from `version.txt`). The monitor (HDMI or VGA, whichever is connected)
shows an 80x30 console; with a PS/2 keyboard, `run hello.exe` there runs a program from the SD
card, `sd` lists the card, `help` the commands. The same console is on the board's own USB port
(CDC), where a command is `~C run hello.exe~`; with `-DFRANK_CONSOLE=uart` it is on the UART, and
the USB port takes a keyboard. `-DPXA_VIDEO_OUT=hdmi` or `vga` builds for one output only. For the
speed on the board:

```bash
tools/cepe.py -o bench.exe tests/ce/bench.c
```

MIT License. `src/ce/coredll_ord.h` contains a list from wcecl, see `LICENSES/wcecl.txt`.
