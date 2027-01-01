# Plan: Elements

Status, 2027-01-01: agreed, in work. An element has only its look: what it does is in the triggers (section 5). It replaces the way to define drawings, pictures and effects before they go to users in 1.0.

## 1. The idea

An **element** is something that the map shows with the game's sprites: a text, an icon, a menu, a picture or an effect. The user defines elements on
their own tab, **Elements**, and sees there what each one costs. Triggers only show and hide them: where, for which players and when.

| Question | Answered in |
|---|---|
| What does it look like, and how many sprites does it reserve? | Elements |
| Where is it, who sees it, and when? | the triggers |
| What does a click do, can a button be clicked, what does a label say now? | the triggers |

## 2. Why: today there are three separate systems

| | Drawings | Pictures | Effects |
|---|---|---|---|
| Defined in | Triggers > Definitions | Assets > Pictures | Assets > Effects |
| Limit | "Pixels for drawings", 1,200, on the Project page | 2,400 dots | no limit of its own |
| Blocks | 3 | 2 | 4 |
| For one player | yes | no | no |
| On the screen | yes | no | no |

All three take their sprites at map start, from the same 2,500 that units, shots and explosions use. But no page shows all three together, and
the warnings are in three places.

The sharing between drawings is a guess today: the program reads the triggers to find drawings that never show together (TRG-338). One
more trigger can change the result, and the user does not see why.

## 3. Elements and slots

- **Each element is in a slot.** A slot is a reserved number of sprites. It shows one element at a time for each player.
- **A new element has its own slot**, which the page does not show. So a user with two texts and a picture never meets the word.
- **Elements that replace each other share a slot**: drag one on another in the list, or select the slot on its page. Showing one hides the other
  for that player. So a menu and its submenus need no Hide block, and they cannot show together by mistake.
- **The size of a slot is computed**: of each color, the most that one of its elements needs. The user never types a number.
- **The sum of the slots is exact.** It depends on the elements only, not on the triggers. This replaces TRG-338 and the setting "Pixels for
  drawings" (TRG-333).

One pixel is one sprite. A frame of an effect's layer is also one sprite, whatever its size.

### What can share a slot

| Kind | Its sprites | Shares a slot |
|---|---|---|
| Text, icon, menu | white, green, blue and shadow pixels, which can move to any drawing | yes |
| Picture | dots with their own image and color, made for this picture | no (to check: E1) |
| Effect | one sprite for each frame of each layer | no (to check: E1) |

The page does not offer a shared slot to pictures and effects until E1 passes.

## 4. The tab

- **Left: the list.** New element (Text, Icon, Menu, Picture, Effect) is at the top. Each row has its kind and its sprites. A shared slot is a row with its
  elements under it. Only the slot's number counts.
- **Top: the sprite bar**, the same for all elements. One segment for each slot, and one for what is on the map (units, sprites). At its right is
  what is left for the game. The color of that text is amber from half of the 2,500 on, and red when nothing is left. A click on a segment selects it.
- **Middle: the stage**, with the map's own terrain. Parts are selected and dragged there. Below it are the parts. There are no conditions and actions on this tab.
- **Right**: the pixels of each color, the slot, and the triggers that show the element.
- Pictures and effects keep the pages that they have now, inside this tab.

Text, Icon and Menu are one kind inside: a drawing that starts with one part. A text can get an icon later with Add part. The name only selects what the
new element starts with.

The warning is here and in the build's problems, and no longer on each drawing.

## 5. The blocks

| Block | Replaces |
|---|---|
| Show {element} on the screen at {x}, {y} for {players} | Show a drawing on the screen |
| Show {element} at {location} for {players} | Show a drawing on the map, Show a picture, Show an effect, Show an effect in a direction |
| Hide {element} for {players} | Hide a drawing, Hide a picture, Hide an effect |
| Move {element} to {location} | Move an effect |

| {button} is clicked (condition) | the list "When clicked" of a button |
| Turn {button} on or off for {players} | the list "Can be clicked when" of a button |
| Set the text of {label} to {text} for {players} | nothing: before, only a variable in the text could do it |

- **A click is a condition**, as a key is: "{button} is clicked" is true for one trigger cycle, for the player who clicked, as the current player. Its
  trigger can have more conditions, and two triggers can use the same button.
- A button has a name, which the triggers use. Its page has "New trigger" for a button that no trigger uses, and a list of those that do.
- A button that is off is dark blue. It is on when the map starts.
- "Set the text" needs no variable. A label that a trigger sets, or that has a text variable, has a longest text, so that its slot is large enough.
- The block has only the values that its element can use: an animated picture has "in a loop" or "once", an effect has a direction.
- A picture and an effect have no player value, and the screen block does not list them, until E2 passes.
- **Add triggers** on the element's page makes the triggers to start with: one that shows it at map start, and one for each button, ready for the actions. Then the button lists the triggers that use the element.
- "Hide {element}" on any element of a slot frees it. A block for the slot itself is not needed.

## 6. What goes where

| | Now | Then |
|---|---|---|
| Drawings | Triggers > Definitions | Elements |
| Pictures, effects | Assets | Elements |
| Text menus, command cards | Triggers > Definitions | Elements, last: they cost no sprites, but a player sees and clicks them |
| Variables, own blocks | Triggers > Definitions | stay |
| Sounds, music, files | Assets | stay |

The files do not change much: elements stay in the trigger set, as effects do today (TRG-268), and the tree of the Triggers tab does not show them. A drawing
gets one new field, its slot. Old drafts need no migration.

## 7. Steps

Each step is a change that works on its own.

1. **The behavior in triggers**: the condition and the two actions above. The lists of a button go away.
2. **The tab**: the list with drawings, pictures and effects, and the sprite bar. Their pages move as they are.
3. **Slots**: the field, drag in the list, the exact size, one element at a time in the game. The guess and the project setting go away.
4. **The other blocks** of section 5.
5. **The page of a drawing**: the large stage on the map's terrain, New element with its five kinds.
6. **Copies**: one element at several places, such as a name above each player's hero. The slot reserves its size times the copies.
7. **Text menus and command cards** move to the tab.
8. Help, the 7 languages, a tutorial project, and the long tests in Remastered.

Steps 1 to 5 and 8 are the smallest set for 1.0.

## 8. To check in the game

| Check | Decides |
|---|---|
| E1: a sprite gets another image and frame while the game runs, in SD and HD | pictures and effects can share a slot |
| E2: a picture with its colors at different places for two players, 10 minutes, no desync | pictures for one player and on the screen |
| E3: a slot changes its element on one computer only, 10 minutes, no desync | step 3 |
| E4: how many sprites a large battle needs | where the bar turns amber |

## 9. Decided, and why

- **"Slot", not "buffer" or "area"**: a buffer is a programmer's word, and an area sounds like a location.
- **The size is computed, not typed**: a typed size is too small or wastes sprites.
- **The place is in the trigger, not in the element**: the same element can be on the screen in one trigger and above a unit in another.
- **An element can also have a place on the map** (added later, TRG-346 to TRG-352): a menu is easier to make where it shows. The map's Elements mode sets it. Such an element needs no trigger to show, and one block shows it at its place. The other blocks still take a place of their own.
- **One number, sprites**: pixels, dots and frames of effects are the same thing to the game.
