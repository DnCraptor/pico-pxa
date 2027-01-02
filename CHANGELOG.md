# Changelog

Versions of the firmware, the newest first. There were no releases before v2.00: the earlier versions are in the history of `main` only.

## v2.00 (2027-01-02)

- Five more boards beside the Murmulator 2.0: Murmulator 1.x, Olimex RP2040-PICO-PC with a Pico 2, Olimex RP2350pc, Waveshare RP2350-PiZero, FRANK Core 2.
  Each has its own pins for the picture, the sound, PS/2, the pad and the ESP-01S.
- HDMI from a PIO block for the Murmulator 1.x and the PiZero, with fewer colours in lines that have very many of them.
- Murmulator 1.x: a PS/2 mouse works again; the NES pad, which has the same pins, is left alone if a mouse answers at the start.
- The built firmware is under the GPL 3.0, because of a part of murr; pico-pxa's own source files stay under the MIT License.
- `tools/build_all.sh` and `tools\build_all.bat` build the images of all boards.

## v1.91 (2026-12-30)

- Texts in UTF-8 are readable at the console.

## v1.90 (2026-12-30)

- https for wininet, with Mozilla's list of authorities; certificates of your own in `\PXA\roots.pem`.

## v1.80 (2026-12-30)

- wininet.dll: HTTP, FTP and addresses.

## v1.70 (2026-12-30)

- Games made for a Pocket PC stand upright, with an arrow to tap with; the programs' screen can be turned in Win+F11.

## v1.60 (2026-12-30)

- The network: Winsock through a ZiModem at the USB port or an ESP-01S at GPIOs, the command `wifi`, the clock from the network.
- Programs are installed from their `.cab` on the board; shortcuts are started by `run` and Win+F12.
- Fixed: the window of Win+F11 wrote past its buffer; `realloc` to a smaller size gave no memory back; `TlsGetValue` cleared the last error.

## v1.51 (2026-12-30)

- `_strupr` by its ordinal (Pocket UFO did not find its files); a microphone that is not there says so.

## v1.50 (2026-12-30)

- TrueType fonts at any size: four in the flash, more from the card. Smooth letters in Win+F11.

## v1.40 (2026-12-30)

- Files as memory (`CreateFileMapping`, `MapViewOfFile`); a file can be open more than once.

## v1.30 (2026-12-30)

- Exceptions: a program can catch its own faults, `RaiseException` and C++'s `throw`.

## v1.20 (2026-12-30)

- Programs start other programs; icons, kinds of files and shortcuts. Found with Total Commander/CE.

## v1.11 (2026-12-30)

- What the player TCPMP needs: code written anew after `CacheSync`, WS2 and ole32, `free` of what is no block.

## v1.10 (2026-12-30)

- One image for a USB keyboard and for the card as a USB disk: the port changes its role while the board runs.

## v1.00 (2026-12-30)

- Thumb code in programs for ARMV4I.
- Fixed: a long loop entered by a branch back could give a wrong result.

## v0.90 (2026-12-30)

- A program's own DLLs from the card.
- Fixed: `printf` gave only 9 right digits of a double.

## v0.80 (2026-12-29)

- The common controls, command bars, a Pocket PC's shell, the dialogs that ask for a file.

## v0.71 (2026-12-29)

- No system arrow over a GAPI game that shows its window after `GXOpenDisplay`.

## v0.70 (2026-12-29)

- Dialogs, menus, the standard controls, the clipboard.

## v0.62 (2026-12-29)

- Programs' windows on VGA are drawn in time; the PS/2 mouse answers more surely.

## v0.61 (2026-12-29)

- No system arrow over games that draw through GAPI; a setting for it in Win+F11.

## v0.60 (2026-12-29)

- Sound: `waveOut` over I2S, PWM or HDMI, the output and the volume in Win+F11.

## v0.51 (2026-12-29)

- A program's code in the flash leaves a launcher at its end alone; chips of 4 and 8 MB are counted by their real size.

## v0.50 (2026-12-29)

- Win+F10, F11 and F12 work over a running program; the code of large programs is kept in the flash; a pad's buttons are keys.

## v0.44 (2026-12-29)

- PS/2 mouse: a held button stays held, a lost byte costs one packet.

## v0.43 (2026-12-29)

- Win+F10 connects again after the computer has removed the device.

## v0.42 (2026-12-29)

- The wheel of a PS/2 mouse turns as a USB one's.

## v0.41 (2026-12-29)

- NumPad Mouse and NES Mouse, as in murm386.

## v0.40 (2026-12-29)

- Windows, messages, drawing, GAPI, the programs' screen, the mouse.

## v0.31 (2026-12-29)

- Large programs load; a program's fault ends the program, not the board.

## v0.30 (2026-12-29)

- Files, folders, C's streams, the registry, time.

## v0.20 (2026-12-29)

- Threads, waits and the kernel's objects.

## v0.10 (2026-12-29)

- Large copies and fills past the cache. The first programs for CE ran on the board.
