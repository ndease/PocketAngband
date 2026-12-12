# PocketAngband controls

Angband has roughly 70 commands, and the Pocket has 12 buttons. Instead of
giving every command its own button combination, the controls change with
what the game is asking for, and the most likely action is always one press
away. The **hint bar** at the bottom of the screen always shows what each
button does right now. Its coloured label names the current context.

Grammar that holds everywhere:

| Button | Meaning |
|---|---|
| **A** | Do it / OK / yes |
| **B** | Back / cancel / no |
| **D-pad** | Move, or choose a direction. For a diagonal, press two directions together (they are combined if pressed within 70 ms of each other). |
| **Select** | Keyboard, whenever text or an unusual key is needed |

## On the map (`MAP`)

| Input | Action |
|---|---|
| D-pad | Walk (hold to keep walking). Walking into a monster attacks it, and walking into a door opens it. |
| **A** | **Smart action**, whatever makes sense here: *Descend* / *Ascend* on stairs, *Pick up* on items, *Fire* at a visible monster if you have a launcher and ammo, *Rest* when hurt and alone, otherwise *Wait*. The hint bar shows which one it is. |
| B + D-pad | Run |
| X | Open the **quick wheel** (see below) |
| X + D-pad | Run a slot of the *Use* wheel page directly (X+↑ Cast, X+→ Quaff, X+↓ Read, X+← Fire, diagonals: aim, use staff, zap rod, throw) |
| Y | Inventory. Choose an item to get its action menu (wear, drop, inscribe...). |
| R | Fire at nearest |
| R (hold) | Look at and choose a target |
| Start | Angband's command menu: **every** command is in there |
| Select | Cycle the map view: text at 3 zoom levels, then 8x8 and 16x16 tiles |
| Select (hold) | Full dungeon map |

**L is a shift key.** Hold it to see this layer in the hint bar:

| Input | Action |
|---|---|
| L + D-pad | Tunnel / open / disarm / unlock in that direction (Angband's *alter*) |
| L + A | Look around |
| L + B | Rest as needed |
| L + X | Quick wheel, *Gear* page |
| L + Y | Equipment |
| L + R | Repeat last command |
| L + Start | Character sheet |
| L + Select | Message history |
| L (tap) | Visible monster list |

A long press of L, B or X with nothing else is just a peek at that layer. It
does nothing when you let go.

### Quick wheel

Eight actions laid out on the D-pad. Point with the D-pad, then press **A**.
**L / R** change page, and **B** closes the wheel.

1. **Suggested** (adaptive). This page is rebuilt every time it opens, from
   your situation and pack. Hurt → your best *known* healing potion.
   In danger → Phase Door / Teleportation. Monster in view → fire, or throw
   oil. Hungry → food. Casters → cast. Also Word of Recall, rest, look, map.
   Item suggestions act directly on that item, with no item menu. Only items
   whose flavour you have already learned are suggested, so the wheel never
   gives away an unknown potion.
2. **Use**: cast, quaff, read, fire, aim, use staff, zap rod, throw
3. **Gear**: wear, take off, eat, fuel, drop, activate, inscribe, ignore
4. **World**: map, monster list, item list, knowledge, disarm, close, open, study

## Choosing a direction (`AIM`)

| Input | Action |
|---|---|
| D-pad | That direction |
| A | At the current target, or the nearest monster if there is none |
| R | Pick a target interactively |
| B | Cancel |

## Looking / targeting (`LOOK`)

| Input | Action |
|---|---|
| D-pad | Move to the next interesting thing in that direction |
| R / L | Next / previous target |
| A | Target this |
| Y | Monster recall |
| X | Jump to yourself (free-look mode) |
| Start | Travel to this spot |
| B | Done |

## Menus (`MENU`, `ITEM`)

| Input | Action |
|---|---|
| D-pad ↑↓ | Move |
| A / Start | Select |
| B | Back |
| L / R | Page up / down. In item lists: L switches inventory/equipment, R the quiver, and Y the floor. |
| X | Space |
| Y | `?` (help in most menus) |
| Select | Keyboard |

## Yes / no (`Y/N`)

**A** yes, **B** no. Prompts with other answers (such as quick start's *C*
or *=*) are reachable through the keyboard on **Select**.

## Keyboard (`KEYS`)

It opens on its own when Angband asks for text (inscriptions, quantities,
the rest count...). It can also be opened with **Select** in any menu.

| Input | Action |
|---|---|
| D-pad | Move over the keys |
| A | Type the key |
| B | Delete |
| X | Space |
| Y | Shift (letters and the second symbol set) |
| L / R | Move the text cursor |
| Start | Enter |
| Select | Cancel (if it opened on its own) / close |

## Saving

There is nothing to do. The game saves on every level change, and after
5 seconds idle at the map whenever turns were played since the last save
("Saving game... done." appears at the top). Switching the Pocket off loses
at most the moves since your last pause.
