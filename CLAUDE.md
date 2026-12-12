# PocketAngband: notes for Claude

A port of Angband 4.2.5 to the Analogue Pocket, running as a program on the
openfpga-litex RISC-V soft CPU, with a context-aware control scheme for the
Pocket's 12 buttons. Read `docs/DESIGN.md` for the full picture (architecture,
storage, controls, measurements, hardware roadmap); `docs/CONTROLS.md` is the
player's reference.

## State (December 2026)

**Platform: openfpgaOS** (github.com/openfpgaOS), chosen over the earlier
openfpga-litex route: a prebuilt Pocket core (95 MHz RISC-V, musl, SDK),
so no Quartus, and save slots tested on hardware. The catch is a fixed
320x240 screen; the user judged the 4x8-cell layout readable. See
DESIGN.md §1, §6 and §8 (licensing: our code is "GPL v2 or Angband
licence" like Angband; the Pocket build ships under the Angband licence,
not for profit, with only fonts drawn for this project, and licence
notices on the SD card; the user plans to release).

Done:
- **Runs on the Pocket** (openfpgaOS): playable, walking fast after the
  speed work, saves reach the SD card and reload.
- Desktop simulator (SDL2), full control system, 3 text map zoom levels
  plus two tile views (original 8x8, Adam Bolt 16x16; `tools/mktiles.py`,
  DESIGN.md §3); 320x240 by default (3x5 font, `font_4x8.c`);
  `make SCREEN=400` for the old 400x360 layout (no tiles).
- RAM file system (`src/vfs.c`); game data and saves are two `.pak` blobs.
- Saves: on level change, on quit, and after 5 s idle at the map.
- `make ofos`: `pocketangband.elf` for openfpgaOS plus an SD card tree
  in `build/ofos-sd/`. Boots to the title screen in the SDK's qsim.
- openfpga-litex route, kept: QEMU build (`make qemu-run`), `make pocket`.

Tiles are checked on the Pocket too (both views, menus over them).

Next steps:
1. **Save size**: one slot is 256 KB; split across slots 10-13 or
   compress if the image outgrows it.
2. Later: docked keyboard input (`of_input_keyboard_state`); before a
   release, the openfpgaOS runtime question in DESIGN.md §8.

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
- **Commit only when the user asks.** Branch: `main`.
- Hardware facts come from openfpga-litex (agg23) docs and Analogue's
  developer docs. Don't guess register layouts: say what is unverified.

## Build and test

```bash
git submodule update --init      # Angband
make && make run                 # simulator (needs SDL2)
make test                        # control + file-system unit tests
make qemu-run ARGS=-n SCRIPT=f   # RISC-V build in QEMU (needs qemu + xPack)
make ofos                        # openfpgaOS SD card tree in build/ofos-sd/
make SCREEN=400                  # simulator at the old 400x360 (pocketangband-400)
make pocket                      # openfpga-litex SD card tree (earlier route)
```

- **Toolchain:** the xPack `riscv-none-elf-gcc` 15.2 (bundles newlib),
  unpacked in `toolchain/` (git-ignored), with `toolchain/riscv` linked to
  it; on Linux, use the linux-x64 archive. Homebrew's `riscv64-elf-gcc`
  has no libc or ilp32d multilib, so it doesn't work.
- **Scripted runs:**
  - `POCKET_SCRIPT=file POCKET_HEADLESS=1 ./pocketangband` drives the
    buttons. The script format is in the README; `shot x.bmp` takes a
    screenshot.
  - A fresh character takes about 8 A presses through the birth screens.
  - Saves are `.pak` archives; `python3 tools/mkpak.py list run/save.pak`
    shows what's inside.

## Layout

See README "Layout". The key files:
- `src/pocket-input.c`: contexts, smart action, wheel, keyboard, autosave.
- `src/controls.c`: the pure gesture engine, unit tested.
- `src/hal-*.c`: one per platform (SDL, QEMU, openfpga-litex, openfpgaOS).
- `src/rv/`: start-up code, linker scripts and Pocket syscalls.
