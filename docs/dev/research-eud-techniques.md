# EUD techniques from the staredit.net topic

What the "[EUD] Documentation Thread" (https://staredit.net/topic/17533/, 81 posts, 2018 to 2026, mostly by Sie_Sayoka)
says about graphics and units, compared with StarDraft on 2026-12-31. Numbers in brackets are posts. These are claims of
the topic, not checks: an address or a trick goes into a block only after a run in Remastered (HD and SD) with a row in
[in-game-checks.md](in-game-checks.md), or with a "Supported" row in the EUD book. The posts' attachments are other
people's maps: read them for ideas only, and copy nothing.

## How a look is made

- Unit, bullet or thingy > one sprite > one or more images. An image keeps the draw function that it was made with. A morph
  into its own type makes a unit's images again [72, 64].
- An image has only the frames that its script asks for. A direction adds 0 to 16 to the frame [16].
- A spell order (the ones whose animation in orders.dat is 7, Cast Spell) can play a different animation: write the number
  in orders.dat, then give the order [26, 64]. Numbers 28 to 255 read past the script's list, so they start at other places
  of iscript.bin [63, 71]. They are fixed for a script, and some of them crash. Setup: no target (130), no energy (44), the
  timers of the order and its queue to 0, order state 0, movement flags 1 before the next one.
- A script's wait block holds the frame and the color. So: play an animation that shows the wanted frame, then call the
  wait block [71].
- Order 174 makes the white warp flash of any Protoss unit with that image (order state 0, order signal 1) [64, 74].

StarDraft's own way is in `src/trigger_looks.cpp` (`trigger_looks.h` tells how it is used). What we found for it, in
Remastered where [in-game-checks.md](in-game-checks.md) ("Unit looks") has a row, else in the simulator:

- **Play an animation.** In orders.dat, for order 185: Use Weapon Targeting (0x664B00) 0, Energy (0x664E00) 44, Animation
  (0x664D40) the number. In the unit: order 185 (0x4D), its state, signal and timers 0 (0x4E, 0x4F, 0x54, 0x57, 0x85), the
  target (0x58) its own place (0x28) with no unit (0x5C), movement flags 1 (0x20). It plays in the same game frame, and the
  unit does not turn. The next one can come one frame later. 0x57 is the spell's cooldown: without it, the next one waits
  about 10 frames. 0x85 is the timer of the order queue (not 0x86).
- Keep the order's own Targeting weapon (0x665880). With 130 (none) and its own place as the target, Remastered waits for ever
  in state 1. (The simulator does not.) Never set the unit's turn speed to 0: the game divides by it and stops.
- **Any frame.** `playframtile N` shows frame N plus the tileset's number (0x57F1DC, two bytes, it wraps). With the number set
  to the frame minus N for one game frame, any image shows any frame. Script 203 has it in Init (N = 0) and then waits.
  Script 193 has it in animation 114 (N = 1280), with 115 as the wait block. Animation 27 also has it, but as a bullet.
- **Order 174 dresses any living unit**, not only Protoss: it makes the unit's images again, from sprites.dat and images.dat as
  they are in that game frame. "Use Full Iscript" must be 0 then (the order plays animation 21, which most scripts do not
  have). The image keeps that 0, so no later order changes the look: the unit can move, but its attack has no animation. To
  take the look off, the unit's images have to be made again with 1, and only a script with animation 21 survives that.
- After the game frame the unit still has the order 174 or 185 (the simulator). Then its own order can go back. If the byte is
  another one, a player's command came in between: leave it. After an animation, set the order's state to 0 too, or a unit that
  moved stops there.
- Units whose steps come from their script (infantry: flingy.dat's movement control 2) stand still while they wear a look.

## Colors (draw function 13)

- `warpoverlay` sets the color number. Script 193 counts it in Init, one for each game frame after the unit is made: yellow, red,
  black (E2), then slate blue, black, and from 6 on gold or dark green. Without it the image is green (E27). Animation 115
  only waits, and holds the color [72, 74].
- It works only on units, one for each colored image, because sprites take no orders. Effect pictures use sprites.
- Colors: green 249824, yellow BCB834, red 840404 [79]. We measured nearly the same.
- **One map pixel in yellow, red or black: yes, on a unit.** Image 953, frame 209, draw function 13, script 193: after 0, 1 or 2
  game frames play animation 114 with the tileset's number 209 - 1280, then 115. The search shows that no script gets the
  frames 209 to 211 with a color without the tileset's number. It costs one unit and one sprite for each dot, so it is no way
  to make a picture.
- `warpoverlay` also moves the cloak draw functions (2, 4, 5, 7). Calling Init each tick holds the first stage [74].
- Draw function 17 (white) fades in 48 ticks and then plays Death. With a script whose Death only waits, the topic says that it
  stays white [72]; for us such an image ends invisible, and script 193's Death makes the unit explode. A script's
  `warpoverlay` does not help: the image becomes invisible. What holds it: order 174 each 2 game frames, which makes the image
  again before the first step of the fade. (With 3, each third frame is grey.)
- Selection circles: a local table of colors, one value for each player (the address is in the EUD book, "Player
  Selection Circle Colors"). Local data, so it may differ for each player [27].

## Tables

The topic's spreadsheet
(https://docs.google.com/spreadsheets/d/1fsmUtcxkLdz85_7iXB84x5Dx2QXjA7Duw4RaN7XsxPI/; its download is
`/export?format=xlsx`) has the numbers. Some of its cells turned into dates: 45707 is "2/19", so "2-19".

`tools/gen_unit_looks.py` answers the same questions from iscript.bin: it follows all 256 animations of all 398 scripts.
23,050 of them do not exist, 61,412 stop the game or do not end, 4,163 make sounds, bullets or other pictures, and 13,263 are
harmless. `src/data/unit_looks.inc` has the cheapest safe ones: 70 frames, 46 loops and 19 scripts that count the color number.
`--report` lists all of them.

- Frame Calling: which script and animation show each set of 17 frames, and the wait block that holds it. Sets 0 to 9 come
  at once (scripts 223, 224, 70, 70, 78, 163, 199, 75, 20, 29). Set 11 is script 70 with animation 11, then 155 after 8
  ticks. Set 12 (frames 204 to 220) is script 153 with animation 11, then 52 after 5 ticks. Both are right, but they are walk
  animations: the unit moves. With the tileset's number, no set needs its own script.
- Colors: scripts 182 (animation 223), 183 (181), 185 (130), 188 (84), 190 (42) and 193 (0) count from 0 to 19, and all of
  them have wait blocks. 248 (50) and 354 (234) count from 13 to 19 with a walk animation. Right. Init of 182 to 190 also makes
  a shadow, so only 193 can make a unit alone. More scripts count from 13: 65, 230, 233, 234, 235, 239, 242, 247, 249, 356 and
  379. Not right: scripts 398 and 400 never get to a `warpoverlay`.
- Orders that can play any animation: 113, 115, 119 to 122, 142 to 147, 180, 181, 185, 186. Right (all in the simulator, 185 in
  Remastered).
- Loops & Runs: for each range of frames and each speed, a script that repeats it or plays it once.
- Unused frames, shadow offsets, image linking, and which opcodes crash a unit, a bullet or a sprite.

## Units

| Technique | Posts | StarDraft |
|---|---|---|
| Death prevention: order Die becomes Stop, hit points 1, "cannot receive orders" off | 35 | Survive deadly hit |
| No collision, and "gathering" to ignore others; air units: the three repulse values 0 each tick | 19, 28 | Remove unit collision (not with zeros: they push later units) |
| Place unit at point with order 17 (state 1, queue timer 0, order target x and y); also doors and traps | 69 | Place unit at point (the point is at 0xD0, not the order target) |
| A unit or an effect that keeps its place at another unit's side, by direction (17 or 32 steps) | 20, 36 | Keep unit beside unit, Keep location beside unit |
| "The unit starts an attack": the cooldown jumps up | 20 | Unit attack started |
| Take a unit off the list of active units: its picture stops (half a cloak, half a fade), it shows in fog | 72, 79 | no |
| More than 8 interceptors: write a low count into the hangar | 28 | Change a unit's hangar |
| Transports: 8 units, state flags of the units inside, unload timer | 36 | properties only |
| Creep: buildings with "requires creep" and Zerg make it; the size is the placement box; it goes only on an update | 15 | no |
| Subunit turrets on other units (needs a .lo file on the image) | 11, 12 | data editor only |

## What crashes or breaks the game

The data editor and Build report these (docs/spec/data-editor.md, DAT-122 to DAT-124). All were tried in the game
(docs/dev/in-game-checks.md, "Data checks"):

- A unit with a script that ends its main image: when it is made, or later in an animation such as Walking.
- Bullet scripts (`sigorder` or `domissiledmg` in the first tick) on a unit or a sprite. Other commands that change a unit
  (attack, turn, `move`, `setfldirect`, `nobrkcodestart`) crash there too, and in a bullet. They are fine once a unit is there.
- `.lo` opcodes (`imgoluselo` and others) or a subunit on an image with no .lo file. A new value in the overlay fields does not
  help: Remastered keeps the image's own files (the same for GRP File).
- Attack or flingy opcodes in the script of a sprite that no unit has, after the sprite's first tick.
- Draw function 11 on anything but a health bar; 2, 4, 5 and 7 on a sprite with no unit; 4 and 7 on a bullet.
- `switchul` in an overlay, and an overlay with no Death animation that never ends: the game crashes when the unit dies.
- A weapon against air with a script that has no air attack animation, and the same for ground: the "rock" doodad shows, and
  the unit does no damage. With no Cast Spell animation, the order never ends.
- "Use Full Iscript" off limits the image to Init and Death. It takes the crash away, but the unit does not move or attack.
- A frame that the image does not have: it is invisible.
- Move Control "iscript.bin" with a script that has no `move`.

Not reported, because they did not hold in the game or are not proved:

- A sprite whose image ends: the sprite goes, no crash. An image that makes itself: no crash.
- `nobrkcodeend` and `gotorepeatattk` with no unit: no crash.
- Movement Control "flingy.dat control" as the fix for a script without `move`: the Marine did not move with it.
- Sprites that the map places: the game makes them before the first trigger, so with the game's own values. Not tried.
- Building animations that a script does not have (Built, Is Working): not tried in the game.

Not checked in the data, because it is not a .dat value:

- Unit types with fixed behavior: triggers cannot make a Scarab or an Interceptor; doors, traps and Nuclear Missiles cannot
  be moved; only Carriers, Reavers, Vultures and heroes have a hangar; a transport takes 8 units at most.

## Scenery

StarDraft has Pond, Wake, Rain, Snow and Shade as ready-made effects, with images of its own choice (E30 and E32 in
[in-game-checks.md](in-game-checks.md)). A large area of water and a light were left out.

- Water: the warp texture (image 210, 192 x 192) with a second one over it that has script 374 and draw function 3, moved a
  few pixels every 100 ticks [77]. Smaller water: image 555, frames 0 to 2, half see-through, with images 973 and 975 in
  draw function 3 for ripples [78]. Coasts are hard: the edges are straight.
- Wake: image 7 or 57 with draw function 17. Bubbles: image 986. Fish: images 507 and 554 with script 169, draw function 10.
- Rain: image 35 for the drops and 213 for the splashes [70]. Slower, it is snow.
- Light and shade: image 318, frame 25, is very large and faint; some of them change the color of a place [79].
- Draw functions 3 and 8 bend what is behind them: 3 only what is below, 8 all that is drawn before it [72].

## Tricks from the Mad Science Facility

Source: https://eudtrg.github.io/mad-science-facility/ (read 2027-01-01; no code or map of it is used).

- Built (TRG-367 to TRG-376): keep orders, speed of a walking unit, push, block attacks, a palette color for one unit,
  leaderboard per player, own units as enemies, victory for one player, computer target priority.
- Left out, because they need helper units, change the game's lists of units or can crash: a faster attack for one unit, a unit
  that one player does not see, painted creep, frozen units, casts without the caster.
- Left out as too narrow: cast bar, unit layers, instant siege mode, longer order queues, units that explode on defeat.
- The speech flag (0x64086C) is not checked: the tests make no sound.
