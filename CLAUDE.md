# PocketAngband: notes for Claude

A port of Angband 4.2.5 to the Analogue Pocket, running as a program on
openfpgaOS (a prebuilt RISC-V core), with a context-aware control scheme
for the Pocket's 12 buttons. Read `docs/DESIGN.md` for the full picture
(architecture, storage, display and tiles, controls, measurements,
licensing, roadmap); `docs/CONTROLS.md` is the player's reference.

## State (December 2026)

**Platform: openfpgaOS** (github.com/openfpgaOS): 95 MHz RISC-V, musl,
an SDK, a fixed 320x240 screen (80x29 terminal in 4x8 cells). The earlier
openfpga-litex route (400x360, QEMU build) was removed; it is in git
history. Licensing (DESIGN.md §8): our code is "GPL v2 or Angband
licence" like Angband; the Pocket build ships under the Angband licence,
not for profit, with only fonts drawn for this project and licence
notices on the SD card. The user plans to release.

Done and checked on the Pocket:
- Playable; walking fast after the speed work (DESIGN.md §6); saves reach
  the SD card and reload.
- Full control system; 3 text map zoom levels plus two tile views
  (original 8x8, Adam Bolt 16x16; `tools/mktiles.py`, DESIGN.md §3),
  including menus over the tile map.
- Saves: on level change, on quit, and after 5 s idle at the map.
- `make ofos`: `pocketangband.elf` plus an SD card tree in
  `build/ofos-sd/`, with licence notices and `RUNTIME.txt`.

Next steps: DESIGN.md §9 (save size, a custom tileset, remembering the
map view, docked keyboard, release prep).

The SDK lives in `toolchain/openfpgaSDK` (git-ignored clone; its own
CLAUDE.md is for SDK/port repos and its container build is not used here).
qsim needed local patches to `tools/qsim/env.c` and `cpu_exec.h` (timer
services, RGB565 screenshots, an instruction clock, scripted buttons, a
flip log); they live only in that clone and are listed in DESIGN.md §6
("Speed"). The openfpgaOS build uses `-flto` and builds Angband with
`-DNDEBUG`: together they made a step about 5.7x cheaper.

## Ground rules (decided with the user)

- **Angband stays unpatched**: `vendor/angband` is a submodule pinned at
  4.2.5. The frontend hooks in through term hooks and UI input hooks;
  file I/O goes through `-include src/vfs-redirect.h` on `z-file.c` only.
  Do not edit vendor sources.
- **Commit only when the user asks.** Branch: `main`. The user pushes.
- Hardware facts come from the openfpgaOS SDK and Analogue's developer
  docs. Don't guess: say what is unverified.

## Build and test

```bash
git submodule update --init      # Angband
make && make run                 # simulator (needs SDL2)
make test                        # control + file-system unit tests
make ofos                        # Pocket SD card tree in build/ofos-sd/
make release                     # that tree, clean, as build/PocketAngband-<ver>.zip
make fonts                       # regenerate src/fonts/*.c
```

- **Toolchain:** the xPack `riscv-none-elf-gcc` 15.2, unpacked in
  `toolchain/` (git-ignored), with `toolchain/riscv` linked to it; on
  Linux, use the linux-x64 archive. The build uses the SDK's musl, not the
  toolchain's newlib.
- **Scripted runs:**
  - `POCKET_SCRIPT=file POCKET_HEADLESS=1 ./pocketangband` drives the
    buttons. The script format is in the README; `shot x.bmp` takes a
    screenshot.
  - A fresh character takes about 8 A presses through the birth screens.
  - Saves are `.pak` archives; `python3 tools/mkpak.py list run/save.pak`
    shows what's inside.
- **Installing on the user's card:** copy changed files from
  `build/ofos-sd/` to `/Volumes/POCKET`, verify with md5, `dot_clean -m`,
  then `diskutil eject`.

## Layout

See README "Layout". The key files:
- `src/pocket-input.c`: contexts, smart action, wheel, keyboard, autosave.
- `src/pocket-term.c`: renderer, map zoom, tiles.
- `src/controls.c`: the pure gesture engine, unit tested.
- `src/hal-sdl.c` (simulator) and `src/hal-ofos.c` (Pocket).
