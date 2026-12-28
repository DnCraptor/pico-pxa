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

Then `~C run hello.exe~` in the console runs a program from the SD card.

MIT License. `src/ce/coredll_ord.h` contains a list from wcecl, see `LICENSES/wcecl.txt`.
