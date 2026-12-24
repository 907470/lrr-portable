# Interface inventory

Roadmap step 1 (see [ios-roadmap.md](ios-roadmap.md)): every panel, button and
menu the game draws, read from `Lego.cfg` of the original install, and a first
guess at what each one becomes on a small screen.

The positions below are in the original 640x480 space. `Lego.cfg` also holds
the tables for other sizes in some places, but 640x480 is the one the game
uses. Nothing here is a design yet. The "Mobile" column is a proposal to argue
about, not something built.

## In-game panels (`Panels640x480`)

Format in the file: `<image>,<x out>,<y out>,<x in>,<y in>`. "In" is where the
panel sits when open, "out" is where it rests hidden or slid away.

| Panel | Image | Open at | Hidden at | What it is | Mobile |
|---|---|---|---|---|---|
| `Panel_Radar` | `RadarPanel\radar4` | 0,0 | -167,0 | Minimap, with the tab, tag, zoom and map buttons | Keep as a small corner map, tap to enlarge |
| `Panel_RadarFill` | `RadarPanel\RadarFill` | 0,0 | -167,0 | Background behind the radar | Goes with the radar |
| `Panel_RadarOverlay` | `RadarPanel\scan` | 24,15 | 24,15 | Scan line drawn over the radar | Goes with the radar |
| `Panel_Messages` | `MessagePanel\MsgPanel` | n/a | n/a | Message text box (position is ignored) | Toast at the top |
| `Panel_MessagesSide` | `MessagePanel\MsgSidePanel` | 0,409 | 0,409 | Strip at the bottom left beside messages | Fold into the toast |
| `Panel_CrystalSideBar` | `RightPanel\CrystalSideBar` | 584,0 | 584,0 | Crystal and ore counters down the right edge | Keep, thin, top right |
| `Panel_TopPanel` | `TopPanel\TopPanel` | 330,0 | 330,0 | Call to arms, options and priorities buttons | Keep, as the top bar |
| `Panel_Information` | `InfoPanel\panelInfo2` | 16,330 | -256,330 | Selected unit or building details | Bottom sheet that slides up |
| `Panel_PriorityList` | `PriorityPanel\Priorities` | 398,50 | 640,50 | The priorities wheel | Full-screen page |
| `Panel_CameraControl` | `CameraControl\CamControl` | 410,410 | 410,410 | Zoom, rotate and cycle-buildings | Largely replaced by touch gestures |
| `Panel_InfoDock` | `MessageTabs\MSG_Holder` | 0,330 | 0,330 | Message tabs with go-to and close | Part of the toast |
| `Panel_Encyclopedia` | `InfoPanel\encycPanel` | 358,50 | 640,50 | Help and encyclopedia | Full-screen page |

`PanelRotationControl` is separate: four arrows around a circle centred at
484,445 (radius 30) for rotating the camera.

## In-game buttons (`Buttons640x480`)

38 active entries. Coordinates are relative to the owning panel. Each entry has
a normal, highlight and pressed image (many have only the last two), a size and
a tooltip.

| Owner | Count | Buttons | Notes for mobile |
|---|---|---|---|
| `Panel_Radar` | 5 | Toggle, tagged object view, zoom in, zoom out, map view | 33 to 36 px wide in a 640 px screen. They need to grow to about 44 pt |
| `Panel_InfoDock` | 2 | Go to, close | 20 px. Too small |
| `Panel_TopPanel` | 3 | Call to arms, options, priorities | 36 to 39 by 25 px. Too small as drawn |
| `Panel_Information` | 2 | Toggle, function | Disabled in this release (size 0) |
| `Panel_PriorityList` | 19 | 9 disable, 8 move up, close, reset | Disable buttons are 13 px. The page needs to be rebuilt as a list |
| `Panel_Encyclopedia` | 1 | Close | Size 0. Needs a real close |
| `Panel_CrystalSideBar` | 2 | Ore, crystals | 25 by 33 px, tooltips only |
| `Panel_CameraControl` | 4 | Zoom in, zoom out, cycle buildings, rotate (dummy) | Probably removed in favour of pinch and drag |

Several of the entries are commented out in the file (priorities 10 to 12, some
up buttons, the info panel's real positions). The shipped game only has nine
priority slots on screen.

## Command icons (`InterfaceImages`)

68 `Interface_MenuItem_*` entries. Each is `normal : disabled : pressed :
tooltip|sound : disabled tooltip|sound : shortcut key`, and the optional last
field marks the ones that act on a selected unit. They are the icons on the
selection menu that appears when a raider, vehicle or building is selected, and
they come in families:

- **Navigation:** back to default, building menu, small and large vehicle menus, tool menu.
- **Raider orders:** drill, reinforce, dynamite, clear rubble, build path, repair, geology scan, place fence, upgrade, feed, pick up, drop, go to dock, track, first or second or top view.
- **Vehicle orders:** get in, get out, load, unload, select vehicle, unload minifigure.
- **Building orders:** power on or off, upgrade, repair, make primary teleporter, teleport out.
- **Tool pick-ups:** drill, spade, hammer, spanner, freezer gun and the rest.
- **Selection and delete:** select, delete man, vehicle or building, attack, help.

`InterfaceBuildImages` holds the icons for the building and vehicle menus.
`InterfaceSurroundImages` has eleven icon-panel backgrounds (`IconPanel1` to
`IconPanel11`), picked by how many icons the menu shows. These are the menus the
roadmap calls "worker options" and "building and vehicle select".

On a phone this is the biggest job: up to 11 icons in a strip pinned to the
bottom of the screen at the original size, which is small to tap, and the
surround art is drawn for a fixed count.

## Priorities

`PriorityImages` defines ten priority types (train, use vehicle, crystals, ore,
repair, clear rubble, drilling, construction, reinforce, recharge).
`PrioritiesImagePositions` has twelve slots for them (for example 41,26, then
96,33, then 151,40), zig-zagging down the panel; nine have buttons enabled. The
buttons above are laid on top of those positions, so the whole page moves as one
piece. A mobile version would redraw it as a vertical list.

## Menus that already cover the screen

These are drawn on the full 640x480 area, so they scale with the existing safe
area fit and need less work than the in-game HUD:

- `MainMenuFull` (5 menus, positioned around 320,200), `PausedMenu`, `SaveMenu`, `OptionsMenu`
- `Dialog`, the briefing and message window: title, text, OK and cancel windows at fixed pixel rectangles
- `Reward`, the end-of-level screen: ten pictures and ten text positions, absolute
- The briefing panel and advisor positions (`AdvisorPositions640x480`) and per-level `ObjectiveImage640x480` at 76,100

## Text and fonts

Text is bitmap fonts, named per element (`Menu_Font_Hi`, `Menu_Font_Lo`,
`RSWritten` for the score, and others listed in the file). Tooltips and
messages use the same system. The scalable text step (roadmap step 2) has to
replace every one of these, and the `Reward` screen shows how widely they are
used: nine of ten items use `Menu_Font_Hi`.

## What this means for the work

1. **Touch targets.** Nearly every in-game button is under 40 px in a 640 px
   wide space. Scaling the whole screen up helps but does not fix the 13 px
   priority buttons.
2. **Fixed positions.** Everything is absolute 640x480 coordinates. A layout
   engine (roadmap step 4) means replacing those with anchors (top left,
   bottom centre and so on) plus safe-area insets.
3. **The icon strip is the hardest piece**, because its art is fixed per icon
   count. It needs either new art or a code-drawn frame.
4. **Full-screen pages** (priorities, encyclopedia, options, building and
   vehicle menus) can reuse the existing images and add a list layout around
   them.
5. **Manic Miners art** (from the `MM/textures` unpack) may have higher
   resolution versions of the same buttons. If so they would slot in at the
   asset pipeline step, not here.

## How this was made

Read directly from `Lego.cfg` in the user's own install (not shipped in this
repo). Counts are of active, uncommented entries. If you change the cfg
parsing, regenerate this by re-reading the sections named above.
