# PocketAngband

[Angband](https://rephial.org) 4.2 for the **Analogue Pocket**, with a
control system designed for a handheld's twelve buttons.

| The map (zoom 1) | Quick wheel, adaptive page |
|---|---|
| ![map](docs/img/map.png) | ![wheel](docs/img/wheel.png) |
| **Targeting** | **Zoom 2** |
| ![look](docs/img/look.png) | ![zoom](docs/img/zoom2.png) |

## The controls in one paragraph

Buttons mean what makes sense for what the game is asking: a command, a
direction, an item, yes/no, text or a menu. **A** always does it, **B**
always backs out, and the **hint bar** at the bottom always shows the
current meaning of every button. On the map, **A** is a *smart action*
(descend, pick up, fire, rest...). **X** opens a *quick wheel* whose first
page adapts to your situation: healing when you are hurt, escapes when in
danger, food when hungry. **L** is a shift key for a second layer, and
**Start** opens Angband's full command menu, so nothing is ever out of
reach. The full reference is in [docs/CONTROLS.md](docs/CONTROLS.md).

## Status

* ✅ Plays in the **desktop simulator** (SDL2, macOS/Linux), using only
  Pocket buttons, at the Pocket's output resolution.
* ✅ Control system with unit tests, three text map zoom levels and two
  tile views (Angband's original 8x8 tiles and Adam Bolt's 16x16 tiles),
  on-screen keyboard and adaptive quick wheel.
* ✅ **Runs on the Pocket** through [openfpgaOS](https://github.com/openfpgaOS),
  a prebuilt RISC-V core, at 320x240. `make ofos` builds a complete SD card
  tree. Saves reach the SD card and reload. The earlier
  [openfpga-litex](https://github.com/agg23/openfpga-litex) route (400x360,
  needs a gateware rebuild in Quartus) is still in the tree. See
  [docs/DESIGN.md §1 and §6](docs/DESIGN.md).

## Build and run the simulator

```bash
git submodule update --init
```

```bash
brew install sdl2
```

```bash
make run
```

`make run` starts the game. Pass `-n` (`./pocketangband -n`) to start a new
character. The game is saved to `run/save.pak` on every level change, on
quit (Escape), and after 5 seconds idle at the map with unsaved turns. `make` also packs the game data into `build/game.pak`. These
two files stand in for the Pocket's data slots (see "Storage" in
[docs/DESIGN.md](docs/DESIGN.md)). To look inside a save, run
`python3 tools/mkpak.py list run/save.pak`.

The simulator shows the Pocket build's 320x240 screen (openfpgaOS's
fixed video mode): Angband's 80x29 terminal in 4x8 cells with a 3x5 font
(`tools/mkfont4x8.py`). `make SCREEN=400` builds `pocketangband-400`, the
400x360 layout of the earlier openfpga-litex route, with the same save.

Keyboard (any SDL game controller also works, mapped by button position):

| Pocket | Keyboard |
|---|---|
| D-pad | Arrow keys |
| A / B | X / Z |
| X / Y | S / A |
| L / R | Q / W |
| Start / Select | Enter / Right Shift (or Backspace) |
| *(simulator only)* screenshot / quit | F12 / Escape |

## Tests

```bash
make test
```

**Scripted runs** drive the simulator with button input, for repeatable UI
checks:

```bash
POCKET_SCRIPT=demo.txt POCKET_HEADLESS=1 ./pocketangband -n
```

The script format has one step per line:

* `a 80`, `l,up 120`, `none 500`: hold those buttons for that many ms
* `shot file.bmp`: save a screenshot
* `quit`: end the run
* `#`: a comment

Other variables: `POCKET_DATA` (game data archive, default
`build/game.pak`), `POCKET_SAVE` (save image, default `run/save.pak`) and
`POCKET_MEMSTATS=1` (print heap use on exit, macOS only).

## Running the RISC-V build in QEMU

The game can also be built for the Pocket's CPU target (`rv32imafdc`,
newlib) and run on an emulated RISC-V machine. This tests the code that
will run on the Pocket, without the hardware. It needs QEMU and the xPack
RISC-V toolchain:

```bash
brew install qemu
```

Download `xpack-riscv-none-elf-gcc-*-darwin-arm64.tar.gz` from
[xpack-dev-tools/riscv-none-elf-gcc-xpack](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases)
and unpack it into `toolchain/`, which git ignores. Then link it:

```bash
ln -sfn xpack-riscv-none-elf-gcc-15.2.0-1 toolchain/riscv
```

```bash
make qemu-run ARGS=-n SCRIPT=demo.txt
```

The QEMU build has no screen. It plays a button script (same format as
below) and writes `shot` screenshots to the host. It saves to
`run/qemu-save.pak` (`QEMU_SAVE=` to change), and prints heap use on exit.

## Building for the Pocket (openfpgaOS)

This needs the xPack toolchain above and a clone of the openfpgaOS SDK,
which provides the C library (musl), the linker script and the prebuilt
core (bitstream, loader and kernel):

```bash
git clone --depth 1 https://github.com/openfpgaOS/openfpgaSDK.git toolchain/openfpgaSDK
make ofos
```

This writes `build/ofos-sd/`, laid out like the SD card. Copy its three
folders onto the card's root, merging with what is there:

```
Cores/PocketAngband.Angband/         core JSON (from the SDK's templates),
                                     os25.rbf_r bitstream, loader.bin
Assets/angband/common/               os.bin (kernel), pocketangband.elf,
                                     pocketangband.pak (game data)
Assets/angband/PocketAngband.Angband/Angband.json   which file goes in which slot
Platforms/angband.json
```

The save goes to the core's first save slot (`pocketangband.sav`, at most
256 KB). The SDK's `make` builds inside a container; `make ofos` uses the
xPack compiler directly with the SDK's flags instead.

To boot it in the SDK's simulator (`tools/qsim`, x86-64 only: on Apple
Silicon build it with `CC="clang -arch x86_64"` and run under Rosetta),
see "openfpgaOS" in [docs/DESIGN.md](docs/DESIGN.md).

## Building for openfpga-litex (earlier route)

With the same toolchain:

```bash
make pocket
```

This writes `build/pocket-sd/`, laid out like the SD card:

```
Assets/riscv/PocketAngband.Angband/pocketangband.bin   the program (~1 MB)
Assets/riscv/PocketAngband.Angband/pocketangband.pak   the game data
Cores/PocketAngband.Angband/data.json                  slots: program, data, save
```

The save is created by the Pocket as
`Saves/riscv/PocketAngband.Angband/pocketangband.sav`. Set
`POCKET_CORE_ID=Author.Core` to match your core's folder name.

The core itself (`core.json`, `video.json` and the bitstream) has to come
from a fork of openfpga-litex whose video mode is 400x360 instead of
266x240. **The Pocket build has not been run on hardware yet**; see
"Hardware bring-up" in [docs/DESIGN.md](docs/DESIGN.md).

## Layout

```
src/controls.[ch]    gesture engine + per-context mappings (pure C, tested)
src/pocket-input.c   context tracking, smart action, wheel, keyboard, hint bar
src/pocket-term.c    Angband terminal: renderer, map zoom and tiles
src/pocket-main.c    entry point, storage mount and save commit
src/vfs.[ch]         RAM file system Angband runs on (tested)
src/vfs-redirect.h   points Angband's z-file.c at the RAM file system
src/hal.h            hardware abstraction
src/hal-sdl.c        desktop simulator
src/hal-qemu.c       RISC-V build under QEMU (scripted, headless)
src/hal-ofos.c       Analogue Pocket on openfpgaOS (320x240), untested on hardware
src/hal-pocket.c     Analogue Pocket on openfpga-litex (400x360), untested on hardware
src/rv/              RISC-V start-up, linker scripts, Pocket syscalls
pkg/openfpgaos/      the openfpgaOS instance: data slots (program, data, save)
pkg/data.json        the openfpga-litex core's data slots
src/newlib-stubs.c   the few POSIX calls bare-metal newlib lacks
src/script.[ch]      scripted button input (simulator and QEMU)
src/fonts/           our fonts for 320x240: font_4x8.c (tools/mkfont4x8.py),
                     font_6x8.c and font_11x16.c (tools/mkfont6x8.py); and
                     Angband's, for 400x360 only (tools/fon2c.py, GPL v2)
tools/mkpak.py       builds, lists and unpacks .pak archives
vendor/angband/      Angband 4.2.5, git submodule, unmodified
```

## License

Like Angband: GPL v2 or the "Angband licence", at your choice. The
openfpgaOS (Pocket) build links the Apache-2.0 openfpgaOS SDK, which is not
compatible with GPL v2, so that build is distributed under the Angband
licence: free of charge, for educational, research and not-for-profit
purposes. `make ofos` puts all the licence notices on the SD card, in
`Assets/angband/common/licenses/`. Angband's own fonts are GPL-only, so
the Pocket build uses fonts drawn for this project instead. See
[LICENSE](LICENSE) and [docs/DESIGN.md](docs/DESIGN.md#8-licensing).
