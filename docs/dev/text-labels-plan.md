# Plan: text labels on the map

Status: design, 2027-01-01. Tried in Remastered with hand-made dots (E33 to E35 in [in-game-checks.md](in-game-checks.md)). No editor code yet.

A label is a short text that stands on the map in the letters of StarCraft 1.16.1, in HD and in SD, with a start effect, a movement
while it shows, and an end effect. It is made as the pictures are ([assets.md](../spec/assets.md), "Pictures"): each pixel of a letter is a dot.

## 1. What the tests showed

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

## 2. What a label costs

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

## 3. The tool

A label is an entry of Assets > Pictures: "New text label" is beside "Add pictures...". It uses the same list, preview, dot count,
Build and blocks as a picture. "Show a picture" and "Hide a picture" work for it at once. No new page.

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

## 4. Numbers in a label

`{Wave}` in the text is a number from a variable, as in the other texts. The map has a table with the pixels of the 10 digits.
Each place of the number has the dots of the largest digit, and when the value changes the dots of the places that differ go to the new digit's
pixels. Spare dots hide. The label says how many places the number can have (1 to 6).

## 5. Limits

- All players see a label, at a place on the map. It does not follow the screen. For text at a fixed place on the
  screen there is "Show text with an effect".
- The fog of war hides it, as it hides other sprites.
- After the map starts, the dots need up to 5 seconds before a label can show.
- Latin letters, digits and signs only (the fonts have no others).

## 6. Steps

1. Reader for `.fnt`, layout with kerning, labels without effects, white, gray, green and blue. Shown with "Show a picture".
2. Start and end effects, movements, the preview.
3. Numbers from variables, and "Change to".
4. Yellow, red and black with units, after Unit looks is on master. The units must not count in "units owned", block, or be selected.

## 7. To check in the game

- A label over units, buildings and Scanner Sweep.
- Yellow, red and black: how many units at once, and whether they stay out of the players' conditions.
- 2,400 dots in labels that all move, with a normal game around them.
- Later: a label that stays at one place on the screen. Each player's screen is at another place, so the sprite's position would
  differ between the computers. That needs a game with two players to see if it desyncs.
