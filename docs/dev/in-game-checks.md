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
| X6 | Each way to come: cursor, word by word, decode and flash, with centered and Korean texts and with the text's own colors. The cursor `_` is clear in the game's font; `\|` looks like a letter, and the block characters are missing in the font | passed 2027-01-01 (SD) |
| X7 | Each gradient, the gradient and the rainbow that move, blink, and a text of 186 letters with a rainbow, with effects on all 11 lines at the same time | passed 2027-01-01 (SD) |
| X8 | Each way to go: cursor (also centered), word by word, scramble and flash; the lines are empty after it | passed 2027-01-01 (SD) |
| X9 | Hide (fade) on a centered text that goes with a cursor, and Hide (with a cursor) on one that has none: the first stays in its place, the second moves by half the cursor | passed 2027-01-01 (SD) |
| X10 | Six effects at the same time with two players, two of them for one player only, and a random number | passed 2027-01-01 (SD): each computer shows its own lines, the random number and the units are the same |
| X11 | Cursor, decode, word by word, gradient, moving gradient and flash in HD | passed 2027-01-01 |
| X12 | A text with an effect and an image effect in one map | passed 2027-01-01 (SD and HD) |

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

## Data checks

The combinations of .dat values that the data editor and Build report (DAT-122 to DAT-124), in StarCraft: Remastered 1.23.10.
Each case is a map of its own: a trigger writes the values, makes the unit, moves it, gives it a ground and an air target, and
kills it. The unit is a Marine (image 239, shadow 240, dead body image 241, bullet image 527), if not said. The game test
tool also ran all 398 scripts on the four images outside the game: the checks and those runs agree on each crash when the unit,
the sprite or the bullet is made.

| Check | What it answers | Status |
| --- | --- | --- |
| K1 | A script that changes a unit, on a unit in its first tick: 232, 72, 148, 229 | crash. No crash: 147 and 91, which wait first |
| K2 | The same on a sprite: 80, 93, 314, 120, 92, 232, and 20 (after its wait) | crash. No crash: 72 (only the first tick) and 312 (`gotorepeatattk`) |
| K3 | The same on a bullet: 20, 91, 92, 93 | crash. No crash: 238, another bullet's script |
| K4 | The same on the shadow: 232, 72, 229 | crash. No crash: 236 (`sigorder` later) |
| K5 | No overlay file: script 125 on each of the four images, script 9 when the unit attacks | crash, also with the overlay field set: Remastered keeps the image's files. No crash: 9 with Use Full Iscript off |
| K6 | GRP File set to the graphic of a bullet | no effect: the Marine moves and fights as before |
| K7 | A Goliath turret on the Marine | crash, also with Special Overlay set. No crash: a tank turret on the Goliath |
| K8 | A script that ends the unit's image: 2 and 316 when the unit is made, 5 after 250 frames, 103 and 112 when it moves | crash. No crash: 2 on the shadow, 73 and 112 on a unit that stands |
| K9 | `switchul` on the shadow: 216 | crash |
| K10 | No Death animation: 288 and 336 on the shadow | crash when the unit dies. On the unit (335; 288 with Use Full Iscript off): no crash, but it stays on the map |
| K11 | An image that makes itself (script 78 on the shadow) | no crash: no check |
| K12 | Draw function 11 | crash on a unit, on its shadow and on a sprite |
| K13 | Draw functions 2, 4, 5 and 7 on a sprite | crash. No crash on a unit or its shadow; 1, 3, 6, 8, 9, 12 and 14 to 17 are fine on a sprite too |
| K14 | Draw functions on a bullet | 4 and 7 crash when the weapon fires, and 11 too. No crash: the others from 1 to 17 |
| K15 | No attack animation: script 75 on the Marine, an air weapon for the Zealot and the Firebat | the unit turns into a rock doodad and does no damage; no crash |
| K16 | No spell animation: the Marine's script on the High Templar | the order never ends, and there is no storm |
| K17 | Script 0, which has no `move` | the unit does not move, also with Movement Control 0. Use Full Iscript off: the same, and it does not attack |
| K18 | Frames that the image does not have: the Marine's script on the SCV | only the shadow shows |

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
| K19 | macOS: while a key records, Cmd+H, Cmd+M and Cmd+` reach the recorder and are refused; menu keys come back after another app has the keyboard | open |
| K20 | A Polish keyboard layout on Windows: AltGr letters type in a text field and run no shortcut | open |

## Effects (triggers)

Looked at in Remastered 1.23.10.13515, a map with one player: Installation and Jungle, HD and SD (2026-12-31).

| Check | What it answers | Status |
| --- | --- | --- |
| E1 | The looks: original, half see-through (6), shadow (10), blue (16), white (17) on units and on explosions | passed, HD and SD |
| E2 | The flat colors of script 193: 0 yellow, 1 red, 2 black, the same in HD and SD and in each of 8 games. Not used: 3 (white or slate blue), and 6 and more (gold in one game, dark green in another) | passed on two tilesets; the palettes have the same colors on all eight |
| E3 | An effect plays its frames, repeats, ends by itself, shows again and hides | passed |
| E4 | A layer that moves; Move an effect while it shows | passed |
| E5 | The effects stay in sync with two players | passed 2026-12-31, on local UDP: an effect, an animation and a still picture of square pixels, both players in the game after 41 seconds |
| E6 | An effect at the map's edge, and in the fog of war | the game goes on with an effect on the last pixels of the right and the bottom edge; how it looks there and in the fog: open |
| E7 | A saved game with effects loads | not needed: maps with EUDs do not support saved games |
| E8 | Hundreds of pictures: the start of the map and the speed of a cycle | 1,800 pictures are made and show; the speed is not measured |
| E9 | Kill and Remove for all players: the effects go on, and Move an effect works after it | passed |
| E10 | The units that made the pictures come back: more pictures than the game has units (1700) | passed with 1,800 |
| E12 | The patterns: ring, cross, fan, spiral and trail stand where the page shows them, and each copy starts after its delay | passed, HD and SD |
| E13 | Many copies at the same time | 40: 60 pictures a second, as without effects. 256 that all change each 2 frames: in the right places, but 18 to 40 pictures a second |
| E14 | An effect in a direction: a unit's image turns, is mirrored to the left, and the places turn (0, 64, 80, 160, 208 and 224) | passed, HD; also SD with Afterimages at 0, 64, 96 and 160 |
| E15 | An effect with a sound goes on and repeats | the game goes on; that the sound is heard: open |
| E16 | Animated images of spells: Recall, Stasis Field, Maelstrom, EMP, Irradiate, Ensnare, Psionic Storm | passed, HD |
| E17 | A map that uses all 8 players, with a computer as Player 8, who then owns the units of the effects | passed, HD: 576 pictures (1 run) and 1,728 (2 runs), 14 seconds each |
| E18 | A still effect with a computer as Player 8 | failed: the game stopped. Passed after the unit that moves the images got no order again after Move Unit |
| E19 | Two pictures together (2,398 and 2,141 dots), one of them an animation; no player free, and a computer as Player 8 | passed, HD. With units of player 12 (before), the game made no units on some maps |
| E20 | An animated and a still picture and an effect on one map; one still picture and an effect with a computer as Player 8; Hide a picture; "once, then hide"; "once, then stay" | passed, HD and SD |
| E21 | Rectangles: the images 192 (frame 1, 96 x 128) and 210 (192 x 192) are the only large full rectangles that are the same in HD and SD (E25 has a small one). Eight of 192 in flat red and white over each other | passed: the same pixels in HD and SD, a later layer over the ones before it |
| E22 | A picture of square pixels: a 20 x 22 animation of 4 frames with another animation, and with a still picture, on one map; one direction for all frames | passed, HD and SD: each pixel in its place. The game hides an image whose middle a player cannot see, so a part of the black edge can miss in the fog of war. With sight there, it is complete |
| E23 | Hiding the dots that wait in the map's corner with the sprite's flag 0x20 or its image's flag 0x40 | failed, HD and SD: they do nothing. Blocks that wait show above the minimap when a player looks at the bottom left corner with sight there |
| E24 | A dot whose middle is past the map's edge stays on the edge, and its image's offset (0x0E, 0x0F) shifts it | failed, HD and SD: the offset does nothing |
| E25 | One map pixel: the image 953, frames 209 to 211 (also 955, frame 213). Blocks of 10 x 10 with the looks 0, 10, 16, 17 and 6 | passed, HD and SD: the same place and size, no gaps. Dark violet, a shadow, blue, white and half see-through. The flat colors of script 193 cannot show these frames |
| E26 | More images that are the same in HD and SD: 503 (a white disc, 28 x 28) in white, red, yellow, black, light cyan, as a shadow and half see-through; 360 frame 16 (a thin line); 396, 958, 959 (crystals); 426 frame 12; 955 frame 205; 211 frame 7. Red or yellow on 360, 396, 426 and 211 | passed, HD and SD: the same place and size |
| E27 | Flat green: draw function 13 with script 203, on the images 192 and 953 | passed, HD and SD: 36, 152, 36 on any frame, also on one map pixel, for each player |
| E28 | Flat red, yellow and black on one map pixel (953, frame 209): draw functions 9, 13 and 14, the owner, the remapping of images.dat, and writes to the image after it is made (0x08, 0x0A, 0x18, 0x1A, 0x2C, 0x30) | failed: only script 193 sets the color number, and it starts at frame 0. In a picture, a large rectangle that others cover until one map pixel shows gives these colors. A unit can hold each of the three on one map pixel: L4 |
| E29 | All 562 images and frames of the painted pictures' dots, and their drawing in the editor | passed: the same place in HD and SD, but 360, frame 14, is 11 px off in HD (not used now). 979 and 980, frame 14, have two parts 40 px from each other. The outer cells of the test were cut by the edge of the screen |
| E30 | The ready-made scenery, HD and SD: Pond (43 sprites), Wake (32), Rain (120), Snow (96), Shade (1) | passed: the same places and sizes, 60 pictures a second. The Pond's water is about 25 % wider in SD, with a harder edge |
| E31 | Rain and snow go on without a break when the effect repeats, also with a longer layer in the effect; a wake turned to 64 and 160 | passed, HD and SD |
| E32 | Images for scenery that were left out | A light: image 318, frame 25, can hardly be seen in HD and not in SD, and the large glows (211, 213, 318, 928) have other shapes in HD and SD. Shadow images (277, 287) in the look Blue: black in HD, dark blue in SD. Draw function 3: almost nothing shows on plain ground. Ripples (973) as splashes of rain: filled discs in SD. A large area of water was not tried: its edges are straight |
| E33 | Text of one map pixel dots (image 953, frame 209) in the letters of the 1.16.1 fonts 8 and 10, on badlands ground: white, blue, green, gray (white with a shadow over it), and a shadow at the lower right | passed, HD and SD, with no units ([screen-drawing-plan.md](screen-drawing-plan.md)) |
| E34 | The same text in the color of a player: images 954 and 955, frame 213 | failed: nearly black in SD with 954, no color in HD, and no color with 955 |
| E35 | Labels that type, slide, dissolve and wave at the same time: 1,941 dots, 197 moves in each frame of 2 game frames | passed, HD and SD |
| E36 | Pixelated pictures beside and below each other: five of 108 px (2,097 dots) and four of 36 px with pixels of one map pixel (2,266 dots) | passed, HD and SD. Before, the black edge of one covered its neighbors |
| E37 | Pixels that never change, with sprites of their own for the units (TRG-381): three signs of 3,825 pixels in one view, and 8,925 on the map with More units and sprites | passed 2027-01-02, two players: each pixel in its place, 12 F5 presses, minimap jumps, SD and HD |
| E38 | The same with a picture of one frame in 4 colors (1,553 dots), a text that changes, an effect and a battle on the map | passed 2027-01-02, two players: SD and HD, 24 F5 presses and minimap jumps. The picture must use the movable dots: with units' sprites, its dots lay over each other in a wrong order, and neither another order, other sprite numbers nor 200 elevation levels made it right |
| E39 | Fixed pixels at the four corners of the map, while a trigger removes all units of the elements' player 20 times or more | passed 2027-01-02, two players, with F5. 2,353 pixels that change with More units and sprites: passed too. A unit at the edge must be moved there, and all its fields put back after Move Unit: a computer's unit with the order of Move Unit stops the game |
| E40 | "Kills of all the players {score}" twice, with the words fixed and only the number movable, and the same map with all of it movable | passed 2027-01-02: no pixel of the texts differs, SD and HD. (A fixed pixel is made 28 above its place, as the movable ones: the image has its pixel there.) |
| E41 | A looping effect while a trigger removes all units of the elements' player two or more times | failed in the game test tool, also without More units and sprites: it stopped at the second removal. Passed after the unit that moves the images got all its fields back after Move Unit, as the one of the pixels |
| E42 | Show an element permanently: a text with a value on a filled box and a green text at 3 places, and a number in the middle of two locations in every cycle, with pictures, effects and 40 units that fight | passed 2027-01-02, two players, SD and HD: each pixel in its place, once, and the value as it was. 24 F5 presses and minimap jumps: OK with 3,264 pixels in the view and 120 units that fight (3 runs); about 3,800 with 40 units stopped the game, and 4,320 did not without units |
| E43 | One of about 65 builds of one map with Freeze protection did not start (an EUD error at 0x650968, 6 of 6 runs). The same project built again starts | open: the built file stops its own triggers in the first frame, after 31,275 of 1.6 million. Build again |
| E44 | Elements with 4 and 6 players who look at different places, fights of 300 units, effects and pictures | failed before: with four players, three were dropped after some seconds. Units that make the pixels lie over each other, the game moves them apart with random numbers, and a pixel moved on one computer changed the order. Passed 2027-01-02 after the fix (TRG-333): 4 players in 5 maps, 6 players in one. In the game test tool also 8 players, views that jump at random, flying units over the waiting pixels, and permanent elements every 30 frames |
| E45 | F5 by four players, 24 times, with about 650 units in one fight | 1,046 pixels: 3 runs OK; up to 2,600: 10 runs OK; about 2,900: 2 of 8 runs stopped |
| E46 | The unit that moves the pixels belongs to Player 12 (given to it after Create Unit), and triggers remove or give away all units of Player 8 or 12 | passed 2027-01-02 in the game test tool and in Remastered with four players: Player 8 has no units, supply or Scourge count from it. Give Units from All players gives nothing: it needs the owner |
| E47 | More pixels that change: 2,480 in a map with 7 units, in place of 2,400 | 2027-01-02, four players, 24 F5 presses: all pixels show, no desync. But until the units get sprites of their own (about 4 seconds), the game refused 40 units of a trigger ("Unable to create unit"); with 2,400 it made them all. So 2,400 stays |
| E48 | The units that make the images belong to Player 12 too, from the cycle that creates them | passed 2027-01-02 in the game test tool: Player 8, also as a computer, never has one, and the picture and the game's random numbers are the same as before. In Remastered: open |
| E49 | Two pixels in one sprite (TRG-383): boxes of 3,600 and 4,000 pixels, and eight texts with shadows and values, four players | passed 2027-01-02, SD and HD: no pixel is missing or out of place, white is 255. 24 F5 presses: OK with 4,000 pixels in the view (3 runs) and with the other maps (3 runs each) |
| E50 | The same in a fight of up to 640 units, 24 F5 presses by four players | 2,600 pixels: 3 runs OK. 3,200: F5 stopped 3 of 3 runs, and 2 runs with no F5 were OK. So it is the number of pixels, not of sprites, that counts for F5 |
| E51 | Large images as one sprite behind texts: 192 frame 1 (96 wide) and 210 (192 wide) with the draw functions 10, 13, 16 and 17, and 503 with 10, made after the pixels | passed 2027-01-02, SD and HD, with one F5: as a shadow (10) they are even dark see-through panels, 13 is plain green, 17 plain white, 16 plain on 192 but with spots on 210. The texts are on top. Not built |
| E52 | The same while triggers remove the units that make the pairs, give them away and give them orders in the first 5 seconds, with effects | passed 2027-01-02, SD and HD: every pixel in its place. In the game test tool the map with Give stopped; the one with no Give ran |
| E11 | What the corner with the hidden pictures looks like | the minimap panel covers it; an explosion of 200 pixels shows its edge |

What stops the game, so the code avoids it: a unit that dies with no sprite (it gets a spare one, which is taken away 3 frames
later), and a unit made in the last pixel rows of the map (the pictures are made 64 pixels up). Remastered does not hide a sprite
when a trigger clears its visibility byte. Move Unit finds the carrier only when it searches the whole map.

## Blocks for one unit (triggers)

Checked in Remastered 1.23.10.13515 with maps built from the blocks (badlands), HD, on 2026-12-31. The numbers were read from
the game's memory.

| Check | What it answers | Status |
|---|---|---|
| U1 | Survive deadly hit: a Zealot against 6 Zerglings, 2 Zealots and a Ghost | passed: 91 hits survived in 10 seconds, no deaths and no kills counted. With the block off, it dies |
| U2 | A unit with the block in a Dropship; then Kill this unit | passed: nothing breaks in 11 seconds, and the kill works |
| U3 | For each new unit with units at the front of the list | with 5 such units, eudplib's usual loop finds 6 of 46 units; with an allowance of 60 it finds all |
| U4 | Remove unit collision: a Marine in a ring of Zealots that stand | passed: it walks out; one without the block stays |
| U5 | 8 Wraiths with the block fly to one point; then it is off, and a new Wraith comes | passed: they do not push each other, then they move apart. The new Wraith is not pushed. With zeros in the push values, a later Wraith was pushed 40 pixels |
| U6 | Place unit at point: Marine, Siege Tank (both modes), Goliath, Zergling and Wraith | passed: exactly on the point, the turrets too, and each one then moves by an order |
| U7 | A door and a trap (Installation doors, on badlands) | passed: exactly on the point, and they keep their order 167 |
| U8 | A point outside the map; the placed units die, also in the same cycle | passed: the unit is at the edge, and the game goes on. A Ghost that died in the same cycle stopped the game (0xD0 is its nuke target dot), so Ghosts and workers use Move Unit (at the bottom edge, which has no free ground, they stay) |
| U9 | Order one unit to a point in the same trigger, after the placement | passed: it moves from its new place. The order 17 clears the order target, so the helper keeps the target until the unit is placed |
| U10 | Keep unit beside unit: a Wraith above a Ghost that walks, and a Marine in front of it that turns with it | passed: at most one step behind, exactly there when the Ghost stands. The two then attack from there |
| U11 | Keep location beside unit | passed: the point is right, and the size stays |
| U12 | Unit attack started: Marine, Siege Tank (both modes), Goliath, Zealot, Hydralisk, Dragoon, Zergling, Wraith, Mutalisk and SCV, against the hits on a target | passed: once for each attack (a Zealot hits two times). It does not see a Reaver's Scarab |
| U13 | Selection circle color: 0, 1 and 2, HD and SD | passed: green, yellow and red, from the next selection on. 3 is black, 17 light yellow, 111 and higher change with the ground |
| U14 | Selection circle color after a change of alliances | the game sets all colors again |
| U15 | All these blocks at the same time with two players, a circle color for one of them | passed on local UDP: after 25 seconds, position, hit points and order of all units are the same on both computers; the colors are different |
| U16 | Player colors with EUD (0x581D76, 0x581DD6), HD and SD | passed: the first of the 8 bytes is a number of the tileset's palette; all values 0 to 239 compared with the palette. 14 to 199 are the same in all 8 tilesets |
| U17 | The same on a map with a CRGB section, one and two players | the game does not use the EUD colors, for any player |
| U18 | A project with custom colors for Players 1 to 3, built (CRGB is out), one and two players, HD and SD | passed: the colors show from the start |
| U19 | Change player color for Players 1, 3 and 4 during the game, with units that have Player 1's and 3's color by Change a unit's color, HD and SD | passed: units, these units too, and the minimap change at once |
| U20 | Move this unit and Give this unit, keeping orders: Marine, Siege Tank, Wraith, SCV, Ghost and two Wraiths on one point, on the way to a point | passed: each one goes on to the same point (order 6), and the owner changes. Without it, the unit stops |
| U21 | Change a unit's speed: Marine, Zealot, Zergling, Vulture, Wraith and Siege Tank at 50% or 200%, then 100% | passed: the distances are half or double, also back in the other direction; at 100% the type's own values are back. A walking unit's top speed alone changes nothing. A Marine at 50%: Stim Packs make it half faster, Ensnare half as fast, and a Defensive Matrix changes nothing |
| U22 | Push this unit: 200 pixels at speed 10 in several directions, standing and walking, toward a Supply Depot, the map's edge and another unit | passed: the distance is right; the depot, the edge and the other unit stop it. The units then follow orders as before. After Place unit at point in the same cycle, the push starts at the new point |
| U23 | Block unit attacks: Marine (also with Hold Position), Siege Tank, Goliath, Wraith and Zergling at a Supply Depot for 3 seconds, then allowed | passed: no damage while it is on, damage again after it |
| U24 | Custom unit color on Marine, Siege Tank, Goliath and Bunker, and Change a unit's color on a Siege Tank, HD and SD | passed: body and turret have the color |
| U25 | Leaderboard for one player, two players with other boards (resources, resources with a goal, kills, greed) | passed: each computer shows its own board |
| U26 | Set alliance for own units: enemy, then ally | passed: the units shoot each other, and stop with ally |
| U27 | Single victory for one player, two players | passed: the winner gets the victory window, the other one plays on, and can win later |
| U28 | Computer target priority, computer Hydralisks at a Medic, a Marine and an Ultralisk: Medic first, Marine last, and both as usual again | passed: first, they hit the Medic too; last, they hit the Ultralisk and not the Marine. As usual gives the values 1 (Medic) and 100 (Marine) back. A Marine that shoots at them is attacked also when it is last |
| U29 | Tile state on a map with water and cliffs, 232 places against where a Marine can walk away | passed: 229 are the same; at 3 walkable ones the Marine was held. The game's own table (0x6D1260) leads to zeros |
| U30 | All of these at the same time with two players, 20 seconds | passed on local UDP: position, hit points, order and owner of all units are the same on both computers at 3 times; the leaderboards are different |
| U31 | Text in extended player colors, with EUD colors and with RGB colors (CRGB) | does not work: the text color codes 0x01 to 0x1F keep their colors, and `{:c}` prints the code nearest to the player's color. The table of the text colors (game\tfontgam.pcx) was not found in memory: a read of an unsupported address ends the game |
| U32 | A leaderboard for one player while the other one sees units owned, two players, units in production: with the leaderboard of units owned for all, and in Run local block only | no desync found: the random number, all units and the two tables of unit counts (0x582324, 0x584DE4) are the same on both computers, 101 samples in 500 cycles. It stays a warning |
| U33 | Leaderboard for one player with a random goal, two players | passed: the random number and the units are the same on both computers |
| U34 | Move this unit, keeping orders: an SCV and a Marine to a place full of Supply Depots | passed: they stay, and keep their orders |
| U35 | Push this unit on an SCV that gathers minerals | passed: it does nothing, and the SCV brings 8 minerals back |
| U36 | Move this unit, keeping orders, two times in one cycle on a Wraith, with another Wraith on its place | passed: it is at the second place, and goes on to its point |
| U37 | Place unit at point, a move order and Move this unit (keeping orders) in one cycle on a Wraith alone on its place, and two moves on one with another Wraith on its place (the second does not keep orders) | passed: both are at the second place; the first one goes on to its point, the other one stops |
| U38 | U25 and U30 again after the merge of 2027-01-01 | passed |
| U39 | A picture with 4 colors, a custom color for Player 1, and Player 1's color changed in the game by code, two players, HD and SD; the picture alone | passed: the picture has palette colors and keeps them, and Player 1 changes. Alone, the picture has its exact colors |

## Unit looks (trigger_looks.h, not in the editor yet)

Looked at in Remastered 1.23.10.13515, a map with one player, HD and SD (2026-12-31). The map is the test's own:
`unit_looks_test eps main.eps`, built with euddraft on a 64 x 64 map. "Simulator" is 1.17's rules, each game frame read.

| Check | What it answers | Status |
| --- | --- | --- |
| L1 | A unit holds one frame (Marine, 106) in its own colors | passed, HD and SD; simulator: 150 frames, always 106 |
| L2 | The same frame in yellow (188, 184, 52), red (132, 4, 4) and black | passed, HD and SD, for 14 seconds |
| L3 | The same frame in white (255, 255, 255), held by order 174 each 2 game frames | passed, HD and SD, for 14 seconds. With each 3 frames it was grey in some pictures |
| L4 | One map pixel (953, frame 209) in yellow, red, black and green | passed, HD and SD: the same colors as L2, and green 36, 152, 36 |
| L5 | Loops: a script of the game (332), the triggers (213, 0 to 8), a red loop (332), a yellow walk (239, 89 to 96) | passed, HD and SD |
| L6 | A Vulture that looks like a Zealot and a Wraith that looks like a blue Marine, then Move | passed, HD and SD: they go there and keep the look. Infantry with a look stands still (simulator) |
| L7 | The unit's own animation by order 185 while a Marine moves | passed, HD: the Marine goes on to the same place. That the animation shows: simulator |
| L8 | Make and clear again and again, three white units from different frames, an Order trigger for the units of the looks | passed, HD and SD: 17 rounds, the units stay in their places and white. The unit counts and the supply stay right: simulator |
| L9 | Two players, a computer as the owner, 64 units, a building or a unit with a turret as the wearer | open |

The addresses that count by these runs in Remastered: orders.dat 0x664B00, 0x664D40, 0x664E00 (order 185); the tileset's number
0x57F1DC; sprites.dat 0x666160; images.dat 0x669E28, 0x66E860, 0x66D4D8, 0x66EC48, 0x66C150; in the unit 0x20, 0x28, 0x4D, 0x4E, 0x4F, 0x54, 0x57,
0x58, 0x5C, 0x85 and 0xDC.
