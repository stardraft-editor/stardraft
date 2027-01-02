# Plan: icons, text and menus drawn with dots

Status, 2027-01-01: icons, text and boxes are in the program (steps 1 to 3 of section 9 without effects; rules TRG-330 to TRG-336 in
[triggers.md](../spec/triggers.md)). They are parts of a drawing in Definitions, and blocks show or hide the whole drawing. Menus are
drawings with buttons (TRG-337). Where the built version differs from the plan, the text says so.

The next form of all this is in [elements-plan.md](elements-plan.md): one tab for drawings, pictures and effects.

Three features draw with the same dots (sprites of one map pixel): **icons**, **text** and **menus**. They share one part that draws.

## 1. Place and audience

Each drawing has a place and an audience. They are the same two controls in all three features.

| Place | Where it is | Who can see it |
|---|---|---|
| On the map | a location, or a unit that it follows | all players, or one player |
| On the screen | a corner of the game view and a distance from it | all players, or one player; each at the same point of their own screen |

"All players" on the screen means that each player has it on their own screen. The text can still be different for each player
("Score: {Score}" with a player variable).

How it works: all computers have the same dots. Each computer puts them where its own player must see them. For a player who must not see
the drawing, the dots go to the corner where hidden dots stay. No random number and no trigger condition depends on the place.

Today's picture code moves the dots with a unit, and that unit changed the game on one computer only: the players lost each other within
20 seconds. Five changes keep the computers equal:

1. The moving unit has no sight while it moves the dots. Its sight opened the fog at the label, at another place on each computer.
2. Its type while it moves (33, Scanner Sweep) has a negative size from the start of the map, so it overlaps no other unit. Else the units near
   the label check their path again.
3. Its own path flag is cleared after the moves.
4. The dots get a sprite type that no unit has.
5. After the moves, the unit goes back with a spare sprite of that type, not with its own. Found 2027-01-02: with its own sprite, a player who
   pressed F5 (HD or SD) and then got moved dots was no longer equal to the others. In Remastered, two players: each game with 12 presses
   lost a player. With the spare sprite, none was lost in 8 games, also with F5 while the map still makes the dots. Moves that all computers make in the same frame (pictures, effects) are safe.

Tests of two players must also run in HD, press F5 and move the view in one game only: the test games start in SD.

The sight of 1 is put back after the moves, because Scanner Sweep needs it. Without 4, Remastered stops when the players see different drawings.

- After the dots are made, each computer uses them on its own: which dots are free, and what they show, can differ.
- The dots are not divided between the players. Eight players with eight menus need as many dots as the largest menu.
- The view's top left is at `0x62848C` and `0x6284A8`. Triggers run before the view moves, so the drawing uses the speed of the last frame
  to be at the right place. When the view changes its direction, the drawing is off for a moment.
- Decided 2027-01-02: the map does not take over the scrolling. In a test map it set the scroll speeds (`0x513B68`) to 0 and moved the view with
  CenterView in the same step as the drawing. The drawing then stayed exactly in place, but triggers would have to do again what the game does:
  the player's scroll speed, the focus of the window, menus, the chat and the wide screen. The view would also move only 24 times a second.
- The first version has the corner top left only. Later: bottom left (above the console). The right side needs the width of the view (640 in SD, 853 in HD
  widescreen), and no address of it is known.

## 2. One drawing part

Today each picture has its own dots, and the map stores each move of each dot. That does not fit a text that changes or a menu.
The new part works in this way:

1. **A pool**: the map makes N dots of each look (white, green, blue, shadow) one time at the start. A drawing borrows dots from the pool and
   gives them back. N is computed from the drawings that can show at the same time.
2. **Packed shapes**: an icon or a letter is a small bitmap in the map. The map unpacks it only when the drawing changes, into a list of
   points. In each frame it only adds the place to the points.
3. **The outline is not stored.** The map computes it from the shape.
4. The dots are made on all computers, in the same frames. A computer cannot make dots for its own player alone: the later sprites and units
   would differ. This costs nothing extra, because all players use the same dots.

### The budget

The dots are the scarce part. The game has 2,500 sprites for everything: units, effects, doodads and dots. So the real limit depends on what happens in
the game, and StarDraft cannot know it before.

- **Each drawing has a number of pixels**, and the map maker controls it: the outline (Off, Thin, Strong), the dark pixels of an icon (on, off), the
  font and the size. The number shows at once in the preview.
- **The map has one number: "Pixels for drawings"** (default 1,200). It is the size of the pool. The other sprites stay free for the game.
- **The block shows the use**: its own pixels, and those of the player who sees the most drawings at once. Above the limit there is a warning, not an error.
  (Built: drawings with the same name count once, the largest. All others count as shown together.)
- **A drawing that does not fit** shows as much as there is room for: first the outline is left out, then the last letters.
- **"Show drawing errors in the game"**, off by default, is for tests. When a drawing gets fewer dots than it needs, or the game has no sprite left
  when the pool is made, the player who should see the drawing gets a red line (built with `printAt`: `eprintf` on one computer loses the other player, C16):
  `Drawing "Score": 312 pixels needed, 120 free`. Without the option nothing shows.
- Hide gives the dots back at once. Two drawings that never show together use the same dots.
- Parts on the map outside the player's view give their dots back too (built, TRG-333). Only this computer's use of the dots changes, so the game stays
  the same on all computers: 36 signs on one map, 2,400 frames in the game test tool.
- Tried, 2027-01-02: shapes of more than one pixel in place of some dots. In SD, a text needs 43 % fewer and the Heal icon 37 in place of 300, but
  no shape that could be compared looks the same in HD.
- Found, 2027-01-02: when the game has no free sprite left, players can lose each other: 2,338 dots and a few more units are enough. The sprite
  and image lists of euddraft's `unlimiter`, given to the game after the dots are made, prevent it in Remastered (2,231 dots and 720 marines).
  From the map start the plugin stops a map with drawings. Units made after it have no sprite that a map can read.
- Built, 2027-01-02 (TRG-381): those lists also hold pixels that never move. A trigger cannot find such a pixel again, so only the elements that never
  change use them. Found in Remastered, two players: 11,000 on the map and F5 are fine, also 13,300; 13,700 stop the game. In one view 4,000 are fine, and
  with 5,000 F5 stops the game. The pixel must be taken from its unit in the frame that makes it: air units push each other away by a pixel in the next one.
- The sprite address of a unit with an extra sprite reads as 0 or as another address, and not the same on two computers. Following it stops the game.
- Ruled out for more pixels: to move an extra sprite (no write reaches it); pixels that end by themselves (no script); larger shapes, which differ in HD; images of their own (the array reads as 0).
- Built, 2027-01-02: a shadow in place of an outline. Counted with the game's fonts for one line of 45 letters, with a thin outline and with a shadow:
  size 8: 959 and 599, 10: 1,344 and 945, 12: 1,408 and 889, 14: 2,053 and 1,414, 16: 2,114 and 1,369. So the same pixels show 1.4 to 1.6 times the text.
- Built, 2027-01-02 (TRG-383): two pixels from one sprite. Three animations of the game's scripts in three frames in a row (84, 140 and 25 on the scripts 358 and 361, by the
  orders 185, 186 and 181) add a second image, give both the frame of a pixel and move one down. 3,600 pixels in filled boxes take 1,800 sprites. A text with a shadow
  gets about 1.4 times as many pixels. What a view can show does not change: F5 counts images, and each pixel is one. Found on the way: the unit
  must look one step to the right (straight ahead, white is darker, and with no fixed aim some pixels are 4 to the side); in every 150th frame, from 8, the game leaves orders out, and a script that
  does not get its next order then goes on and can stop the game. Of 2,000 pairs side by side, none is out of place.
- Not built: sprites that stay with a unit, for 500 to 1,000 pixels more. Each takes a unit of the map's limit and can only move on all computers at once, and
  a view shows no more than the 4,000 that the pairs already reach.
- Found, not built: large panels from one sprite (E51): 96 x 128 and 192 x 192, dark and see-through, behind the texts.
- Not built: fewer than 100 free sprites after the 2,400. It can give 3 % at most, and a melee map's units and minerals (122 on Binary Burghs) need more than that.

Pictures from files (Assets > Pictures) keep today's way. They take dots from the same limit.

## 3. Packed data

Measured with the game's files, 2027-01-01.

| Data | Packed | Today, at least 8 bytes for a dot |
|---|---|---|
| The 6 example icons, 4 levels (none, dark, half, full) | 68 to 180 bytes each, 769 together | 3,800 to 9,500 bytes each |
| An icon of the game, mean of all 390 | 146 bytes | |
| All 390 icons | 57 KB | |
| Font 8, 94 characters | 501 bytes | 7.4 KB without the outline |
| Font 10 | 577 bytes | 11.8 KB |
| Font 16 | 1,047 bytes | 32.7 KB |

- Icons: run lengths (Elias gamma) and a level. Letters: 1 bit for each pixel and a byte for the width.
- The map gets only the icons and the letters that it uses. A text with a variable adds the digits.
- 24 icons and fonts 8 and 10 are about 5 KB. The code that unpacks them is extra and is not measured yet.

## 4. Icons

- A fixed list of built-in icons, read from the user's own game files. StarDraft ships none of them. The first six: Heal, Irradiate, Melee attack,
  Nuclear Strike, Stim Packs, Psionic Storm. Then about 20 more that are mostly lines, such as Move, Stop, Attack, Patrol, Hold Position, Cloak, Lockdown.
- The dots decide which icons are good. The mean icon has 576 lit pixels, and the example icons have 300 to 715.
- Size: 1x, and 2x for a small number of icons (four times the dots). Effects: Flash, Spin, Grow, Shrink.
- Outline: Off, Thin, Strong. Strong puts the shadow two times.

| Icon | Pixels | With a thin outline | With a strong outline | Only the bright pixels |
|---|---|---|---|---|
| Heal | 300 | 494 | 688 | 208 |
| Nuclear Strike | 336 | 446 | 556 | 274 |
| Stim Packs | 313 | 395 | 477 | 136 |
| Psionic Storm | 451 | 672 | 893 | 248 |
| Melee attack | 667 | 928 | 1,189 | 305 |
| Irradiate | 715 | 908 | 1,101 | 584 |

Built as the part "Icon" of a drawing. The blocks "Show a drawing on the screen", "Show a drawing on the map" and "Hide a drawing" show it.

## 5. Text

Built as the part "Text" of a drawing. Section 7 has the fonts, colors, effects and costs.

## 6. Menus

Built as a part of a drawing, the button, so a menu is a drawing and works on the map and on the screen. Differences from the plan below:
the frame is one line, or only brackets (the fewest pixels: about 55 for 96 x 18, a whole frame has 226); the button under the mouse changes
the color of its frame, so no other frame moves to it; a button that cannot be clicked is dark blue, because half see-through gray is almost
invisible on dark ground. There is no hover event. Yellow letters would need a unit for each pixel.

A menu is a list of buttons. Each player has their own: which menu is open, which button is under the mouse, and which buttons are gray.

- **Button**: a text or an icon, or both; a condition that makes it gray; actions that run on a click, as in text menus today.
- **On the map**: the buttons are at places of a menu area. Frames and texts that never change can be terrain, which costs no dots. Only the highlight and the
  changing texts use dots.
- **On the screen**: all parts are dots, so the menu must be small.
- **Hover**: each computer compares its mouse (`0x6CDDC4`, `0x6CDDC8`) with the boxes of the buttons. One frame of dots moves to the button under the mouse.
  This is local: no other computer needs it.
- **Click**: the click goes to all computers in the way that text menus and command cards already use (M4). The actions then run on all computers in the
  same frame, for that player.
- **Hover event** for the map maker ("when a player points at a button"): it must go to all computers too, so it comes a moment later. It is sent only
  when the button changes.
- A click also goes to the game: it can select a unit or give an order under the button (M6, open). In a menu area with no units this does no harm.

| Menu | Dots, estimated |
|---|---|
| Area on the map, 8 buttons drawn in the terrain, one highlight of 72 x 22 | 184 |
| Screen, 4 buttons with text in font 10, strong outline, one highlight | 184 + 4 x 180 to 470 |
| The same without an outline | 184 + 4 x 50 to 130 |

## 7. Text: what the tests showed

- One map pixel is image 953, frame 209. In white, green, blue and as a shadow it is a sprite with no unit, and it shows on any
  terrain, without the black edge of Pixelated pictures.
- The letters come from the game's own files, `SD\font\font8.fnt` to `font16.fnt`. StarDraft reads them there and ships none of them.
  A pixel's value 7 is the shadow at the lower right.
- Spacing of the game (font 8, compared pixel by pixel with its SD text: all equal): a letter's width, then 1 px; a space is 4 px.
  The game has no kerning.
- Type, slide, dissolve and wave run smoothly together: 1,941 dots, 197 moves in each frame of 2 game frames.

| Color | How | On normal terrain | Cost for a pixel |
|---|---|---|---|
| White | draw function 17 | yes | 1 sprite |
| Gray | white with a shadow over it | yes | 2 sprites |
| Green | draw function 13 | yes | 1 sprite |
| Blue | draw function 16 (dark, weak on dark ground) | yes | 1 sprite |
| Yellow, red, black | a unit that holds the color (Unit looks) | yes | 1 sprite and 1 unit |
| Purple, pink, teal | rectangles, as in Pixelated | only on null tiles | many sprites |
| A player's color | image 954, frame 213 | no: nearly black in SD, wrong in HD | - |

### What a text costs

| Font | Dots for a letter (mean of A to Z, a to z, 0 to 9) | With its shadow | "Boss incoming!", with shadow |
|---|---|---|---|
| 8 | 11 | 20 | 223 |
| 10 | 18 | 29 | 304 |
| 12 | 29 | no shadow | 313 |
| 14 | 49 | no shadow | 494 |
| 16 | 51 | no shadow | 558 |

Fonts 12 to 16 have smooth edges in place of the shadow. Their gray pixels take two sprites, so they cost more than the table says, or the
edges are left out. All labels, pictures and effects share the 2,400 dots. In font 10 that is about 8 labels like "Boss incoming!" with a
shadow, or 13 without; in font 8 about 10, or 19 without. The page shows the dots of each label.

| Control | Values | Default |
|---|---|---|
| Text | one or two lines, with the color buttons of the other text fields | |
| Font | 8, 10, 12, 14, 16 | 10 |
| Shadow | on, off | on |
| Letter spacing | Game, Kerned, Wide | Kerned |
| Start effect | None, Type, Slide in, Dissolve, Drop | Type |
| While it shows | Still, Wave, Shake, Blink | Still |
| End effect | None, Type back, Slide out, Dissolve, Fall | Dissolve |
| Speed, Show for | | |

The color list shows only the colors that the table above has. Yellow, red and black show their units next to the dots. Other color
codes become the nearest color. "Slide in" has a direction, which shows only when it is selected.

**Kerned**: the game's spacing, then a pair moves 1 or 2 px closer when all rows of the two letters keep 1 px of room between their
pixels ("AV", "To", "Ye", "1:"). It is computed from the letters, so all fonts have it and there is no table of pairs. Digits never
move, so a number does not jump.

**Transitions** are moves of dots. A dot cannot change its color, so a text that changes color has the dots of both colors. There is
no true fade; Dissolve takes its place.

**Two texts**: "Change to" morphs a label into another one. The dots of one color are all the same, so each goes to the nearest free pixel
of the new text. Only the longer text costs dots.

### Numbers in a text

`{Wave}` in the text is a number from a variable, as in the other texts. The map has a table with the pixels of the 10 digits.
Each place of the number has the dots of the largest digit, and when the value changes the dots of the places that differ go to the new digit's
pixels. Spare dots hide. The label says how many places the number can have (1 to 6).

## 8. Limits

- About 2,400 dots for all drawings, pictures and effects together, on a map with few units. 2,266 is the most that has worked in a test.
- The fog of war hides dots, also those on the screen. A map with a screen drawing needs vision of the map for its players.
- After the map starts, the dots need up to 5 seconds before a drawing can show.
- Units that fly are above the dots.
- Latin letters, digits and signs only.

## 9. Steps

1. (done) **The drawing part**: the pool, its budget and the error option, packed shapes, the two places and the audience. Made with one icon and one text.
2. (done) **Icons**: the list, the blocks, the preview, the dot count.
3. **Text**: fonts, colors, spacing and values (done); then effects.
4. (done) **Menus on the map and on the screen**: buttons, hover, clicks, hotkeys, dim buttons.
5. A hover event, and frames that are part of the terrain.
6. Later: the right side of the screen, yellow, red and black text, more icons.

## 10. To check in the game

| Check | State |
|---|---|
| The same drawing at the same screen point of two players with different views, 10 minutes, no desync | passed 2027-01-01 in Remastered: 1,718 dots, units that fight; both games equal at each of 11 checks. The control (a unit moved on one computer) lost the players after 7 frames |
| A drawing that only one player sees | passed 2027-01-01 in the game test tool, 2,500 frames; open in Remastered |
| Different icons and texts for two players, each from the pool of their own computer, unpacked in the game | passed 2027-01-01 in Remastered with the blocks: 10 minutes (14,786 frames), other icons, names and scores for each player, 60 frames a second, no desync |
| The same with drawings from Definitions: other parts and values for each player, and a label that follows a moving location | passed 2027-01-01 in Remastered: 10 minutes (14,787 frames), 60 frames a second, no desync |
| A screen drawing while the player scrolls with the mouse at the edge, and after a click on the minimap | open (the test moved the view with triggers) |
| The pool and the unpacking: time in each frame with 2,000 dots | open |
| Hover, clicks and hotkeys on a menu with a submenu, two players | passed 2027-01-01 in Remastered: 10 minutes (13,900 frames), 11 rounds of clicks and keys, each counted once on both computers, 60 frames a second |
| Fog over a screen drawing | seen 2027-01-01 in Remastered: the pixels over tiles that the player has not explored are missing, and those near them are dark. To find: a way to keep a screen drawing above the fog |
| Show drawing errors: a message that only one player gets | passed 2027-01-01 in the game test tool (300 frames, equal); open in Remastered |
| Blue letters on dark terrain | hard to read (2027-01-01, Jungle dirt, thin outline): other blues to try |
