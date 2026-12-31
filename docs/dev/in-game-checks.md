# In-game checks for 1.0

The checks that the 1.0 work needs in StarCraft itself (or on a system that this computer cannot build for). They are
collected from the research documents; each row says where its steps are. None of the checks in StarCraft is run yet: C1
and C2 passed, and the rest are **open**.
A run starts StarCraft and drives it with AutoHotkey, so it moves the mouse: the owner is told first (project rule).
Write each result here (date, game version, result) and in the research document, then fix the spec rule if needed.

## Dynamic triggers

Steps: `docs/dev/research-dynamic-triggers.md`, section 6.2. These replace the in-game list of
`research-batch-triggers.md` (its carrier-trigger design was not built).

| Check | What it answers | Status |
| --- | --- | --- |
| G1 | A direct-mode repeat for 8 players makes 8 triggers; each player gets the right count once (again only with Preserve trigger) | open |
| G2 | A program-runner program (`while`, `sleep`) runs to the end with a Computer owner | open |
| G3 | The timing change from the 5 hyper triggers on a classic map | open |
| G4 | A split direct trigger (over 64 actions) owned by a force, with a Wait in part 2: no leak between players | open |
| G5 | A 2-player LAN game with `random()` and a runner loop: no desync for 10 minutes | open |
| G6 | The owner player leaves: the program stops | open |
| D1-D4 | ScmDraft 2, StarEdit, Chkdraft and EUD Editor 3 keep the `stardraft\dynamic-triggers.*` files when they save | open |
| Flag 0x08 | Does the game clear a trigger's "disabled" flag on load (then Turn off trigger does nothing; forum report "Turn Off Trigger Doesn't Work")? A second user report says yes (2026-12-28), so the file now also has a Never condition (TRG-19). Check in the game: a trigger that is off does not run, also in a built EUD map. `research-batch-triggers.md` 11.8, G4 there | open |

## Trigger blocks

Each EUD, Classic and Dynamic trigger block ran in the simulator (psi, StarCraft 1.17's rules) on 2026-12-30, alone in a
small map, and gave the right result, with the fixes of that day. These parts have no answer there:

| Check | What it answers | Status |
| --- | --- | --- |
| T1 | EUD: Pause the game stays paused after the trigger ends, and Resume the game continues (R51) | open |
| T2 | EUD: Transmission shows the portrait and the text, plays the sound for its time, and ends | open |
| T3 | EUD: a unit's name (the action and the value), and a changed game text, show in the game | open |
| T4 | EUD: Pan and Shake the camera look smooth (R53) | open |
| T5 | EUD: Play music, Pause, Resume and Stop are heard, and music starts again at its end | open |
| T6 | EUD: timers, At intervals and After a delay keep the time in Remastered for 10 minutes (R14) | open |
| T7 | EUD: 2 players on a LAN with local blocks, texts and sounds: no desync for 10 minutes | open |
| T8 | EUD: the tile values in Remastered (R58) | open |
| T9 | Dynamic: a program with variables, a While and a timer gives the same results as in the simulator | open |

## Text menus

The text menus of Definitions (`include/stardraft/trigger_menus.h`, TRG-270 to TRG-279), in Remastered 1.23.10 with test maps,
2026-12-31.

| Check | What it answers | Status |
| --- | --- | --- |
| M1 | The message lines: line 1 from y 111, 16 pixels each, 11 lines; left texts from x 10; centered and right texts by the real width (853 in HD on a wide screen, 640 in SD) | passed 2026-12-31 |
| M2 | The mouse is at `0x6CDDC4` (x) and `0x6CDDC8` (y) in game pixels, in HD and SD; `0x6CDDC0` has 2 while the left button is down | passed 2026-12-31 |
| M3 | A click runs the line's actions once; a gray line does nothing; pages; HD and SD | passed 2026-12-31 |
| M4 | 2 players on local UDP: each has their own menu, 10 of 10 quick clicks arrive for each, both computers have the same result, no desync | passed 2026-12-31 (about 30 seconds) |
| M7 | 2 players: number, flag, list and timer of the whole game are the same on both screens; player array, player timer and text variable are each player's own; a line that one player's click makes false is gray for the other | passed 2026-12-31 |
| M5 | 2 players over Battle.net for 10 minutes | open |
| M6 | A click on a line also selects or orders units under the text, as any click on the map | open |

## Command cards

The command cards of Definitions (`include/stardraft/trigger_cards.h`, TRG-300 to TRG-311), in Remastered 1.23.10 with test maps, 2026-12-31.

| Check | What it answers | Status |
| --- | --- | --- |
| C1 | `0x68C14C` has the button set that shows on this computer (228: none, 229: the player selects a target). It can be read; a write does nothing | passed 2026-12-31 |
| C2 | The button action `0x459AF0` opens a button set: a click and the hotkey change `0x68C14C` to it | passed 2026-12-31 |
| C3 | The game draws the buttons again after a Kakaru of Player 8 is created. A unit of Player 12 has no effect | passed 2026-12-31 |
| C4 | A button set whose address is 0 stops the game when a target is canceled. Writes to `0x68C1B0`, `0x68C1F8` and `0x68AC74` stop it too | passed 2026-12-31 (the code does neither) |
| C5 | Gray, hidden and normal buttons by conditions; tooltips with values; hotkeys; a second page and Esc; Move and Cancel of the game; a unit type's own buttons again | passed 2026-12-31 (HD; the card also in SD) |
| C6 | 2 players on local UDP: each has their own card, page, gold and tooltips, no desync | passed 2026-12-31 (about 10 seconds) |
| C9 | The condition "It has interceptors" (`0x4286E0`) is gray for a Marine and a Command Center, and so is "It has scarabs" (`0x4286A0`). "The tech is researched" is gray only for a real technology that the player can research and has not; for technology 26, 33 and 35 to 43 the button does not show, whatever the player has | passed 2026-12-31 |
| C10 | A control for the checks of a desync, 2 players on local UDP: when an SCV costs 50 on one computer and 100 on the other, the second player is out of the game 1.5 seconds after the first one trains it | passed 2026-12-31 (it desyncs, as it must) |
| C11 | Each computer writes its own mineral and gas cost of the unit types 210 to 227, and the tooltips show them. The click's action takes the player's own price on every computer: both players are in the game after 28 seconds, with the right minerals | passed 2026-12-31 |
| C12 | The order of a button with a target. Move: order 6 with the point, or 49 with the unit, for a Marine, also in a fight, a Medic and a group (the average of the group's points is the point of the click). Patrol is not good: near an enemy it is an attack at once, and the point is lost. Set rally point: buildings that train units. A Creep Colony and a sieged tank take none of these | passed 2026-12-31 |
| C13 | 2 players on local UDP: both use a button with a place as its target at the same time; the costs, the place and the created unit are right, and both stay in the game | passed 2026-12-31 |
| C14 | A target that must be a unit: a click on the ground gives "Must target units"; a click on an SCV kills it. A unit that moves goes on and then stands still; Esc runs nothing; a Command Center selects a target and keeps its rally point. In a fight the target is right too, and energy is taken from the unit that got the order. The game's own Patrol on the same card stays a patrol | passed 2026-12-31 |
| C15 | "Not enough minerals" shows only to the player who clicked, and both players stay in the game | passed 2026-12-31 |
| C16 | `eprintf` and `eprintln` inside an `if` for one computer: the second player is out of the game at once. `printAt` there is safe | passed 2026-12-31 (it desyncs: TRG-318) |
| C7 | 2 players over Battle.net for 10 minutes | open |
| C8 | A group of units with different buttons, and a card on a building that trains | open |

## Texts with an effect

Show text with an effect (`include/stardraft/trigger_text_fx.h`, TRG-290 to TRG-296), in Remastered 1.23.10 with test maps, 2026-12-31.

| Check | What it answers | Status |
| --- | --- | --- |
| X1 | Codes 0B and 14 hide the rest of a line and a color after them does not end it; the hidden letters keep their place in a centered text (within 3 pixels). Code 05 (gray) also holds to the end of the line, but 0B after it hides | passed 2026-12-31 (HD and SD) |
| X2 | Each way to come and to go, shine and pulse; centered, right and Korean texts; a value; a text for one player | passed 2026-12-31 |
| X3 | A plain text takes the line; Hide; a new message moves the lines and leaves no copy | passed 2026-12-31 |
| X4 | 2 players on local UDP: each sees their own value and their own texts, no desync | passed 2026-12-31 (about 15 seconds) |
| X5 | 2 players over Battle.net for 10 minutes | open |

## Pathing problems overlay

Steps: `docs/dev/research-pathing-overlay.md`, Phase 0.

| Check | What it answers | Status |
| --- | --- | --- |
| P1 | The node pixel that StarDraft uses is the game's region center | open |
| P2 | A vortex happens on the test map `vortex-test.scx` where the overlay marks High | open |

## .dat edit preview

Steps: `docs/dev/research-dat-preview.md`, open questions.

| Check | What it answers | Status |
| --- | --- | --- |
| R1 | Remastered takes images.dat Remapping from an EUD write (a source says no; the view shows it now) | open |
| R2 | A preplaced unit with the remake option off keeps the old graphics in the game (the "old graphics" marker) | open |

## Data pictures

The rules of the Data workspace's pictures that are not compared with the game (or OpenBW) yet. Until 2026-12-08 a
"Needs verification" label on each picture said so (`docs/dev/ui-smells-audit.md`, fix 3).

| Check | What it answers | Status |
| --- | --- | --- |
| V1 | Unit direction: 0 is up and the values go clockwise | open |
| V2 | Unit size: a unit needs a gap as wide as its size, rounded up to walk tiles (pathing can be stricter) | open |
| V3 | Attack angle and launch spin go to each side of the front | open |
| V4 | How the game uses a weapon's forward and upward offsets | open |
| V5 | Sprite selection circle: the image (the value plus 561), its offset, and the health bar boxes of 3 pixels | open |
| V6 | Image player: images and overlays, shadows, glows, cloaks, flips, turning to the target, move steps and weapon cooldowns (other parts of the orders do not run) | open |
| V7 | Image timeline: the waits and the order of the script | open |

## Collaborative editing (not in the game: other systems and the deployed relay)

Steps: `docs/dev/research-collaborative-editing.md` and the merge notes of `dev/collab-1-0`.

| Check | What it answers | Status |
| --- | --- | --- |
| C1 | CI's Linux job compiles the new WebSocket client and passes both WebSocket steps | passed 2026-12-30 (run 52844286571, also the secure connection to collab.stardraft.app) |
| C2 | On a Linux desktop: host and join through collab.stardraft.app | passed 2026-12-30: three editors with the default server, on Linux with a virtual display; the machine reached the server through a local tunnel to its proxy |
| C3 | After the relay deploy (`npx wrangler deploy` in `tools/collab-relay/worker/`): a quiet session stays open past 100 s; an idle room ends after 30 minutes | open (needs the owner's deploy) |

## Keyboard shortcuts (macOS, not in the game)

| Check | What it answers | Status |
| --- | --- | --- |
| K1 | macOS: while a key records, Cmd+H, Cmd+M and Cmd+` reach the recorder and are refused; menu keys come back after another app has the keyboard | open |
| K2 | A Polish keyboard layout on Windows: AltGr letters type in a text field and run no shortcut | open |
