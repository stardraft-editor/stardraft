# The game's screens: .ui.json

The format of the dialogs of StarCraft: Remastered, as its files show it. The code is `include/stardraft/ui_screen.h`; the
test is `ui_screen_test`. Checked on all 1,920 files of the game (128 screens, 21,015 controls) and, for the types and
flags, against the 79 dialogs that 1.16.1 has under the same names. A guess is marked **guess**.

## Files

- `SD\rez\<name>.ui.json` and `locales\<language>\Assets\rez\<name>.ui.json` (14 languages): 128 screens in each. All 15
  copies of a screen are the same bytes. The game has no `rez\<name>.ui.json`; the mods that we looked at put their file there.
- `rez\UISchema.json` (also in those folders) is the game's own list of the types and flags. It does not have `RC_FLC_HD`,
  which the screens use.
- `rez\RC3.json`: the texts. `rez\flc.json`: the places of the HD animations.
- UTF-8 with a byte order mark (one screen has none), CRLF, 2 spaces for each level.

## Values

A screen: `type` (always `DIALOG`), `name`, `rect`, `style` (a list of flags), `children`. The name is not unique.

A control has six values, always all of them: `type`, `content`, `id`, `rect`, `flags` (a list or `null`), `children` (a list or
`null`). Only `FLCBTN` has children, and they have none.

- `id`: the game's code finds a control by it. Labels that no code uses have -1, more than once in a screen. No other ID is there twice.
  The parts of an `FLCBTN` have 0, and no other control has it (90 parts, in 14 buttons of 6 screens; the other 103 buttons have none). -2 is always a default button and -3 always a button (31 and 27 screens); that the code looks for them is a **guess**. The IDs below them are texts and pictures.
- The game can crash when a control of its own file with an ID above 0 is not there (tried on the main menu, IDs 9 and 16: game-mods.md, "Open questions"). A hidden one is fine. Not every control is needed: released mods leave out 5, 10 and 11 of `gluCmpgn` and 6 of `gluGameMode`.
- `rect`: `[x, y, width, height]`, whole numbers. A control's place is from the dialog's corner, a part's is from its button's.
  **`TEXTBOX` and `HOTBOX` have `[left, top, right, bottom]`**, although the schema says a size: 1.16.1's dialog has these four
  numbers, and only so do they fit in the buttons. An `FLC` has 0 for its size.
- `content`: a key of `RC3.json` (`gluMain-3`), a file (`RECT`, `FLC`, `WEBBROWSER`), or empty.

## Types

| Type | What it is | 1.16.1 type |
| --- | --- | --- |
| `DEFPUSHBUTTON`, `PUSHBUTTON` | button | 1, 2 |
| `RADIOBUTTON`, `CHECKBOX` | | 3, 4 |
| `RECT` | picture, or an area that the code fills | 5 |
| `SCROLLBAR` | slider | 6 |
| `EDITTEXT` | text box | 8 |
| `LTEXT`, `CTEXT`, `RTEXT` | text: left, centered, right | 9, 10, 11 |
| `LISTBOX`, `COMBOBOX` | | 12, 13 |
| `FLCBTN` | button of the menus, plain or with animations | 14 |
| `TEXTBOX`, `HOTBOX`, `FLC` | parts of an `FLCBTN`: the text's area, the area that takes clicks, an animation | in the button |
| `WEBBROWSER` | a page of `webui\` | none |

## Flags

The bit is the one of 1.16.1's dialogs that the same controls have (nearly always; the files are not the same version).

| Flag | Meaning | Bit |
| --- | --- | --- |
| `WS_VISIBLE` | visible when the screen opens; the code shows others | 0x8 |
| `WS_TABSTOP` | takes input | 0x10 |
| `WS_HOTKEY` | the first letter of the text is the key, and is not shown | 0x200 |
| `WS_HOTVKEY` | the first byte is a key's number (the menu button: F10) | 0x100 |
| `CTRL_ENTER`, `CTRL_ESCAPE` | the button for Enter, for Esc | 0x80000, 0x40 |
| `CTRL_TRANSLUCENT` | the picture has transparent parts | 0x40000 |
| `WS_EX_TRANSPARENT` | button without a frame (**guess**) | 0x2000 |
| `RC_SMALLTEXT`, `RC_BIGTEXT`, `RC_BIGGERTEXT` | font size | 0x400, 0x800, 0x4000 |
| `RC_NO_TEXTKERN` | | 0x10000 |
| `FB_HTEXTCENTER`, `FB_VTEXTCENTER`, `FB_VTEXTBOTTOM` | place of a button's text | 0x200000, 0x2000000, 0x4000000 |
| `FB_HTEXTLEFT`, `FB_HTEXTRIGHT`, `FB_VTEXTTOP` | the same | too few to tell |
| `RC_ANCHOR_TOPRIGHT`, `RC_ANCHOR_CENTER` | which point of an HD picture is at that point of `rect` | none |
| `RC_POPUP_BACKGROUND` | an empty `RECT` of the full screen behind a popup | none |
| `FLC_LOOP`, `FLC_FADEIN`, `FLC_FADED`, `FLC_MOUSEOVER` | the animation repeats, fades in, is faded, shows under the mouse (**guess**, from the names) | not checked |
| `RC_FLC_HD` | the animation is the one for HD | none |
| `WS_CHILD`, `WS_GROUP`, `WS_BORDER` | nothing in 1.16.1's dialogs matches them | none |

## Coordinates

- A screen has 640 x 480 units. Popups and panels have their own `rect` in it.
- A picture has 1 pixel to a unit in `SD\`, 2 in `HD2\`, 4 in the folder with no prefix. Some `SD\` files are larger than that.
- A menu background is 640 x 480 in SD and 853 x 480 units in HD: the 4:3 screen is in the middle of a wide one.
- An HD side panel is wider than its `rect`: the rest goes off the 4:3 screen. The left ones have `RC_ANCHOR_TOPRIGHT`, so they
  go to the left; the right ones have no anchor and go to the right.
- Later controls are on top: of 213 controls that lie in a picture, 206 come after it in the file. (The place in the file as the
  order of drawing is a **guess** from this.)

## Pictures

- `RECT`: `content` ends in `.pcx` or `.dds`, and the file is a `.dds` in both cases, in `SD\`, `HD2\` and with no prefix (some have
  no SD file). Carbot's are in `Carbot\` and `HD2\Carbot\`.
- `FLC`: `.webm`. A button has its animations twice, without and with `RC_FLC_HD`. `rez\flc.json` gives `[x, y, width, height]` for
  each HD one, by its name; the size is that of the file / 4, so the unit is the screen's. That `x, y` are from the button's corner,
  and that they replace the control's own `rect`, is a **guess**.
  Their transparent parts are in a second video stream (the BlockAdditions of the .webm).
- A menu's background is not in the file (except for the campaign screens): the code takes `glue\pal<xx>\backgnd.dds`. The names
  show `palmm` for the main menu, `palnl` for most menus, `palrt`, `palrz`, `palrp` for the briefing rooms (**guess**). The same
  folder has `tfont.pcx` (text colors) and `dlg.dds.grp` (the art of the controls).
- The popups of 360 x 200 have their plate as a picture whose frames fit the controls: `palnl\popopup.dds` one button (`gluPOk`), `pdpopup.dds` two
  (`gluPOkCancel`), `pepopup.dds` two and a text box (`gluPEdit`), and `palmm\retail_ex.dds` the two titles of `gluGameMode`.
- `dlg.dds.grp` has 148 pictures. By their look: 0 to 2 the button, 6 to 10 the radio button, 11 to 15 the checkbox, 16 to 27 the
  arrows, then frames of boxes and lists. Which state is which, and how a wide button is put together, is open.
- In a match: `game\consoles\<race>\` has the console, `dlg.dds.grp` and `cmdbtns.dds.grp` (the frames of the command buttons). The
  menus of a match have the 9 pictures of `dlgs\tile.dds.grp` as their window (**guess**).
- Fonts: SD has `SD\font\font8.fnt` to `font50.fnt`; HD has `.ttf` files in `font\`. Which font a size flag gives is open.

- The HD console of a match is three pictures: the left one starts at x = -106.5, the right one ends at 746.5, the middle one starts near 135, and all end at 480.

## Texts

`RC3.json` is a list of `{"id", "Key", "Value"}`. The values have their escapes twice, as in `stat_txt.json`: `\\n`, `\\u0004`. The
control characters are colors. The first letter of a text with `WS_HOTKEY` is the key: `s\\u0004S\\u0001tart` shows "Start" and
takes S; `\\u001B` is Esc. A mod's file can have only the keys that it changes. `<<PLACEHOLDER>>` is a text that the code sets.

## What a mod's file can do

Mods with `rez\*.ui.json` of their own move and resize controls (also to a place left of the screen's edge), exchange the pictures and
animations of the campaign buttons, hide a control (no `WS_VISIBLE`, or a size of 0), leave a control out, add a picture of their
own, a text or a button, and change the size and place of texts. The briefing rooms get two controls for a plugin that lets the player
select a difficulty: an `LTEXT` with the ID -701 and a `COMBOBOX` with -700. A new control does nothing without a plugin,
unless it has an ID that the game's code knows for that screen.

## What the reader takes

Strict JSON, 4 MB, 64 levels. `type` and `rect` are needed; the others can be missing. A place or an ID is a whole number from -32768 to
32767 (the range of 1.16.1's dialogs; Remastered's own limit is not known).
