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
| Death prevention: order Die becomes Stop, hit points 1, "cannot receive orders" off | 35 | no block; possible with Change a unit's property |
| No collision, and "gathering" to ignore others; air units: the three repulse values 0 each tick | 19, 28 | properties only |
| Place a unit at a point with order 17 (state 1, queue timer 0, order target x and y); also doors and traps | 69 | no |
| A unit or an effect that keeps its place at another unit's side, by direction (17 or 32 steps) | 20, 36 | no block |
| "The unit starts an attack": the cooldown jumps up | 20 | no block |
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

- Water: the warp texture (image 210, 192 x 192) with a second one over it that has script 374 and draw function 3, moved a
  few pixels every 100 ticks [77]. Smaller water: image 555, frames 0 to 2, half see-through, with images 973 and 975 in
  draw function 3 for ripples [78]. Coasts are hard: the edges are straight.
- Wake: image 7 or 57 with draw function 17. Bubbles: image 986. Fish: images 507 and 554 with script 169, draw function 10.
- Rain: image 35 for the drops and 213 for the splashes [70]. Slower, it is snow.
- Light and shade: image 318, frame 25, is very large and faint; some of them change the color of a place [79].
- Draw functions 3 and 8 bend what is behind them: 3 only what is below, 8 all that is drawn before it [72].
