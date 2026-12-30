# PXA: a folder for the SD card

Copy the whole folder to the root of the card: `run` and the menu of Win+F12 look for programs in
`\PXA`, and the settings (`config.ini`) are kept there. TrueType fonts for programs (`.ttf`, `.ttc`) go into `\PXA\Windows\Fonts`.

| Program | What it is | Expected |
|---|---|---|
| `ce-fixed.exe` | `tests/ce/hello.c` at the fixed address 0x00010000, as most programs for CE | `exit code 7` |
| `ce-moved.exe` | the same with relocations: loaded into PSRAM at its own addresses | `exit code 7` |
| `bench.exe` | `tests/ce/bench.c`, the speed of six kinds of code, at the fixed address | the results below |
| `bench-moved.exe` | the same with relocations | the same results, less time |
| `bench-thumb.exe` | the same as Thumb code, a program for ARMV4I | the same results |
| `copy.exe` | `tests/ce/copy.c`: 600 blocks copied and filled, large ones past the cache, and compared | `0 bytes wrong`, `exit code 0` |
| `threads.exe` | `tests/ce/threads.c`: threads, events, mutexes, semaphores, critical sections, priorities; the time of 20000 switches | every line `ok`, `0 wrong`, `exit code 0` |
| `code.exe` | `tests/ce/code.c`: what a player with its own code generator needs: code written anew at the same place, `IsBadCodePtr` and the like, a `free` of what is no block, memory that `realloc` gives back, WS2.dll, ole32.dll and oleaut32.dll | every line `ok`, `0 wrong`, `exit code 0`; three lines `is no block of the heap` between them belong there |
| `shell.exe` | `tests/ce/shell.c`: what a file manager needs: icons and kinds of files, shortcuts, and to start a program: it starts itself, comes back, and starts itself once more. Makes and deletes `\PXA\a shell …` | four times `exit code 0`, every line `ok`, at the end `by its name alone: ok`, `0 wrong` |
| `seh.exe` | `tests/ce/seh.c`, `seh.S`: exceptions that a program catches: wrong addresses, no code, division by zero, `RaiseException`, filters, `__finally`, through `qsort`, in four threads. With an argument it ends by one that nobody catches: `raise`, `throw`, `terminate`, `filter` | every line `ok`, `0 wrong`, `exit code 0`; `raise` 4660, `throw` -529697949 and `C++ .?AVthing@@`, `terminate` 3, `filter` -1073741819 |
| `files.exe` | `tests/ce/files.c`: files, folders, dates and attributes, C's streams, the registry, the calendar. Works in `\PXA\test files` and deletes it | every line `ok`, `0 wrong`, `exit code 0`; `this was run N` counts up with each run, from the registry |
| `map.exe` | `tests/ce/map.c`: files as memory (`CreateFileMapping`, `MapViewOfFile`), memory with a name, 32 MB of addresses for a program that takes only some of them. Works in `\PXA\test map`; `left.dat` stays there. With `fault` it goes wrong at the end | every line `ok`, `0 wrong`, `exit code 0`, among them up to three lines `no memory for`; `this was run N` counts up with each run, also after `fault` (`exit code -1073741819`), from what the last one has left in memory |
| `font.exe` | `tests/ce/font.c`: TrueType fonts: widths, bold, italic, turned and smooth letters, a font out of a file (it writes one to `\PXA` and deletes it). It checks itself, then a page of letters stays: `Esc` or a click ends it. `font.exe quick` does not stay | every line `ok`, `0 wrong`, `exit code 0` |
| `window.exe` | `tests/ce/window.c`: windows, messages, drawing. It checks itself, then a window stays: the left button draws, the right one clears, keys show what they give, `Esc` or the cross ends it. `window.exe quick` does not stay | every line `ok`, `0 wrong`, `exit code 0` |
| `dialog.exe` | `tests/ce/dialog.c`: dialogs, menus, the standard controls, the clipboard. It checks itself, then a dialog with all the controls stays: Tab, arrows, `Alt` with a letter, the mouse; `Menu` and the right button open a menu, `Message` a message box; OK, Cancel, `Esc` or the cross end it. `dialog.exe quick` does not stay, `dialog.exe show` does not check | every line `ok`, `0 wrong`, `exit code 0` |
| `common.exe` | `tests/ce/common.c`: the common controls, command bars, property sheets, the dialogs that ask for a file, a Pocket PC's shell. It checks itself, then a window stays as on a Pocket PC: four tabs with a list, a tree, a calendar and the rest, a bar of menus below; `Esc` or the cross ends it. `common.exe quick` does not stay, `common.exe ppc` does not check, `common.exe show` is the same window with a command bar above | every line `ok`, `0 wrong`, `exit code 0` |
| `wave.exe` | `tests/ce/wave.c`: `waveOut`: every block back in its order and time. To be heard: a tune for 4 seconds, a high and a low tone, two tones at once | a clean tune, every line `ok`, `0 wrong`, `exit code 0`, in 5 seconds |
| `fault.exe` | `tests/ce/fault.c`: goes wrong in the way its argument says, 1 to 8: `run fault.exe 1` | the program ends with the address and the registers, `exit code -1073741819`, for 6 `-1073741795`, and the console goes on. The next run says `the last way: 1` |
| `cab\cab.exe` | `tests/ce/cab.c`: opens the six CABs next to it one after the other, as a file manager does, and looks at the files, the shortcuts and the registry in between: `run cab/cab.exe`. Leaves `\PXA\Program Files\cab …` and `\PXA\Windows\cab kept.txt`; one CAB alone: `run cab/plain.cab` | seven times `exit code 0`, every line `ok`; three CABs are installed, three refused: for a MIPS processor, LZX, damaged |
| `sock.exe` | `tests/ce/sock.c`: Winsock: streams, datagrams, `select`, events, names, between the threads of the program. `sock.exe ADDRESS` also over the network, with `tests/net/services.py` (Python 3) on the computer that has this address: downloads and uploads, every byte compared, their speed, several at a time. `sock.exe ADDRESS short` does less | every line `ok`, `0 wrong`, `exit code 0`; without an address it needs no network. A module with Espressif's AT 1.x older than 1.7 loses what is not read in time: add `old` |
| `dll\dll.exe` | `tests/ce/dll.c` with its DLLs in the same folder: imports, `LoadLibrary`, `GetProcAddress`, `DllMain`, threads, resources, 24 DLLs at once: `run dll/dll.exe`. With `quit` another thread ends it, with `fault` it goes wrong inside `alpha.dll` | every line `ok`, `0 wrong`, `at the end: g0+ d0+ a0+ b0+`, `exit code 0`; with `quit` 42; with `fault` `that is alpha.dll + ` an address and `exit code -1073741819` |
| `dll\dll-thumb.exe` | the same program as Thumb code, with the same DLLs, which are ARM code | the same |

The benchmark's results, whatever the time: loops `b5c12bef`, calls `000cb228`, scattered
`0797b847`, sorting `0f03df58`, doubles `00005609`, memcpy `0000008f`.

`tests/run.sh pxa` builds them again (arm-none-eabi-gcc, windres of MinGW and Python 3).
