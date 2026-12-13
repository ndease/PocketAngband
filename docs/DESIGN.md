# PocketAngband design

Goal: play Angband 4.2 on the Analogue Pocket with controls built for a
handheld, rather than a keyboard squeezed onto twelve buttons.

## 1. Platform route

The Pocket runs FPGA cores (openFPGA), not native programs, so Angband
needs a CPU to run on. Options considered:

| Route | Verdict |
|---|---|
| Port to a console that already has a Pocket core (GBA, SNES, ...) | Too little RAM. Angband needs about 9 MB of heap (measured below), and a GBA has 288 KB. |
| A PC core (ao486) running DOS Angband | Does not fit the Pocket's Cyclone V. A keyboard-era UI would also remain. |
| RISC-V soft CPU SoC: [openfpga-litex](https://github.com/agg23/openfpga-litex) | Tried first, then dropped. VexRiscv at 57 MHz, MIT licensed, but its 266x240 video needed a gateware rebuild in Quartus for our 400x360 layout, and its authors report bridge writes to SD as unreliable. Its HAL, QEMU build and 400x360 layout were removed in December 2026; they are in git history before that. |
| **[openfpgaOS](https://github.com/openfpgaOS)** | **Chosen (December 2026), running on the Pocket.** A prebuilt Pocket core: VexiiRiscv rv32imafc at 95 MHz, 64 MB SDRAM, a small kernel, musl, and an SDK. No Quartus needed, and its save slots (10 × 256 KB, nonvolatile) work. The catch is a fixed 320x240 screen: the 80x29 terminal uses 4x8 cells and our own 3x5 font, which proved readable. SDK and core are Apache-2.0 (see §8). `hal-ofos.c`, `make ofos`. |

For comparison, Angband 4.2 already ships Nintendo DS/3DS ports
(`vendor/angband/src/main-nds.c`) that run on a 67 MHz ARM9, which is the
same class of CPU. On the Pocket a step costs about 4.3 M instructions
after the work in §6, well within a 70 ms repeat.

## 2. Architecture

```
 Angband 4.2.5 (vendor/angband, unmodified)
   ├── game core
   └── text UI ──── input hooks (get_check_hook, get_aim_dir_hook, ...)
          │                     │ wrapped by
 ┌────────┴─────────┐   ┌───────┴──────────────────────────────┐
 │ pocket-term.c     │   │ pocket-input.c                        │
 │  Angband "term":  │   │  context tracking, smart action,      │
 │  text renderer,   │   │  quick wheel, on-screen keyboard,     │
 │  map zoom, tiles  │   │  hint bar                             │
 └────────┬─────────┘   └───────┬──────────────────────────────┘
          │                     │ gestures → intents
          │              ┌──────┴───────────────────┐
          │              │ controls.c (pure C, unit  │
          │              │ tested): gesture engine + │
          │              │ per-context mappings      │
          │              └──────┬───────────────────┘
 ┌────────┴─────────────────────┴───────┐
 │ hal.h: framebuffer, buttons, time,   │
 │ storage blobs  (vfs.c: RAM files)    │
 ├──────────────────┬───────────────────┤
 │ hal-sdl.c         │ hal-ofos.c         │
 │ desktop simulator │ Pocket, openfpgaOS │
 └──────────────────┴───────────────────┘
```

Angband is a pinned git submodule with **no source patches**. The frontend
works only through Angband's public frontend API (the `term` hooks) and its
UI input hooks. This keeps upgrades to newer Angband releases cheap.

### Storage

The Pocket gives a core no file system it can use, so Angband runs on a
small RAM file system (`src/vfs.c`). The simulator uses it too, so the
hardware storage path is the one that gets played and tested.

| Path | Contents | Comes from | Pocket | Simulator |
|---|---|---|---|---|
| `/lib` | gamedata, customize, help, screens, tiles (about 3.4 MB) | `build/game.pak`, made by `tools/mkpak.py` and `tools/mktiles.py` | `pocketangband.pak` in data slot 4, read into the heap | file, read into memory |
| `/user` | savefile, prefs, scores, character dumps (about 50-70 KB) | the save image | `pocketangband.sav` in save slot 10, written back on every commit | `run/save.pak` |

* Files mounted from an archive are read in place. A file is copied to the
  heap the first time it is written.
* **Hooking Angband without patching it**: `z-file.c` is Angband's only
  file-system code. The Makefile compiles it with
  `-include src/vfs-redirect.h`, which renames its `fopen`, `open`, `stat`,
  `mkdir`, `rename`, `remove` and `opendir` calls to `vfs_*`. `vfs_fopen`
  returns a real stdio `FILE` (`funopen` on macOS, `fopencookie` on glibc
  and musl), so the rest of `z-file.c` is unchanged.
* `PRIVATE_USER_PATH` is set to `/user`, so prefs and dumps live with the
  save instead of in Angband's Unix default `~/.angband`.
* **Saving**: any write under `/user` marks it dirty. The next time the game
  waits for input, `pocket_persist()` packs `/user` into a new image and
  hands it to `hal_save_commit()`. That includes the autosave Angband makes
  on every level change. It is also called on quit. A half-written file is
  never captured: no commit happens while a file under `/user` is open for
  writing.
* The simulator writes the image to a temporary file and renames it over
  the old one. A crash, even `kill -9`, keeps the last complete save; this
  was checked by killing the simulator right after a level change.

## 3. Display

* The output is **320×240 RGB565**, openfpgaOS's fixed video mode (4:3, so
  the Pocket shows it scaled 5× with bars above and below). The frame is
  150 KB.
* Angband's terminal is **80×29** with 4×8 cells and a 3×5 font drawn for
  this project (`tools/mkfont4x8.py`). Angband needs at least 80×24.
* The bottom 8 px hold the **hint bar**.
* **Map zoom.** 80 columns on a 3.5" screen means very small glyphs, which is
  acceptable for text screens and hard on the map. Angband's
  `tile_width/tile_height` give each map grid several terminal cells. The
  renderer draws each grid once, with a bigger font, across its whole tile:

  | Level | Tile | Glyph | Visible map |
  |---|---|---|---|
  | 0 | 1×1 (4×8 px) | 3×5 | 66×27 grids |
  | 1 (default) | 2×1 (8×8 px) | 5×7 | 33×27 grids |
  | 2 | 3×2 (12×16 px) | 5×7 at 2× | 22×13 grids |
  | 3 | 2×1 (8×8 px) | Original Tiles, 8×8 | 33×27 grids |
  | 4 | 4×2 (16×16 px) | Adam Bolt's tiles, 16×16 | 16×13 grids |

  Levels 3 and 4 switch Angband to a tileset (`use_graphics`, then
  `reset_visuals`, as `main-sdl2.c` does). The tile prefs give map grids
  attr/char pairs with the high bit set (the tile's row and column in the
  sheet), and the term sends those to our pict hook with the terrain
  underneath: we draw the terrain tile, then the monster or object on it
  with its transparent pixels skipped. Tiles appearing outside the map, in
  a menu, are shrunk into one text cell. `tools/mktiles.py` converts each
  sheet at build time to raw RGB565 at the size it is drawn (a reserved
  colour marks transparency), so a tile is a plain copy; the sheets add
  2 MB to the game data (3.4 MB in all). Measured in qsim: a step costs
  the same as in text (about 4.2 M instructions); switching into a tileset
  costs about 58 M (0.6 s) while Angband reads the tile prefs.

  Angband never draws a big tile's padding cells (attr 255); it expects
  the anchor's tile to cover them. While a menu is open, the map cells
  Angband restores around it are therefore drawn per cell: the anchor's
  tile is clipped to the anchor and those padding cells the menu doesn't
  cover. Switching menu pages and closing a menu restore the map exactly.

  Zoom applies only while no menu has saved the screen
  (`screen_save_depth == 0`). Menus drawn over the map stay crisp, and a
  partly covered tile is repaired from its anchor cell when the menu closes.

## 4. The control system

### Principles

1. **Context decides meaning.** The same button does the natural thing for
   whatever Angband is waiting for: a command, a direction, an item, yes/no,
   text, or a menu. Twelve buttons then cover a lot of ground without
   chords nobody can remember.
2. **One grammar.** A = do / OK / yes, B = back / no, D-pad = move or
   direction, Select = keyboard. Every context keeps these.
3. **The likely action is one press away.** The *smart action* (A on the
   map) and the *Suggested* wheel page look at the game state and offer what
   the player most likely wants.
4. **Everything is still reachable.** Start opens Angband's own command
   menu, which lists every command, and the keyboard can type any key.
   Shortcuts never take anything away.
5. **The controls explain themselves.** The hint bar always shows the
   current meaning of the buttons, including what the smart action will do
   and what the shift layer holds while L is down.

### Context detection

The context is worked out on each poll, highest priority first:

| Context | How it is detected |
|---|---|
| `LOOK` | We sent `*`/`l` (look/target); cleared on select/escape or back at the command prompt |
| `AIM`, `ITEM`, `Y/N`, `TEXT` | Angband's `get_aim_dir_hook`, `get_rep_dir_hook`, `get_item_hook`, `get_check_hook`, `get_string_hook` and `get_quantity_hook` are wrapped to push and pop a context stack |
| `MAP` | `inkey_flag` (Angband sets it while waiting for a command), with a level loaded and no saved screen |
| `Y/N` | Prompts that read raw keys (birth screens, quick start): the cursor, top and bottom rows contain `[y/n]` or `'Y':` |
| `MENU` | Everything else: menus, `-more-`, stores, birth, help |

### Gesture engine (`controls.c`)

* **Diagonals.** A D-pad press waits up to **70 ms** for a perpendicular
  second press and becomes a diagonal if one arrives. Releasing half of a
  diagonal does not cause a stray cardinal step. Opposite directions cancel.
* **Auto-repeat.** The first repeat comes after 250 ms, then every 70 ms
  (about 14 steps a second). Repeats are made only while the game waits for
  input, so a slow turn cannot queue steps that run on after release.
  Running and alter never repeat.
* **Modifiers.** In a context, some buttons are declared modifiers. On the
  map these are L (shift layer), B (run) and X (wheel). A modifier fires on
  *release*, and only if nothing was pressed while it was held. A long
  unused press is a "peek" at that layer. Outside the map nothing is
  deferred, so menus respond on press.
* **Holds.** R and Select have hold actions on the map (target, full map),
  at **450 ms**.

The engine and the mappings are pure C with no Angband dependency and are
covered by `tests/test_controls.c`.

### Adaptive pieces

* **Smart action**, in priority order: stairs → pick up → fire at a visible
  monster if a launcher has ammo → otherwise wait (when monsters are in view)
  → rest if hurt and alone → wait.
* **Suggested wheel page**: healing when below 2/3 HP, escapes when below
  1/2 HP with monsters in view, fire or throw oil, food when hungry, cast,
  Word of Recall, then rest, look, map, repeat and the monster list to fill
  the page. Only *flavour-aware* items are offered, so the wheel never
  reveals unknown items. Item suggestions queue the game command directly
  with its item (`cmdq_push` + `cmd_set_arg_item`), with no item menu.

## 5. Measurements

| What | Value |
|---|---|
| Program size on openfpgaOS (`pocketangband.elf`, text + data + bss) | about 1.3 MB |
| Live heap in the 64-bit macOS simulator (game data plus a level) | about 8.7 MB, plus the 3.4 MB game data |
| Save image (`run/save.pak`) | about 45–70 KB |
| Game data archive (`build/game.pak`), with tiles | about 3.4 MB |
| One step on the Pocket (qsim, §6) | about 4.3 M instructions |
| A save on the Pocket (qsim) | about 5 M instructions, ~50 ms |
| Frontend code (excluding fonts) | about 3,500 lines |

## 6. The Pocket (openfpgaOS)

* `make ofos` builds `pocketangband.elf` against the SDK's musl
  (rv32imafc/ilp32f, `-nostdinc`, the SDK's `app.ld` and `of_init.c`) with
  the xPack compiler, and lays out `build/ofos-sd/`: a core of our own
  (`ndease.angband`, platform `angband`; the folder
  must be exactly author.shortname from `core.json`, case included, for
  the openFPGA library's tools) from the SDK's JSON
  templates and its prebuilt `os25` bitstream, loader and kernel.
  The card gets the ELF stripped of symbols and debug info (about 1 MB
  instead of 9.5 MB; the loaded bytes are identical, qsim shows the same
  frames, and it runs on the Pocket); `build/ofos/pocketangband.elf` keeps them for profiling.
* `tools/mkimages.py` draws the Pocket's library graphics: the platform
  image (`Platforms/_images/angband.bin`, 521x165), Angband's title
  screen redrawn as line art, dark on light like Analogue's own images, and the core icon (`icon.bin`, 36x36), two
  peaks at Analogue's 2x2 pixel scale. Analogue's "Packaging a Core"
  page gives the icon's format (16-bit, the value in the upper byte,
  stored rotated 90° counter-clockwise). The rest was read from other
  cores' files and checked against one that ships its source PNG: the
  words are big-endian, and the value is ink (the Pocket shows 255 minus
  it), so a platform image's file is the negative of what is shown.
* `hal-ofos.c`: 320x240 RGB565 through `of_video_set_mode`, drawing
  straight into the kernel's back buffer; buttons from `of_input_poll_p0`
  (same bit layout as ours); `of_time_ms`; and files through plain
  `fopen`: the game data is `pocketangband.pak` in data slot 4, the save
  `pocketangband.sav` in save slot 10.
* The RAM file system uses musl's `fopencookie` (`POCKET_FOPENCOOKIE`).
* **Checked on the Pocket**: boot, play, button timing, menus, both tile
  views, and saves that reach `Saves/angband/common/pocketangband.sav` and
  reload.
* **Sleep and power-off**: the core gets no warning before it stops
  (sleep is unsupported; quitting from the Pocket's menu or powering off
  just ends it), and whatever is in the save slot then is what survives.
  Angband saves on every level change. On top of that, `pocket-input.c`
  queues Ctrl-S ("Save and don't quit") after 5 seconds idle at the
  command prompt, if turns were played since the last save; the message
  line shows "Saving game... done." Going through Angband's normal command
  path avoids saving from inside the input loop. The delay was 20 s at
  first, but quitting from the Pocket's menu right after a few moves lost
  them (the Pocket warns about unsaved progress whatever the core has
  saved); 2 s felt too eager. Unverified: whether the core keeps running
  while the Pocket menu is open.
* **qsim**: the SDK's simulator (`tools/qsim`) boots the ELF. It models
  only what Quake needed, so we patched our local copy (in
  `toolchain/openfpgaSDK`, not in git): the `timer_get_us/ms` services,
  RGB565 screenshots of kernel flips, and the measuring aids listed under
  "Speed".

**Speed.** On the Pocket, holding a direction felt slow. qsim (with a
button script, see below) showed a step in a lit room on dungeon level 1
costing about 24.6 M instructions, roughly 0.25-0.4 s at 95 MHz. About
two thirds of that was Angband's line-of-sight update (`update_view` and
the per-grid `square_*` helpers), and much of the rest was redrawing the
frame 4-5 times per step. Three changes brought it to about 4.3 M
instructions, so walking is limited again by the 70 ms repeat timer:

| Change | Instructions per step |
|---|---|
| Before | 24.6 M |
| Draw once per input wait (and at most every 50 ms during long work), straight into the kernel's back buffer | 23.1 M |
| Link-time optimisation (`-flto`) | 15.1 M |
| Angband built with `-DNDEBUG`, as its own 3DS and DS builds are (bounds-check asserts in every `square()` call) | 4.3 M |

The qsim patches for this (all local to `toolchain/openfpgaSDK`): an
instruction-based clock (`QSIM_REALTIME=1`, 95 per µs, with
`clock_nanosleep` advancing it without running code), scripted buttons
(`QSIM_INPUT="ms:hexmask,..."`), a flip log (`QSIM_FLIPLOG=1`), exact
instruction counts in OS calls, and RGB565 screenshots of kernel flips.

## 7. Testing

* `make test`: unit tests for the gesture engine and mappings, and for the
  RAM file system (including bad and hostile archives).
* `POCKET_SCRIPT=file ./pocketangband`: scripted button input with
  screenshots, for repeatable UI checks. `POCKET_HEADLESS=1` runs it without
  a window. See the README for the script format.
* The Pocket build in qsim (§6), with `QSIM_INPUT` button scripts and
  `QSIM_FLIPLOG`, for timing and for checking the real RISC-V binary.
* On the Pocket itself, for anything qsim cannot show: feel, timing and
  saving to the SD card.

## 8. Licensing

Angband 4.2 may be distributed under either GPL v2 or the "Angband
licence", which allows copying and distribution "for educational, research,
and not for profit purposes" with the copyright notice kept, and has no
copyleft (`vendor/angband/docs/copying.rst`). This project's own code uses
the same dual licence (decided December 2026; `LICENSE`, with the GPL text
in `LICENSE-GPL2`), as Angband's copying.rst recommends for derivatives.

The openfpgaOS build links Apache-2.0 code from the SDK (`of_init.c` and
the inline `of_*.h` wrappers) and the SDK's musl (MIT). The FSF considers
Apache-2.0 incompatible with GPL v2, so the openfpgaOS build is distributed
under the Angband licence: free of charge, not for profit. Consequences:

* **Fonts.** Angband's copying.rst lists its fonts as released under the
  GPL, outside the Angband licence. So the Pocket build uses only fonts
  drawn for this project: `font_4x8` (3x5 glyphs, the terminal), and
  `font_6x8` and `font_11x16` (5x7 glyphs at 1x and 2x: map zooms 1 and
  2, the wheel, the on-screen keyboard). No build uses Angband's fonts.
* **Notices.** `make ofos` copies `LICENSE`, `LICENSE-GPL2`, Angband's
  copying.rst, the SDK's LICENSE and NOTICE and musl's COPYRIGHT to
  `Assets/angband/common/licenses/` on the SD card, plus `RUNTIME.txt`
  (`tools/runtime-provenance.py`): the SDK release and commit, the
  openfpgaOS source commit from the SDK's `runtime/MANIFEST`, and SHA-256
  sums of the shipped `os.bin`, `loader.bin` and bitstream. The script
  fails the build if those files don't match the manifest.
* **Tiles**: the game data ships two of Angband's tilesets, converted:
  Adam Bolt's 16x16 set (may be used for any purpose) and the original 8x8
  set (Angband's terms). Of the others, Gervais 32x32 is CC BY 3.0 (credit
  needed) and Shockbolt's may not be used outside Angband.
* **Sounds** are CC BY-NC-SA and are not shipped.

The openfpgaOS runtime (`os.bin`, `os25.rbf_r`, `loader.bin`) ships in the
SD card tree. The SDK's NOTICE says the bitstream embeds GPL-2.0 video
cores, Analogue's proprietary framework and Intel IP, and points to the
main repository's NOTICE (github.com/openfpgaOS/openfpgaCore/blob/main/NOTICE),
which says nothing about redistribution by other projects. In December 2026
every openfpgaOS game we found, official and third-party (OpenJazz,
Prehistorik 2, PICO-8, VVVVVV, Lotus 2), shipped the runtime in its release
ZIP; the most careful added notices, pinned versions and checksums, as
`RUNTIME.txt` does here. Asking the maintainers remains the only way to a
definite answer.

## 9. Roadmap

1. **Save size.** One save slot holds 256 KB; saves are 45-70 KB so far,
   but Angband's savefile grows with the level size and the player's
   knowledge. If it outgrows a slot, split the image across slots 10-13
   (each its own `.sav`) or compress it.
2. **A custom tileset**, drawn for the Pocket's screen. It would plug into
   the same path as the bundled sets: a sheet plus `graf`/`flvr`/`xtra`
   prefs in a directory of `lib/tiles`, an entry in `list.txt`, and the
   directory added to `KEEP` in `tools/mktiles.py`; a zoom level in
   `pocket-term.c` picks it. Things to decide:
   * **Size.** 16x16 fits the screen best (16x13 grids visible); 8x8
     shows the most map. Any size that divides into 4x8 cells works
     without scaling.
   * **Coverage.** Adam Bolt's prefs map about 670 monster lines, 230
     object kinds, 310 flavours, 140 traps, 60 terrain lines and 75 spell
     effects. A new set can start as a copy of Adam Bolt's sheet and prefs
     (which may be modified and used for any purpose) and replace tiles
     gradually, or reuse Adam Bolt's for anything not yet drawn.
   * **Contrast.** Tiles that read well at 16x16 on a 3.5" screen: strong
     silhouettes, and lit/unlit floor that stay distinct.
   * **Licence.** Our own art can be licensed freely; say so in `LICENSE`
     and ship the notice with the build.
3. **Remember the map view** (text zoom or tileset) across restarts, for
   example as a pref under `/user`.
4. **Docked keyboard input** through `of_input_keyboard_state`, so the
   Pocket dock's USB keyboard works as in desktop Angband.
5. **Before a release**: the openfpgaOS runtime question in §8, and release notes.
