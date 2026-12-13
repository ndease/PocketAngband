# PocketAngband 0.1.1

[Angband](https://rephial.org) 4.2.5 for the **Analogue Pocket**, with
controls designed for the Pocket's buttons. It runs on
[openfpgaOS](https://github.com/openfpgaOS), which is included in the zip.

It is complete and playable, but it has only been tested on one Pocket,
so please report anything odd.

## Changes since 0.1.0

- The core's folder is now `Cores/ndease.angband`, matching its
  `core.json`, so the openFPGA library can list it. The game itself is
  unchanged. If you installed 0.1.0, unzip this over it as usual; the SD
  card ignores the change of case, and your save is not affected.

## Install

1. Download `PocketAngband-0.1.1.zip`.
2. Unzip it onto the root of your Pocket's SD card. Merge its `Cores`,
   `Assets` and `Platforms` folders with the ones already on the card.
3. On the Pocket, open **Cores** (or the library) and start **Angband**.

Your game is saved to `Saves/angband/common/pocketangband.sav`. To
upgrade later, unzip the new release over the old one. Your save is not
touched.

Optional: check the download against `PocketAngband-0.1.1.zip.sha256`
(`shasum -a 256 -c PocketAngband-0.1.1.zip.sha256`).

## Controls at a glance

The controls change with what the game is asking for, and the **hint
bar** at the bottom of the screen always shows what each button does.

| Button | On the map |
|---|---|
| D-pad | Walk; attack by walking into a monster. Two directions together give a diagonal. |
| **A** | **Smart action**: descend or ascend stairs, pick up, fire, rest or wait. The hint bar shows which. |
| **B** | Hold with the D-pad to run. In menus and prompts, B is back / no. |
| **X** | Quick wheel. Its first page adapts to your situation: healing when hurt, escapes in danger, food when hungry. |
| **Y** | Inventory |
| **R** | Fire at the nearest monster. Hold to choose a target. |
| **L** | Shift key for a second layer (look, rest, equipment, repeat...). |
| **Start** | Angband's command menu, with every command |
| **Select** | Cycle the map view. Hold it for the full map. In menus, Select opens an on-screen keyboard. |

The full reference is in
[docs/CONTROLS.md](https://github.com/ndease/PocketAngband/blob/main/docs/CONTROLS.md).

## What's in it

- The full Angband 4.2.5 game, unmodified.
- Five map views:
  - text at three sizes;
  - Angband's original 8x8 tiles;
  - Adam Bolt's 16x16 tiles.
- Context-aware controls:
  - a smart action on A;
  - an adaptive quick wheel;
  - an on-screen keyboard;
  - a hint bar that always explains the buttons.
- **Automatic saving**, with nothing to do:
  - on every level change;
  - on quit;
  - after 5 seconds idle at the map.

## Known limits

- **No sleep mode.** openfpgaOS doesn't support it yet. Before you switch
  off or quit from the Pocket's menu, pause on the map for 5 seconds so
  the game can save ("Saving game... done." appears at the top). Otherwise
  you may lose the last few moves.
- **No sound.**
- **The screen is 320x240**, openfpgaOS's fixed video mode. Text at the
  smallest map size is very small.
- **Docked play is untested**, and a USB keyboard isn't supported yet.
- Each save slot holds 256 KB. Saves are 45-70 KB so far. If a very long
  game ever outgrows that, please report it.

## Credits and licences

- **Angband** by its many authors since 1990 (rephial.org), under GPL v2
  or the Angband licence.
- **Adam Bolt's tiles**, which may be used for any purpose. The original
  8x8 tiles are under Angband's terms.
- **openfpgaOS** by ThinkElastic (Apache-2.0), with musl libc (MIT). Its
  runtime is included unmodified, from SDK release sdk-v0.9.9.
- PocketAngband's own code, fonts and graphics are under GPL v2 or the
  Angband licence. This build links the Apache-2.0 openfpgaOS SDK, so it
  is distributed under the Angband licence: free of charge, for
  educational, research and not-for-profit purposes.

All licence notices are on the card, in `Assets/angband/common/licenses/`.
`RUNTIME.txt` there records the exact openfpgaOS release and checksums.
