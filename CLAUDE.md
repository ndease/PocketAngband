# PocketAngband: notes for Claude

A port of Angband 4.2.5 to the Analogue Pocket, running as a program on the
openfpga-litex RISC-V soft CPU, with a context-aware control scheme for the
Pocket's 12 buttons. Read `docs/DESIGN.md` for the full picture (architecture,
storage, controls, measurements, hardware roadmap); `docs/CONTROLS.md` is the
player's reference.

## State (handoff, December 2026)

Done and tested off-hardware:
- Desktop simulator (SDL2), the full control system, 3 map zoom levels.
- RAM file system (`src/vfs.c`); game data and saves are two `.pak` blobs.
- Saves: on level change, on quit, and after 20 s idle at the map.
- RISC-V build (rv32imafdc/ilp32d, newlib) running in QEMU: boot, play,
  save, `kill -9`, reload all checked.
- `make pocket`: an SD card tree for the openfpga-litex core
  (`pocketangband.bin`, `pocketangband.pak`, `pkg/data.json`).

Never run on real hardware yet. Next steps, in order:
1. **Stock-core test build** (no Quartus needed). Planned but not started:
   - add `make pocket STOCK_VIDEO=1`, which downsamples each 400x360 frame
     by 2/3 to the stock core's 266x240 (drop every third row and column);
   - package it for the prebuilt agg23.RISCV 0.1.0 core, with its
     `data.json` extended by our slots 1 and 2;
   - write a checklist for the user to run on their Pocket: boot, buttons
     and gesture timing, game-data load, and above all whether saves
     reach the SD card.
2. **Gateware fork for 400x360@60Hz** (needs Quartus Prime Lite on x86-64
   Linux/Windows). Follow upstream `docs/resolution.md`:
   - change the PLL in `mf_pllbase` (a pixel clock that divides the CPU
     clock, CPU under ~60 MHz, SDRAM at 2x CPU);
   - change `CLOCK_SPEED` and the `add_video_framebuffer` timings and name
     in `litex/analogue_pocket.py`;
   - update `video.json`;
   - run `make` in `litex/`, build in Quartus, and reverse the `.rbf`.

   If `CPU_HZ` changes, update it in `src/hal-pocket.c`.
3. **Verify `hal-pocket.c` registers** against the fork's generated
   `csr.h`. The bridge's "done" convention (`status == 1`) comes from
   upstream's Rust `File` API.

The main risk is saving. openfpga-litex reports bridge writes to SD as
unreliable. Our save slot is nonvolatile (the firmware writes it back on
quit or power-off), and the core only writes into the slot, never creating
or resizing files. If saving fails on hardware, the fallbacks are listed in
DESIGN.md §6.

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
make pocket                      # SD card tree in build/pocket-sd/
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
- `src/hal-*.c`: one per platform (SDL, QEMU, Pocket).
- `src/rv/`: start-up code, linker scripts and Pocket syscalls.
