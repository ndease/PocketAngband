# PocketAngband

[Angband](https://rephial.org) 4.2 for the **Analogue Pocket**, with a
control system designed for a handheld's twelve buttons. It runs as a
program on [openfpgaOS](https://github.com/openfpgaOS), at 320x240.

| The map | Adam Bolt's tiles |
|---|---|
| ![map](docs/img/map.png) | ![tiles](docs/img/tiles.png) |
| **Quick wheel, adaptive page** | **Targeting** |
| ![wheel](docs/img/wheel.png) | ![look](docs/img/look.png) |

## The controls in one paragraph

Buttons mean what makes sense for what the game is asking: a command, a
direction, an item, yes/no, text or a menu. **A** always does it, **B**
always backs out, and the **hint bar** at the bottom always shows the
current meaning of every button. On the map, **A** is a *smart action*
(descend, pick up, fire, rest...). **X** opens a *quick wheel* whose first
page adapts to your situation: healing when you are hurt, escapes when in
danger, food when hungry. **L** is a shift key for a second layer, and
**Start** opens Angband's full command menu, so nothing is ever out of
reach. **Select** cycles the map view: text at three sizes, then
Angband's original 8x8 tiles and Adam Bolt's 16x16 tiles. The full
reference is in [docs/CONTROLS.md](docs/CONTROLS.md).

## Status

* ✅ **Runs on the Pocket**: playable, saves reach the SD card and
  reload. `make ofos` builds a complete SD card tree.
* ✅ Control system with unit tests, three text map zoom levels and two
  tile views, on-screen keyboard and adaptive quick wheel.
* ✅ A **desktop simulator** (SDL2, macOS/Linux) with the same screen and
  only Pocket buttons, for development.

What comes next is in [docs/DESIGN.md §9](docs/DESIGN.md#9-roadmap).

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
quit (Escape), and after 5 seconds idle at the map with unsaved turns.
`make` also packs the game data into `build/game.pak`. These two files
stand in for the Pocket's data slots (see "Storage" in
[docs/DESIGN.md](docs/DESIGN.md)). To look inside a save, run
`python3 tools/mkpak.py list run/save.pak`.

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

## Building for the Pocket

This needs the xPack RISC-V toolchain and a clone of the openfpgaOS SDK,
which provides the C library (musl), the linker script and the prebuilt
core (bitstream, loader and kernel).

Download `xpack-riscv-none-elf-gcc-*-darwin-arm64.tar.gz` (or the
linux-x64 archive) from
[xpack-dev-tools/riscv-none-elf-gcc-xpack](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases)
and unpack it into `toolchain/`, which git ignores. Then link it and clone
the SDK:

```bash
ln -sfn xpack-riscv-none-elf-gcc-15.2.0-1 toolchain/riscv
```

```bash
git clone --depth 1 https://github.com/openfpgaOS/openfpgaSDK.git toolchain/openfpgaSDK
```

```bash
make ofos
```

This writes `build/ofos-sd/`, laid out like the SD card. Copy its three
folders onto the card's root, merging with what is there:

```
Cores/ndease.Angband/                core JSON (from the SDK's templates),
                                     os25.rbf_r bitstream, loader.bin,
                                     icon.bin (the core's icon)
Assets/angband/common/               os.bin (kernel), pocketangband.elf,
                                     pocketangband.pak (game data),
                                     licenses/ (all licence notices)
Assets/angband/ndease.Angband/Angband.json   which file goes in which slot
Platforms/angband.json
Platforms/_images/angband.bin        the library image: the title screen
```

The save goes to the core's first save slot (`pocketangband.sav`, at most
256 KB). The SDK's `make` builds inside a container; `make ofos` uses the
xPack compiler directly with the SDK's flags instead.

`make release` lays the tree out from scratch and zips it as
`build/PocketAngband-0.1.0.zip` (set `OF_VERSION` to change the version),
with a `.sha256` file beside it. Players unzip it onto the card's root.

To boot it in the SDK's simulator (`tools/qsim`, x86-64 only: on Apple
Silicon build it with `CC="clang -arch x86_64"` and run under Rosetta),
see "openfpgaOS" in [docs/DESIGN.md](docs/DESIGN.md).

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
src/hal-ofos.c       the Analogue Pocket, on openfpgaOS
src/script.[ch]      scripted button input (simulator)
src/fonts/           our fonts: font_4x8.c (tools/mkfont4x8.py), font_6x8.c
                     and font_11x16.c (tools/mkfont6x8.py)
pkg/openfpgaos/      the openfpgaOS instance: data slots (program, data, save)
tools/mkpak.py       builds, lists and unpacks .pak archives
tools/mktiles.py     converts Angband's tilesets for the game data
tools/runtime-provenance.py  records the shipped openfpgaOS runtime
tools/mkimages.py    draws the Pocket's library image and core icon
tools/mkrelease.py   packs the SD card tree into a release zip
vendor/angband/      Angband 4.2.5, git submodule, unmodified
```

## License

Like Angband: GPL v2 or the "Angband licence", at your choice. The Pocket
build links the Apache-2.0 openfpgaOS SDK, which is not compatible with
GPL v2, so that build is distributed under the Angband licence: free of
charge, for educational, research and not-for-profit purposes. `make ofos`
puts all the licence notices on the SD card, in
`Assets/angband/common/licenses/`. See [LICENSE](LICENSE) and
[docs/DESIGN.md](docs/DESIGN.md#8-licensing).
