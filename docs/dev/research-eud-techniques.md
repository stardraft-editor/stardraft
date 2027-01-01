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

## Colors (draw function 13)

- Script 193 is the only one with `warpoverlay`. It counts the color number up, one for each tick: yellow, red, black.
  Without it the image is green (E27). Animation 115 is a wait block in script 193: it holds the color [72, 74].
- It works only on units, one for each colored image, because sprites take no orders. Effect pictures use sprites.
- Colors: green 249824, yellow BCB834, red 840404 [79]. We measured nearly the same.
- Not tried yet: a one-pixel dot (image 953, frames 209 to 211) in red, yellow or black. Script 193 shows frame 0 plus the
  direction. An animation past 27 that has `playframtile` or a frame set of 187 to 211 before its wait could show the dot
  with the color that is there. Scripts 398 and 400 also reach a `warpoverlay 2` that way.
- `warpoverlay` also moves the cloak draw functions (2, 4, 5, 7). Calling Init each tick holds the first stage [74].
- Draw function 17 fades in 48 ticks and then removes the image. With a script that has no Death animation it stays white [72].
- Selection circles: a local table of colors, one value for each player (the address is in the EUD book, "Player
  Selection Circle Colors"). Local data, so it may differ for each player [27].

## Tables

The topic's spreadsheet
(https://docs.google.com/spreadsheets/d/1fsmUtcxkLdz85_7iXB84x5Dx2QXjA7Duw4RaN7XsxPI/; its download is
`/export?format=xlsx`) has the numbers. Some of its cells turned into dates: 45707 is "2/19", so "2-19". We have not
checked it. iscript.bin answers the same questions by a search of our own.

- Frame Calling: which script and animation show each set of 17 frames, and the wait block that holds it. Sets 0 to 9 come
  at once (scripts 223, 224, 70, 70, 78, 163, 199, 75, 20, 29). Set 11 is script 70 with animation 11, then 155 after 8
  ticks. Set 12 (frames 204 to 220) is script 153 with animation 11, then 52 after 5 ticks.
- Colors: scripts 182 (animation 223), 183 (181), 185 (130), 188 (84), 190 (42) and 193 (0) count from 0 to 19, and all of
  them have wait blocks. 248 (50) and 354 (234) count from 13 to 19 with a walk animation.
- Orders that can play any animation: 113, 115, 119 to 122, 142 to 147, 180, 181, 185, 186.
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

For checks in the data editor and in Build:

- A unit with a script that ends its only image, or a sprite with no image left.
- Bullet scripts (`sigorder` or `domissiledmg` in the first tick) on a unit or a sprite.
- `.lo` opcodes (`imgoluselo` and others) or a subunit on an image with no .lo file.
- Attack or flingy opcodes in the script of a sprite that no unit has.
- Draw function 11 on anything but a health bar; 2, 4, 5 and 7 on a sprite with no unit.
- A weapon against air with a script that has no air attack animation, and the same for ground and Cast Spell: the "rock"
  doodad shows, and the unit stops. "Use Full Iscript" off limits the image to Init and Death.
- A frame that the image does not have: it is invisible.
- Move Control "iscript.bin" with a script that has no `move`.
- Unit types with fixed behavior: triggers cannot make a Scarab or an Interceptor; doors, traps and Nuclear Missiles cannot
  be moved; only Carriers, Reavers, Vultures and heroes have a hangar; a transport takes 8 units at most.

## Scenery

- Water: the warp texture (image 210, 192 x 192) with a second one over it that has script 374 and draw function 3, moved a
  few pixels every 100 ticks [77]. Smaller water: image 555, frames 0 to 2, half see-through, with images 973 and 975 in
  draw function 3 for ripples [78]. Coasts are hard: the edges are straight.
- Wake: image 7 or 57 with draw function 17. Bubbles: image 986. Fish: images 507 and 554 with script 169, draw function 10.
- Rain: image 35 for the drops and 213 for the splashes [70]. Slower, it is snow.
- Light and shade: image 318, frame 25, is very large and faint; some of them change the color of a place [79].
- Draw functions 3 and 8 bend what is behind them: 3 only what is below, 8 all that is drawn before it [72].

## Tricks from the Mad Science Facility

Source: https://eudtrg.github.io/mad-science-facility/ (read 2027-01-01; no code or map of it is used).

- Built (TRG-347 to TRG-356): keep orders, speed of a walking unit, push, block attacks, a palette color for one unit,
  leaderboard per player, own units as enemies, victory for one player, computer target priority.
- Left out, because they need helper units, change the game's lists of units or can crash: a faster attack for one unit, a unit
  that one player does not see, painted creep, frozen units, casts without the caster.
- Left out as too narrow: cast bar, unit layers, instant siege mode, longer order queues, units that explode on defeat.
- The speech flag (0x64086C) is not checked: the tests make no sound.
