# StarDraft design patterns

PRINCIPLES.md tells what StarDraft must do. This document tells how: one pattern for each job that comes back in many
places. When two places do the same job, they look the same and work the same. Then a user who learns one place knows
the others.

**The rule.** Before you add a control, a menu, a setting or a gesture, find its job in this document and use that
pattern. If the job is not here, add the pattern here first, then build it. A one-off (a place that does a job in a
different way) needs a reason in "Known one-offs" below. "It was faster to build" is not a reason.

**Reuse the code too.** A pattern has one implementation in the kit or in a shared helper. Do not copy it into a view.
If the helper does not do what you need, change the helper, so that all places get the change.

## Lists

A list of things to pick (units, doodads, sprites, terrains, tiles, custom terrain, locations, layers, entries).

- **The top row:** the search box, then the Sort button (an icon button, if the list has more than one order), then the
  View button (if the list has more than one view). All lists put them in this order, at the same sizes
  (core/layout.inc, the search row).
- **The View menu:** List or Grid, then Normal, Large, Extra large, then the list's own items. The right-click menu of
  the list has the same View items at its end.
- **The Sort menu:** the orders as "Name: A to Z", "Name: Z to A", "Number: low to high", "Date: newest first". One
  command id for each order.
- **The state of a list** (its view, its order, its closed headings) belongs to its panel. A second panel of the same
  list keeps its own state.
- **Search:** each list that can have more items than the page shows has a search box at its top. The box finds a name,
  a number and a group's name, closed headings show their items while a text is in it, and the x or an empty box shows
  the full list. A short list of the user's own things gets its box when it grows (the AI scripts: more than 8).
- **Headings:** a chevron, the name and a line to the right edge (painted in a view: kitpaint::drawListHeading). A click
  closes or opens the heading. When the heading is an entry of its own (a campaign of a mod), a click selects it and a
  click on the chevron closes or opens it; Left and Right do the same with the keyboard.
- **A row's look** is kitpaint::drawListRow and rowText, in each list and tree (the Triggers trees too): the selected fill, a
  bar at its left and the accent's text.
- **Selection:** a click selects one item, Shift+click selects a range, Ctrl+click adds or removes one item.
- **An empty list** shows "None", also when the search finds nothing. No count beside it ("0 files"). While the list is
  read it shows "Loading…".
- **Add under a list:** one add row, "Add effect" (kitpaint::drawAddRowFace: a quiet outline with a plus, at most 320
  wide). It adds one item, or opens the list of the kinds that it can add. Not a push button. Two or more ways that
  differ (New map, Add map…) are buttons in one line.
- **What can be done with an item** is in three places with the same names: the row's icon buttons under the mouse, the
  right-click menu, and the keys (Del, Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+D, Alt+Up and Alt+Down). The menu has all of them.
- **A grid of pictures** (icons, wireframes, art, cursors): each cell is kitpaint::drawPictureCell, a dark box with the
  accent's edge when it is selected. A large preview of the same picture has the same box.
- **A search or filter box** is SearchBox (core/views_search.inc): the magnifier, the text and the cross that clears it.
- **A mark at the right end of a row** is a dot: green for a changed item, gray for a change that comes from another
  item, yellow or red for a problem. The page of the item says in words what it is.

## Where a setting goes

Use the first line of this table that agrees with the setting.

| The setting | Its place |
|---|---|
| It changes what the map shows, not the map | View menu |
| It is a value of the tool in use, and the user changes it while working (size, density, shape, symmetry) | Tool strip |
| It is a value of the tools that the user changes seldom (Detailed tiles) | Tool strip, under More (a fold at its end) |
| It is a rule for one kind of object (units, doodads, sprites, locations) | Options > that kind |
| It is a rule for all kinds of objects | Options, under the kinds |
| It is a preference that the user sets once (folders, limits, updates, language) | Program options |
| It is part of the map or the project | Map properties, or the project's page |

- A setting is in one place only. A menu item and a check box in Program options for the same setting is a defect.
- The default value gives the old behavior (PRINCIPLES.md, "Do not change what users know").

## Modifier keys

A modifier key has one meaning for each kind of surface. There are two kinds:

- **A list or grid of items:** rows or cells that are things to pick (the palettes, the Custom list, the Layer list,
  the Data lists). A click selects an item.
- **An area selection:** a surface where the user selects an area of cells, with a box, a lasso or a wand (the map's
  Select, Lasso, Magic wand and Edges, and the Tiles grid).

| Key | A list or grid of items | An area selection |
|---|---|---|
| Click | Select one item | Select the area (a drag), or the cell |
| Shift | Shift+click: select a range | Shift+drag: add an area |
| Ctrl | Ctrl+click: add or remove one item | Ctrl+drag: take an area out |
| Alt | Alt+click: the item's alternate action (terrains, tiles, custom terrain: in or out of the mask) | - |

On the map, outside the area selection tools:

| Key | Meaning |
|---|---|
| Ctrl+click | Terrain: pick the terrain or the tile under the mouse (the eyedropper). Other modes: add or remove one object |
| Alt+click | The pipette (the modes other than Terrain) |
| Alt+wheel | The brush size |

- **Ctrl+click is the eyedropper in Terrain**, as in SCMDraft: the mappers know it. It is a known difference from
  Ctrl+click in the other modes, and it stays (the user, 2026-11-07).
- **Alt+click on an item** does its alternate action. Each list that has one names it in the item's tooltip and has
  the same action in the item's right-click menu.
- A tool can give a modifier key a second meaning only while it is the tool in use, and its tooltip and the status
  bar say so.

## Menus and pickers

- **A popup menu** is a MenuModel, shown with sdlPopupMenu. Then it has access keys, check marks, gray items and
  "Report feedback on…" at its end. A core view opens it with shellMenu (at the mouse) or shellMenuAt. Do not use
  shellContextMenu or kit::Menu::popup for new menus.
- **A new page, panel or dialog** gets its names for Report feedback from the labels it paints. A view without labels (a
  list, a canvas) has a `feedbackName`. Add its snapshot case to `tools/feedback_names.py` and run it: no point can be
  without the menu item.
- **A choice of a few values** that the user sees all the time is a dropdown or a segmented control, not a menu.
- **A typed value** (a number, a size, a percent) is a kit text field in its place, with its range and its unit
  beside it. It refuses values out of range. Where there is no place for it, the number form asks for it
  (shellAskNumbers: a row for each number, its range, OK refuses a value out of it). Do not ask for a number in a text
  prompt.
- **A name** (rename, a new name) uses shellPromptText. The same text is the title of the prompt and of its error box.
- **A pick from game data** (a unit, a sound, a string) uses runListPick or a value pop-out (PRINCIPLES.md, "Edit
  values in pop-outs").
- **A list of units, players, locations, switches or .dat entries** looks the same wherever it opens. Do not build its
  rows by hand: `unitRows` (the open map's units, in the Units palette's sections, each with its picture), `playerRow`
  and `playerOrGroupRow` (the player's color, "Player 12 (neutral)"), `playerDropdownItems` for a kit::Dropdown,
  `entryItems` (a .dat's entries), and `numberedLabel` for a number before a name ("0 • Terran Marine")
  (core/views_data_requirements_paint.inc). A row's `kind` makes the search say what it searches ("Search units").
  Groups and None come first, then the entries.

## Buttons and icons

- **A symbol is an icon, never a font.** Each symbol (an arrow, a chevron, a check, a button's picture) comes from
  the UiIcon atlas (tools/icongen). Do not draw a symbol with a font: no Segoe glyphs (Face::Glyphs,
  IconGlyph::ofGlyph), no symbol characters of the UI font. If the atlas has no icon for the job, add one.
  tools/icongen is not in git: first check that your copy has every icon of ui_icons.h (its README says how).
- **A button** is a kit widget (kit::Button, kit::IconButton). A painted area that acts as a button (a StripHit, a hit
  rectangle) is only for a surface that the kit cannot make yet. Then it has the kit's hover, focus and tooltip.
- **An action** is a button, **an entity** is a link (PRINCIPLES.md, "Buttons for actions, links for entities").
- **A segmented choice** (a few values, one chosen) is joined: the segments share one groove and the chosen one is a
  filled plate in it, with no outline and no lines between them
  (kit::Button::setJoined; the tool strip's Isometric | Rectangle | Tile | Custom; painted in a view:
  kitpaint::drawSegmentFace, as the start page's List | Row | Grid and the pages' Form | Table). Not buttons with gaps. Use it also
  in place of a dropdown when the values are few and short (Measure area's Outline | Mark tiles | Remove tiles).
- **Show or hide** (an overlay, a layer, a boost's guides) is the eye: UiIcon::Show in the accent when it shows,
  UiIcon::ShowOff when it does not (the Layer List, the Overlays card, the Mining simulation). Not a check box and not a
  switch: a switch looks like one system's control, and the eye is the same on each system. Painted in a view:
  kitpaint::drawEye.
- **Play a sound, a song or a video** in a row or beside a value is one button (kitpaint::drawPlay, and kitpaint::playTip
  for its tooltip): Play, and while it plays Stop, or Pause when the next Play goes on from the same place.
- **A chevron that opens and closes a part** (a heading, a folder, a group) is kitpaint::drawFold: down when it is open,
  right when it is closed. A heading with only its name is kitpaint::drawListHeading, which has the chevron in it.
- **Delete or remove:** the bin (UiIcon::Delete) deletes the thing itself; the cross (UiIcon::Close) takes it out of a
  list and the thing stays (a file in the build, a mission in a campaign). The menu's item has the same icon and the same verb.
- **One job, one picture and one text.** When a choice is in two places, both use the same icon and the same tooltip
  (the mirrors: the tool strip's pop-out and Symmetry options both use mirrorIcon and kMirrorKinds). Do not make a
  second picture or a second name for the same thing.

## Panels over the map

A panel that the user keeps open while working on the map (Overlays, Symmetry options, the Mining simulation, Rush distance,
Measure area)
is a **floating card** (apps/editor/sdl_floating_card.inc), not a system window:

- **A card in the main window**, over the map. It has no system title bar and no system close button. Its header has
  the title and a quiet close button (UiIcon::Close, a round fill under the mouse). Esc closes it too.
- **The header moves it.** The card stays in the map's area and keeps its place while the program runs. It does not
  dock.
- **A menu item and a tool bar button open it** (the Overlays card: View > Display > Display options and the
  eye). The menu keeps its items, so the keys and Find command work as before.
- **Groups by question.** The rows are in groups by what the user wants to know or do ("Ground", "Building",
  "Select", "Area", "Setup", "Boost searches"), each with a section heading. Not one long list of options.
- **The names say what the user gets**, in the user's words: "Worker start places", "Trip time", "Per base". Not the
  names of the code ("Position boost", "Frames / cycle", "In all"). One short dim line can say what an item finds or
  does while it has no result yet ("Finds where each worker turns back with its cargo").
- **The mouse previews.** Where a choice changes what the map shows (an overlay, the area that Measure area shows),
  the mouse on the choice shows it on the map at once; the map goes back when the mouse leaves; a click keeps it.
- **Details only while they are in use.** Show a part only when it applies: an overlay's color dots only while the
  overlay is on, the brush width only for the methods that paint tiles. Less on the screen, not more text.
- **Fewer controls.** A control that does what another one does goes (the Mining simulation's Hide button: the close button
  does it). A selection on a picture is better than a list and two arrows (Symmetry options: a click on a copy's dot
  selects the copy).
- **No Undo button of its own.** Edit > Undo (Ctrl+Z, the tool bar's Undo) takes back the panel's steps while it is in
  use, as a text field's own steps while it is edited (Measure area: the selection's last step); else the map's.

## Pages and forms

- **Text on a game picture** (the Data diagrams, the command card, a game text's field): the ground is dark in both themes,
  so the text has kitpaint::kPictureText or kPictureDim, not the theme's kText and kDim. A legend beside the picture is on
  the page: the theme's colors.
- **Page tabs** (Map properties, Map data, the Data workspace, Program options, Assets): the name (and its icon), and
  the chosen tab has a line under it. No fill; a hovered tab has the hover fill. The panels' icon tabs (the Map
  panel's Terrain, Doodads, ...) are another control: a box of icons, the chosen one filled. Painted in a view:
  kitpaint::drawPageTabsLine and drawPageTab. The tabs of the Mod page and of a mission are page tabs.
- **Tabs inside a tab** (a mission's Settings): the outer level has page tabs and the inner one is a segmented choice, so
  that the two levels look different. Never two rows of the same control, and never a third level.
- **A section heading** in a page or a form: the name in the text color, and a line under it to the section's right
  edge. All the lines of a page end at one edge (the widest field of the column).
- **A number field in a form** uses the UI font, right-aligned. A table's number cells use the digits' font
  (Face::Mono), so that their columns line up.
- **Units go in parentheses** after the label: "X (pixels)", "Hit points (%)".
- **A field or a chip:** a value with a label beside it is a field of a form: a number field, a dropdown with its chevron
  or a check box, in the text color. A value in a sentence (a trigger, a unit effect, a mission's choice, an animation
  step, an AI script) is a chip in the accent's color, without a chevron. Do not put chips into a form or fields into a
  sentence. (kitpaint::drawFieldBox, drawChoiceFace; drawChipFace.)
- **A value that comes from somewhere else** (a mission's setting from the mod, a page's from the page before) is dim. A
  value of its own has a green label and dot, and Reset in the row and in its menu takes it back.
- **Two values** that both fit are a segmented choice, not a dropdown and not a button that turns.
- **Every dropdown steps with the wheel**, also one that opens a picker of its own (icons, units, locations). Give the picker
  with `Dropdown::pickItems` or `pickValues`; `pickMany` is only for a list with check marks.
- **The mouse wheel** steps a value only while it is armed, with the ring that shows it (SHL-142). Each new control that
  has steps follows that rule.

## Lists of blocks

Triggers (in a project, Classic and Dynamic), a briefing's actions, unit effects, a mission's choices, animation steps and
AI scripts are the same thing to a user: cards with sentences. They use one look and one set of actions
(views_block_rows.inc: `drawFace`, the sizes, `addMenu`, the tooltips, `EdgeScroll`; kitui::ItemDrag for the drag). They
all follow Compact rows. A new list of blocks uses these, and paints no box, grip or line of its own.

- **A card** has the name or the event in its heading, then a block for each sentence. The add row is under the blocks.
- **A click on a chip** opens the control of its type; Tab applies the value and goes to the next one.
- **The order** changes with a drag or Alt+Up and Alt+Down. A press anywhere on the block, but not on a value or a button,
  chooses it and can start the drag; the grip only shows that it moves. The list scrolls while the mouse is near its top
  or bottom edge. Esc, or a release outside the list, moves nothing.
- **Several blocks:** Shift+click takes the blocks to there, Ctrl+click adds one or takes it away, Shift+Up and Shift+Down
  grow the choice. They are of one list. A drag, the keys and the menu act on all of them; the buttons on a row show for the
  row under the mouse.
- **The buttons** on the block under the mouse, or the selected one: its own, then Turn off, Duplicate, Delete. Each
  tooltip has the key.
- **The right-click menu:** the block's own items, then Cut, Copy, Paste, Duplicate, then Turn off, Move up, Move down, then
  Delete.
- **The keys:** Up and Down go to the block before or after, Tab and Enter open its values, Esc leaves them, Delete, Ctrl+X,
  Ctrl+C, Ctrl+V and Ctrl+D as in Edit.
- **The text of the file** is one step behind: Edit as text, or the text beside the blocks. A text with an error stays
  in its box, says why, and changes nothing.

## Pages of files (the mod pages)

- **Whose file it is** shows once, at the top: "Game file" (dim), "Mod file" (green). A change of a game file makes the
  mod's copy without a question.
- **The way back** has the same two names on every page: "Reset …" (the game's file again) and "Previous version" (the
  mod's file before the last change).
- **Names, not file terms.** A row shows what the user sees in the game. The path, the key or the raw value is in the
  tooltip.
- **Back and Forward** go through the entries that links opened, with the same two arrows at the same place.
- **A link to an entry on another page** opens it there with the list scrolled to it, and clears a search that hides it.

## Messages and questions

- **A result** goes to the status bar with setMessage. It says what changed, then the next step if there is one:
  "Moved Loose to the folder Rocks".
- **A question** uses shellAskYesNo, with the buttons named by their actions ("Replace", "Cancel"), not "Yes" and "No".
- **An error box** uses shellErrorBox. A typed value that is not valid is refused in its field; it does not open a box.
- **"Do not ask again"** is a check box in the question. The same setting is a check box in Program options, and the
  status bar tells where it is when the user checks it.
- A core view (core/) asks through the shell's helpers (shellAskYesNo, shellErrorBox, shellAskSaveChanges). Only the
  host (the sdl_*.inc and shell_*.inc files) calls msgbox::ask, with buttons named by their actions.

## Masks and filters

A mask or a filter changes what the next edit or the list does. The user must always see it.

- **Set:** Alt+click on the item's row adds it to the mask or removes it (a toggle, the same in each list). The row's
  right-click menu has the same action ("Add to mask", "Remove from mask").
- **Show:** while a mask is on, the map shows a chip at its top left with what is in it and a close button. It is on
  the map, not in a panel, so that no list moves under the mouse when the mask starts. The items in the mask have an
  outline in their list.
- **Clear:** the close button of the chip, and the map's right-click menu ("Clear mask"). The message names what
  was cleared.
- One mask kind for each terrain kind: the terrain mask for Isometric and Rectangle, the tile mask for Tile and Custom.

## Drag and drop

- **One helper:** kitui::ItemDrag (core/kit_surface.inc). A press becomes a drag after 4 pixels; the view captures the
  mouse while it drags; a release outside the view, a lost capture or Esc cancels it. A long list scrolls at its edges
  while the drag is on (blockrows::EdgeScroll), also when the mouse is still.
- **The sign:** a row that moves shows the grip and the kit's drop line (kitui::reorderRow, kitui::reorderDropLine; painted by
  hand: kitpaint::drawReorderRow and drawDropLine). A
  drop into a group (a folder, a layer) outlines the group's row.
- **The cursor** shows the move (SizeAll for a move on the map, SizeNS for a row).
- Each drag is one undo step, or (a file that moves) one file operation with a message.

## Folders and groups

- A group that the user makes is a real folder or a real record, not a part of a name.
- The right-click menu of a group: New folder in this folder, Rename folder, Delete folder. A folder is deleted only
  when it is empty.
- A drag onto a group puts the item into it. A drag under all groups takes it out.

## Known one-offs

Places that do not follow a pattern yet. Each has a reason, or it is work to do. The check of 2026-11-07 found these.

**Lists**

- Tiles grid: no Sort and no View button (kept: each row is a tile group of 16 tiles, in the tileset's order, so it is
  always this grid; its size follows the panel's width).
- Locations list: no View button (a list only: correct). Layer list: no search and no Sort button (kept: a map has a
  few layers, and their order is the order they paint in; "Sort by name" in its menu reorders them, an edit).
- Data table, Units list: sort by a click on a column header (correct for a table: a table is not a list).
- Quick picker: its own S, M, L buttons for the view (kept: it is a keyboard window, Ctrl+L and Ctrl+G change it; a
  View menu there would take the keyboard from its search).
- Data workspace: a Filter button (a funnel) in place of Sort, and Form | Table at the tab strip's right (kept: the
  entries are in the game's order, the number is the entry; the filter picks which entries show. Form | Table changes
  the whole page, not the list, so it is not the list's View button).

**Settings**

- "Animate units" is in the View menu, but it is saved as a preference (correct: it changes what the map shows).

**Modifier keys**

- Ctrl+click is the eyedropper in Terrain, as in SCMDraft (kept: see "Modifier keys").

**Menus and pickers**

- A memory address in a text prompt (kept: it is a hex number or an expression, which the number form does not take).

**Buttons and icons**

- The trigger sentences' value brackets (⟨ ⟩) are characters of the UI font (kept: they are punctuation of the
  sentence, as an arrow in "Label → type", not a symbol).
- Painted buttons: the tool strip, the Layer list's top row, the Data table's bar, the Files rows, the quick picker,
  the New page (kept: they are dense rows that the kit's widgets cannot make yet; each has the kit's faces, hover,
  focus and tooltips through kitpaint).

**Texts**

- "Add a ..." and "New ...": an add row (the row with a plus at the end of a list) says "Add trigger", "Add an
  action"; a button that makes a thing with its own name or file says "New trigger", "New folder", "New script" (kept:
  each is the pattern of its control).
- "Open folder" and "Show in folder" are two commands (kept: the first opens the project's folder, the second shows
  one file in its folder).
- A file button says "Browse…"; in Import a project it says "Change…" when the field has a value (kept: the button's
  name is its action).
- The number field of the value pop-out is left-aligned (kept: it also takes an expression with variables, which is
  text).
- The Triggers and Briefing workspaces have no page title (kept: the heading of the left panel names the workspace;
  the pages with a form or a table have the title: Map properties, Data, Assets).

**Messages**

- Direct msgbox::ask in two core views: the Mod terrain mapper and the Ramp and bridge mapper (kept: mod
  tools for the mod team, terse on purpose).

**Lists of blocks**

- Unit effects and auras: no selection, no drag and no keys for a block (kept: their order means nothing, and a value is
  selected with Tab). Duplicate and Delete are on the card and in its menu.
- A mission's choices and animation steps: no Turn off (their files have no such state).
- Classic triggers: Ctrl+Up and Ctrl+Down move a row too (kept: the keys of earlier releases), and Tab goes on to the page's
  next part after the last value.
- The trigger lists at the left (Classic triggers, Dynamic triggers, Triggers) are lists of triggers, not blocks: the grip
  starts the drag in Classic triggers.

**Drag and drop**

- kitui::ItemDrag is used by the Layer list, the Custom list, Map strings, the Units list and each list of blocks. The kit's own drags (the tree, the tab strip) and the Map tabs have their own code, with the same 4 px.
