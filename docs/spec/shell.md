# Shell: the program's frame

The shell is everything around the map and the editors: the window layout, the rail, the menus, the commands, the
document tabs, the top bar, the start page and the New page, Program options, themes, languages, help, tips, the status
bar, the Log, message boxes, keyboard focus, the About window and the start. The rule prefix is SHL.

Related documents: `docs/dev/PRINCIPLES.md` (UI and Text), `docs/dev/PATTERNS.md`, `docs/dev/CONTROLS.md`,
`docs/dev/DEVELOPING.md` (Settings). Where this spec and CONTROLS.md do not agree, the code decided (see Open
questions).

## Purpose and users

The shell lets a user reach every part of StarDraft 2 in the same way: one window, one menu bar, one rail, one set of
keys. A user who knows one workspace knows how to move to the others.

- **Melee mappers and UMS scenario mappers** need a frame that stays out of their way: a classic map has only the
  workspaces that it needs, and no EUD controls.
- **EUD mappers** need the project workspaces (Data, Triggers, Assets, Project, AI Scripts) one step away, and Build in
  the top bar.
- **New users** need a start page that says what to do first, and help in its place.
- **Users of other languages** need the program in their language (seven translations).
- **Developers and testers** need the frame to run with no window, no sound and no change to the user's settings.

## Behavior

### Window layout

SHL-1: The main window has these parts from top to bottom: the menu bar, the top bar, the document tabs, the work area
(the rail at the left and the workspace), the Log, and the status bar.

SHL-2: The top bar is 40 px high and the document tabs are 30 px high, at 100 % scale. The rail is 64 px wide, or wider when a label needs it (another language).

SHL-3: `computeLayout` (`apps/editor/core/layout.inc`) gives the place and the visible state of each pane. It is a pure
function of the window size, the dock state and the sizes that the host measured. It makes no window call.

SHL-4: In the Map workspace, the map is between two side columns. Each column is a stack of groups, and each group is a
rounded card with a row of square tabs, one for each panel in it: a mode's panel (Terrain, Units, Doodads, Sprites,
Locations, Map layers), the minimap, the Inspector, or a duplicate of a palette. A side with no panel takes no room. The
first layout: at the left the minimap over the modes' tabs, at the right Units over the Inspector.

SHL-5: A panel can be in a window of its own (its menu's Make floating, a double click on its tab, a drag off the side
bars, View > Panels > Floating palettes). Its group then shows another of its tabs, or takes no room when no tab is left. A
hidden or floating panel keeps its place in the side bars and comes back there.

SHL-6: A side column is from 200 to 640 px wide (96-dpi pixels). The edge between a column and the map, and the gap
between two groups, are splitters that the user drags. A double click on a gap gives the group its own height again.

SHL-7: One group of a column takes the room that is left: the last one that shows a palette, else the last. The minimap is as high
as the map's shape asks, at most half of the column; dragged, from 80 px to three quarters of the column. It letterboxes the
map. When the column is short, the minimap gets lower (to 80 px), also when it was dragged, until the palette has its tools, its rows
and a heading with three terrains of its list. Test: `map-terrain-list-short`.

SHL-151: A drag of a tab, or of a panel's window by its strip, shows in blue where the panel goes: a line between a
group's tabs; the whole group (the end of its tabs); its upper or lower third (a group of its own over or under it); at the
map's edge, the side that opens when it has no panel. The release puts it there; elsewhere the panel floats. Esc stops the drag. A right
click on a tab opens that panel's menu (there is no menu arrow beside the tabs): Move to (left or right, top, middle or bottom), Make
floating, Duplicate (a palette: a panel under it with its own pick, tools and search), Hide or Close, Fold the side,
Reset panels (also in the View menu).

SHL-152: A folded side is a strip of its panels' icons. A click on one opens the side over the map with that panel; a second
click, or a press on the map, closes it. A window that is too narrow for both sides and 400 px of map (96-dpi pixels)
makes the sides narrower first, down to 200 px; then the side without the active mode's panel folds, then the other. A
wider window shows them again. A side that the user folded stays folded.

SHL-8: The closed Log is a 24 px bar. The open Log has the height that the user dragged (up to 1200 px, 96-dpi); the
workspace keeps at least 200 px. A drag that leaves less than 12 px of lines closes the Log.

SHL-9: The places of the panels (`Layout/Panels`: `DockLayout::text`), the widths of the sides, the folded sides and the Log's height are kept
in the settings file (`Layout/...`, `apps/editor/core/dock_prefs.inc`) and read at the start. The duplicates of the palettes are kept with
their map.

SHL-10: View > Map only (F11) shows only the map in the whole window, with the menus hidden. Esc or F11 shows the rest
again. It ends when the user goes to another workspace or tab.

### The rail

SHL-11: The rail shows the workspaces of the active tab, top down, in one fixed order: Map, Data (the classic map's
unit, upgrade and tech settings), Data (the project's workspace), Triggers, Classic (the map's own triggers, when a
project's map has them), Briefing, Assets, Properties, Project, AI Scripts. Help is the last item, at the bottom. A
Cosmonarchy map has Data in the same place as a project, second, and then Map data (MOD-121).

SHL-12: An item that the tab's mode does not have is left out (`railItems`, `apps/editor/core/views_rail.inc`). A
classic map has no Data workspace, no Project and no AI Scripts. Map data is for a classic map only, also when a
project's map has these settings.

SHL-13: With no map open, or while the start page or the New page covers the Map workspace, the rail has only Help.

SHL-14: Ctrl+1 to Ctrl+9 open the first nine items of the rail in their order. The item's tooltip and View >
Workspaces show the key. AI Scripts is the last item, so that the other items keep their numbers.

SHL-15: The item of the page that shows is on: `kSel`, the accent, and a 3 px accent bar at the left. The Players page
shows Properties as on. A map page's item has a changed dot while its page has changes that are not applied.

SHL-16: A click on an item runs its command. A click does not give the item the keyboard focus.

SHL-17: Tab goes through the items top down. Up and Down move between them, Enter and Space open the item.

### Commands and modes

SHL-18: Each action has a command id (`apps/editor/core/ids.inc`). The menu, the shortcut, the top bar and the rail run
the same id through `command()`, and the core's path (`commandPortable`) runs first.

SHL-19: The commands that are data (the Map workspace's: `gCommands`) run through the command table. The menu bar
takes their labels from the table, and the shortcut of each item from the keymap (SHL-128).

SHL-20: A map opened by itself is a classic map. A project is in project mode. Build, the project's folder, scripts,
music, dot images, project settings, the Data, Triggers, Project and AI Scripts workspaces, the trigger code pane and
the Data views are project commands: they are gray in a classic map.

SHL-21: Map data is a classic-map command. The classic triggers page is there in a classic map, and in a project only
when its map has classic triggers.

SHL-22: A shortcut for a command that is not in the tab's mode gives a status message that says what to do: in a
classic map, "File > Project > Convert map to project makes one".

SHL-23: A command that cannot run now is gray, not hidden. Hidden items are only those that a build, an installed mod
or an unlocked extra gives (SHL-31, SHL-79).

SHL-24: A command that acts on a map does nothing when no map is open (a page tab), also from a shortcut or from the top
bar.

SHL-25: Cut, Copy, Paste, Duplicate, Delete, Select all, Rename location, the quick picker and the player keys act on
the map only in the Map workspace. Data, Map data, Triggers, AI Scripts and Briefing each take the subset that they
have; elsewhere these commands are gray.

SHL-26: While the active mode's layer is hidden (View > Map content), the Edit commands of the map are refused with a
message.

SHL-27: While a build runs, Build is gray. While a simulation bar shows, the commands that change the map are gray
(`simLocksCommand`, `apps/editor/sdl_menus.inc`), and so they are while the timeline shows an earlier state of the map
(`pastLocksCommand`, VIEW-92). The overlays work while a simulation shows: the View menu, their keys, and the eye in the tool
bar with the Display card. Unit collision boxes then shows the boxes of the simulation's units.

SHL-28: A command in a recent list whose file is not there gives the message "<path> no longer exists. Removed it from the list." and
removes the entry.

### Menus

SHL-29: The menu bar is the menu model (`buildMenuModel`, `apps/editor/core/menu_model.inc`), shown by the kit's menu
bar. On macOS it is the system's menu bar (`apps/editor/sdl_native_menus.inc`, `apps/editor/mac_menus.mm`).

SHL-30: The menus are File, Edit, View, Mode, Tools, Options and Help, in this order. There is no Scenario menu: the map
pages are rail items.

SHL-31: These items are in the menu only when their condition holds: the Cosmonarchy items when the mod is installed;
File > Collaborative editing when `collabUi()` is true (SHL-79); Tools > Simulation (experimental) in a build with
`STARDRAFT_SIMULATION`; View > Control kit in a debug build; the Ramp and bridge tools not in a public build.

SHL-32: Every menu item has an access key (`&`), and its shortcut after a tab. A menu command with no single key of
its own has a default two-key shortcut in the keymap (`kDefaultKeys`, by its command id): Ctrl+K for View, Ctrl+J for
Options, Ctrl+Shift+K for File, Tools and Help, Ctrl+Shift+L for View > Map content and View > Panels > Floating palettes.

SHL-145: Menu item names. A command is a verb and its object with no article (Add script, Decorate terrain, Find
command). An item that shows or hides a panel has the panel's name (Minimap, Unit list, Log). An item says what it
changes when another menu has an item with the same words (Edit > Arrange > Snap selection to grid, Options > Units > Snap
units to the grid). A submenu of experimental commands has "(experimental)" in its own name, not in each item. A text
that names a menu path uses the menu's names as they are now.

SHL-33: After the first key of a two-key shortcut, the status message says "press the second key (Esc: none)". Esc ends
the wait. A key with no command gives the message "no command has that second key".

SHL-34: On macOS, Ctrl in a shortcut is Cmd, and the shortcut texts show the Mac symbols. View > Panels > Log has no default
key there (Cmd+M is the system's). Redo is Cmd+Shift+Z first, and Delete is also Cmd+Delete. The system's menu bar does
not take F1 (SHL-137).

SHL-35: Options > Program options is Ctrl+, and is the last item of the Options menu.

SHL-36: File > New has Classic map, EUD map, Start page (Ctrl+N) and, when the mod is installed, Cosmonarchy map
first. Ctrl+N shows the start page. Ctrl+Shift+N (File > Project > New EUD map) opens the settings of a new EUD
project.

SHL-37: File > Recent maps and Recent projects show the newest 15 entries, with the keys 1 to 9 and 0. The program keeps
50 of each. An empty list shows "None".

SHL-38: The menus are made again after a state change, only when no menu is open. Undo, Redo and Paste follow the
edits: their gray state changes the menus.

SHL-39: A context menu is a popup of kit items made through `sdlPopupMenu`. It ends with "Report feedback on <the
thing>…". A right click that no view takes, in a dialog or a pop-out, opens a menu with only that item. A text field has
its edit menu (Cut, Copy, Paste), with the same item at its end. On the New page the report names the page and its choices (the kind of map, the format,
Start from, the features, the settings), not only the workspace.

SHL-40: View > Quick access > Find command (Ctrl+P) lists each item of the menu bar and the on-or-off options of Program options.
It finds by name, by menu or by key. Enter runs the item as its menu item does. An item that cannot run is gray.

SHL-41: The Options menu has a submenu for Units and one for Doodads (their snap and placement rules, the same items in
the same words). The sprites' and the locations' items are in the menu itself: Snap sprites to grid, Snap locations
to the grid, Wrap location names. A rule that does not change for a kind has no item.

SHL-138: A menu stays on the screen's work area. A menu taller than the work area is as high as it, and its rows
scroll: the mouse wheel, and the arrow keys, Home, End and a letter show the highlighted row. An arrow at the top or
the bottom edge shows that more rows are there (a small screen at a large scale, feedback #350).

SHL-139: A pop-out stays on the screen's work area: at the right edge it moves left, at the bottom it moves up, so that
its buttons show. A pop-out taller than the work area shows its top.

SHL-140: A change of size of a palette, the Custom terrain list or the Tiles list keeps the picked item at the same
place in the view when it was in view (its row moves when the number of columns changes). Each panel keeps its own
pick (feedback #355).

SHL-141: In a floating Terrain panel, Ctrl+wheel over the Tiles list zooms its tiles from 100% (16 tiles fill the
width) to 400%; the tile under the mouse pointer stays under it. Tiles wider than the list scroll to the side with
Shift+wheel or a sideways scroll. A docked panel shows no zoom: there Ctrl+wheel changes the side bar's width
(feedback #294).

SHL-142: The mouse wheel steps the control under the pointer (every closed dropdown, a slider, a number box, a
value chip of the classic triggers, the Data form's dropdowns and numbers) only while the control is armed. An armed
control has a ring, as the keyboard's focus. Where the wheel can scroll nothing under the pointer, a control is armed at
once; on a page that scrolls, when the pointer moved onto it (more than 6 px after the last scroll) and rested there for
250 ms. It stays armed until the pointer leaves it or the page scrolls. A wheel that turned over another place less than
250 ms ago arms nothing. A control that is not armed does not take the event, and the page under it scrolls: a scroll of a
page that brings a control under the pointer changes nothing, also after a pause. A sideways scroll never steps a
control. An open dropdown's list scrolls with the wheel. A field whose values are only in
its own picker (an element's icon or location) steps through them: the kit's `Dropdown` takes a picker only together with what the wheel does
(`pickItems`, `pickValues` or `pickMany`, the last one only for check marks), so a field without wheel steps does not compile. There is one rule for the program and no dropdown is left out:
`draw::WheelGesture` and `Router::wheelLook` in `apps/common/view.h`; a view gives its controls with `wheelTarget` and says
with `wheelScrolls` whether it can scroll. `kit_test` `wheel_gesture_test.cpp` checks it. In a snapshot, each dropdown face
that a view paints (`kitpaint::drawPickFace`, `drawChoiceFace`) must have its `wheelTarget`, else the snapshot fails
(`kitpaint::dropdownWheelCheck`). The wheel steps only the choices of a list: not Custom, not a check mark. Not dropdowns
here: a button that opens a menu (the selection bar's player, the collapsed modes), a list with several check marks, and
a cell of the Data table, which scrolls. Over a value of a Cosmonarchy
command (a CRIG) the wheel takes the next choice of its list, or changes its number by 1 and keeps the operator. Test:
`cmbw-crig-wheel`.

### Document tabs

SHL-42: Each open map or project is a tab with its own editor, undo history, camera, selection and palette state. The
tab remembers its workspace and comes back to it.

SHL-43: A tab title is the file name, "Untitled" or "Untitled N", or the project's name. Its icon tells the kind: a map, a
project, a mod, a page (Start, New), or a lock for a protected map (`docIcon`). A protected map also has "(protected map,
view only)" after its name. The window's title and the tab's name for a screen reader keep "(map)" and "(project)" too. An
unsaved tab shows a dot in place of its x.

SHL-158: A page with tabs has them at its top, directly under the top bar and 34 px high (`pageTabsH`), with no title over
them: the rail names the page. The first tab is 8 px from the left. A list at the left of a page starts at the page's
edge, with its search box 8 px in, and has a line at its right.

SHL-156: A mod's tab and the tabs of the maps that are open with it stand together as a group, with a line of the group's
color under them: the mod first, then its maps. A map in a group shows its file name only. When the mod's tab is closed,
its name alone starts the group, and a click on it opens the mod. The chevron before the mod's name hides and shows the
maps; the active map always shows. The + of the group is in the group's color, and the last + (New) is not. The group's +, and a right-click on the group, open its menu: New map, Open maps,
the mod's maps that are not open, Hide maps and Close all maps. A new tab goes into its group (`tabsGroup`). A drag moves a
map in its group, and moves the mod with all its maps; another tab passes a group as a whole.

SHL-157: File > Open and a drop of a map file follow the active tab: in the tab of a mod, or of a map with a mod, the map
opens with that mod. A map that has a mod already, a Cosmonarchy map and a map of a project open as they always do, and a map that is open already keeps the mod it has (SHL-48). While the start page or the
New page shows, a map opens with no mod. All the files of one drop open with the mod of the tab they were dropped on.

SHL-44: A tab is from 90 to 280 px wide, and wider with a group's chevron. Tabs that are wider than the strip scroll sideways with the wheel. A newly
active tab and a tab that the keyboard reached scroll into view.

SHL-45: The + after the last tab runs File > New (the start page). The x or the middle button closes a tab.

SHL-46: A press on a tab activates it. A drag of more than 4 px moves the tab, and it takes the place of each tab that it
passes. The status message says "Moved the tab …".

SHL-47: Ctrl+Tab and Ctrl+Shift+Tab go to the next tab and to the one before, round at the ends. On macOS, a swipe of two
fingers on the strip does the same (Cmd+` too).

SHL-48: A map or a project that is open already opens no second tab. Its tab is activated, and the status message says
that it is open already.

SHL-49: A project opens in a tab of its own, also when its map is open by itself.

SHL-50: A file that opens from the start page, or while the active tab is an untouched blank map or a project that
nobody worked in, takes the place of that tab. A file that opens in other cases gets a new tab.

SHL-51: Files dropped on the window open when they are maps (.scm, .scx, .chk), project files (.stardraft, .eds) or
folders. For any other file the status bar says "Did not open <name>: the file is not a map (.scm, .scx, .chk) or a
project".

SHL-52: Closing a tab that holds work asks "Save", "Do not save" or "Cancel". Work is a changed map, an unsaved project
with a changed map, triggers, data or more than one script, or a map page with changes that are not applied. A page tab
holds no work.

SHL-53: Ending the program asks the save question of each tab with work, the active tab first. Cancel in any question
cancels the end and closes no tab.

SHL-54: When the last tab closes, the start page shows and the closed map's status text goes.

SHL-55: A new project that is not saved yet has its folder under the unsaved root, in a folder named `<process
id>-<time>`. Closing it with no work deletes the folder. The folders of programs that no longer run go when `newUntitledProject` runs
(only the start option `--untitled` runs it). A test run leaves them.

SHL-56: A tab of a collaborative session has a dot before its title: green while others are in the session, gray while
none is.

### Top bar

SHL-57: The top bar has these icon buttons, in groups: New project, Open, Save | Undo, Redo | Cut, Copy, Paste | Delete |
Quick search | Overlays. Each has a tooltip with its key. An icon is gray when its menu item is gray.

SHL-58: The modes' control (Terrain, Units, Doodads, Sprites, Locations) is in the top bar only in the Map workspace.
The turn and mirror buttons show after it only while something is on the cursor to place, and when there is room.
It is as wide as the room before the bar's right end (Invite, Update, Report feedback) and Build: each mode with its
name, else each mode as its icon only, else one button with the mode in use and an arrow that opens a menu of the modes.
Invite does not show where it would cover that button (File > Collaborative editing has it).

SHL-59: In a project, Build (icon and name) follows the modes after a divider. While a build runs it says "Building" and
is gray.

In a mod's tab, Start mod (Ctrl+F5) and Build program (Ctrl+B) are at that place, and in the tab of a map with a mod Start mod. While a program is
built, both are gray. Build program puts the file in the place of the last one; the first time, and with Build program as, a dialog asks.

SHL-60: Debug mode is a toggle beside Build. It turns the Debug build and the Trace build of the project on or off
together, and saves the project.

SHL-61: Report feedback is always at the right end. Update shows before it only while a release that is newer than this
build is known. Invite (or Session, in a session) shows before Update when `collabUi()` is true or a session is open.

SHL-62: Tab goes through the top bar in this order: the icons, the modes, Build, Debug mode, Update, Report feedback.

SHL-63: In a session, the others show as colored circles with their initials (at most 5, then "+N"). A click follows
that person's view; a second click stops it.

### Start page and New page

SHL-64: The start page shows in the Map workspace while no map is open. File > New and the + show it over an open map
until a card, Esc, another tab, or an open that replaces it.

SHL-65: The start page has these cards: Classic map, EUD map and Mod project. Mod project asks for the name and location of a new mod
(File > Mod > New mod, game-mods.md SCR-363). When the Cosmonarchy BW mod is installed, the Cosmonarchy map card is first.
Each card of a map has a map as its icon: Classic map a map with its folds, EUD map a map with a cogwheel, Cosmonarchy map a map with
a crown. The New map page has the same icon, and the recent list has the cogwheel map for a project.

SHL-66: Without the game's files, the cards that make maps are gray, and their tooltip says to select the StarCraft
folder first. A banner at the top says that StarCraft was not found, with two folder pickers: StarCraft folder and
Modded StarCraft folder. Each takes either kind of folder: StarCraft's opens the game's files; a mod's (Cosmonarchy BW's
folder, its Prerelease or Release, or its Starcraft folder) sets up the mod, so its map card shows first. A folder with
neither: the banner says so under its text and stays. When Cosmonarchy BW is set up (its folder is found), the banner
does not show.

SHL-67: "Recent" is one list of the recent projects and maps, sorted by the file's date, newest first. An entry whose file
is not there shows "Not found" in the warning color and sorts last. The dates are read when the lists change and at most
each 5 s.

SHL-68: The list has three views, List, Row and Grid, with the choice kept in the settings. Row and Grid show a card with a
picture of each map (made on a worker thread, kept on disk) or its icon. Row is one row of cards that pages sideways (the
arrows, Left and Right); Grid is up to 4 rows of them and pages a whole page at a time (Up and Down move a row of
cards). A row's tooltip gives its path.

SHL-69: A click on a recent row opens it. Its right-click menu has Open, Show in folder and Remove from list. A remove
button shows on the row under the mouse, and always on a row that is not found.

SHL-70: The page has Open… for a file that is not in the list, and Join session… only when `collabUi()` is true.

SHL-146: The page has a search box for scmscx.com ("Search SCMSCX map archive", a search icon at its right) above the
cards, at their right edge. A click in the box or on its icon gives it the keyboard. A key searches 250 ms after the last
one (a search done before in the session shows at once); until the answer comes, the pop-out says Searching and has no
rows. The pop-out under the box, as wide as the box, shows the first 8 maps (the minimap, the scenario name and the
file name), then All results…. Up and Down move in it, Enter or a click picks; Esc or a click on the page closes it. A
map downloads into the Downloads folder as File > Import from SCMSCX does (a status line in the pop-out, with the
percent), and opens; an error stays in the pop-out. Esc, a click on the page or new words stop a download: its map
does not open. All results… (also Enter with no row) opens the import window, searched for the words. Code:
views_start.inc (the box and the pop-out), sdl_scmscx.inc (the search, the minimaps and the download). Test:
`start-scmscx-search` (network), `start-scmscx-click`, `start-scmscx-click-icon`.

SHL-71: Under the list the page shows the alpha notice (back up your maps and projects; right-click anything to report
feedback). At the bottom it has Join Discord (a button in the theme's colors), a stardraft.app link and a Report feedback
link.

SHL-72: Left and Right move between the cards, and Enter and Space open the card. Tab goes through Browse (when shown),
the SCMSCX search box, the cards and the list. Down and Up move in the list.

SHL-73: A card opens the New page for its kind. The New page shows in the Map workspace until Create or Cancel (or Esc).
Its tab is "New classic map", "New EUD map" or "New Cosmonarchy map". The page fills the workspace. Its choices stay
from the last time it was open in this session (the first time: Blank, the open map's tileset); an EUD project's name
and location are new each time.

SHL-74: The New page is one page for each way to make a map (docs/dev/new-map-page-plan.md). At the left: Start from
(Blank, Noise, Image, Remix, Copy a map), and for Blank and Noise the Features (Scenario, Melee). In the middle: the
preview, made again after each change (TER-122). At the right, in a column that scrolls: the shared settings (an EUD
project's Name, Location and Output file; Tileset; the size; Players for Melee; Format), then the source's main
settings, then the features' settings, then Advanced (closed) with all other settings and the seed code. A bar at the
bottom, which does not scroll, has Create and Cancel. A Cosmonarchy map's page has the same sources and Features
(TER-122). A mod's page has Start from (Original game, Copy a mod), the mod's maps as cards, and Name and Location
(game-mods.md SCR-363).

SHL-143: The shared settings of the New page have a Format row: a list of StarCraft: Remastered and StarCraft 1.16.1, and
for a map (not an EUD project) Cosmonarchy BW when the mod is installed; only Cosmonarchy BW on a Cosmonarchy map's
page when the game's data is not open. The default is StarCraft: Remastered, and
Cosmonarchy BW for a Cosmonarchy map and for a classic map while a Cosmonarchy map's tab is active. Cosmonarchy BW makes
the page a Cosmonarchy map's page (MOD-33). The map that Create makes, from each source, has the format (FMT-88).

SHL-144: File > Reopen as is there for every map: StarCraft: Remastered map, StarCraft 1.16.1 map, and Cosmonarchy map
when the mod is installed. An item is on for a map with a file, not a project's, of another kind than the tab's (another
format, or a Cosmonarchy map). It asks the save question, opens the file in a new tab and closes the old tab; the map
then has the format of the item (FMT-88). Map properties shows the format of the open map in its Terrain section.

SHL-75: Create is off while the choices have a problem (an EUD project's name or folder; Copy a map with no map). The
problem shows at the left of the bottom bar, and the tooltip of Create gives it. Create makes the map, or the project
folder around it, in a tab of its own. A classic map and a Cosmonarchy map get their names at the first save.

SHL-76: While the New page or the start page over a map covers the Map workspace, the rail's workspace items and the map
commands are gray.

SHL-77: The recent lists (`RecentMaps`, `RecentProjects`) and the working folder are kept in the settings file. Test
runs read and write none of them.

### Public builds

SHL-78: A build is public when CI gives it a version name (`stardraft::publicBuild()`, `apps/common/build_stamp.h`). Public builds, which are
the releases, the previews and the daily alphas, have the features of SHL-150 from version 1.0.

SHL-150: Immersive mode (SHL-82) and the themes Dominion, Templar and Swarm (SHL-154) come with 1.0. A public build has
them when its version is 1.0 or later (the numbers at its start: 1.0-preview.1 has them, 0.9.10-alpha.202701010000 does
not). A build that is not public always has them. `cmake/features.cmake` compares the version, and `features10()`
(`apps/editor/core/ids.inc`) says it in the program. A public build before 1.0 has no command, menu item, key, or tab
for them, and no setting turns them on. It does not read or change the settings of Immersive mode and of these themes, and it does not have the themes' files: with one of them chosen in another build, it is Dark or Light. The timeline's menu has no Immersive mode and
no Natural isometric edges there. The mods of StarCraft: Remastered with their maps (game-mods.md) are in every build since 0.9.9 (`gameMods()`). `--public` makes any build as a public one before 1.0, for a test. Their help texts are `<!-- since 1.0: ... -->` in
`website/help`: a build with the features has them, and the website has them from the release of 1.0.

SHL-79: Immersive mode has its option in the builds that have it (SHL-150), off by default. The entry points of
collaborative editing show in every build that has the feature (`collabUi()`, `apps/editor/core/fun_mode.inc`; TRD-13).
An invite link opens a session in every such build.

### About window

SHL-80: Help > About StarDraft 2 opens a window of 648 x 620 px (100 %). Its header has the logo, the name, what the
program does, the version, the build time and kind (release or debug). Under it: the thanks in a card, a row for each
(with links to the projects and people), and the Blizzard notice. The bar at the bottom has Join Discord, GitHub and Close.
Close, Esc and Enter close it.

SHL-81: A click on the logo makes it squash and spring back, and bits fly out with a sound. It changes no setting.

SHL-82: Program options > Appearance > Immersive mode turns the mode on. A build with `STARDRAFT_IMMERSIVE` off has no such
option.

### Program options

SHL-83: The Program options window shows one tab at a time, in this order: General, Appearance, Keyboard
shortcuts, Map, Overlays, Plugins, Collaboration, Folders. The tabs are a list at the left
side of the window; a click on a row shows that tab at its right. General has the mouse's setting and the updates and
crash reports, then Reset. The Plugins tab is in every build (there is no `STARDRAFT_PLUGINS` option in the code). On
macOS it is a window of its own with no Close button: its red button, Cmd+W and Esc close it.

SHL-84: A change applies at once, through the command that the menu uses. The window has no OK and no Cancel. Close
(Primary), Esc and Enter close it. Ctrl+Tab and Ctrl+Shift+Tab change the tab.

SHL-85: General has Start (Open last project on start, Open last session's tabs on start; both off by default),
Maps (the system's default program for .scm and .scx), Language and sound, Mouse (SHL-91), Updates and crash reports
(SHL-94), and Reset.

SHL-86: A language choice applies at the next start. The program asks "Restart now" or "Do not restart"; Restart now
writes the open maps and projects to the setting `Reopen` and starts again with `--restart <process id>`. The new
program waits up to 15 s for the old one to end, then opens them.

SHL-87: The language list is Automatic, English, 한국어, Español, Русский, 简体中文, Français, Português (Brasil) and
Deutsch, each in its own language. A language with no translation table is not offered.

SHL-88: Volume is a slider from 0 to 100 %. It applies to every sound that StarDraft plays.

SHL-89: Reset asks first. It removes every setting but `RecentMaps` and `RecentProjects`, makes this run save nothing
more, and restarts with the default values. Maps and projects stay.

SHL-90: Appearance has Theme (a list: Dark | Light, and Dominion | Templar | Swarm in the builds that have them, SHL-150; with Automatic on macOS and Linux), Accent
color (eight swatches, and Automatic on macOS and Linux; Dominion, Templar and Swarm have their own eight: SHL-154), Unit icons, Immersive mode, Status bar (key hints), Graphics (the driver: Automatic,
Direct3D 12, Vulkan, Software; Windows) and Diagnostics (frames per second and memory in the status bar). A row of choices that is
wider than its column has less room around the texts, so that it stays in the window.

SHL-154: The themes Dominion, Templar and Swarm are the dark theme with their own colors, frames, control pictures and
yellow tool bar symbols (`tools/themes`, `ThemeSkin` in the settings). They have a frame around the map and around the panels.
The map's frame ends exactly at the map, with no gap. The panels' frames do not touch what is in them, and no frame touches another, and the panels' frames start and end level with the map's.
A band of the theme's metal is behind the document tabs, and the active tab has a thin frame of it. The scroll bars are flat, in
one color of the theme. A strip is along the window's lower edge, under the status bar. It has the material of the map's frame in a layout of its own, with no ornament in the middle.
Map only and a window lower than 560 pixels have none.
On the start page they show a quiet, dark wall, and the cards and the recent list in the map's ornate frame.
Accent color has eight colors with each of them, the theme's own first, and each theme keeps its choice (`ThemeAccent.<theme>`).
The accent changes the selection, small lights and the thin line of the frames (in Templar
also the lines of the boxes and the scroll bars); the frames keep their material. A change of the theme applies at once. The Dark and Light themes do not change.

SHL-91: General's Mouse section has the choice of what holding the middle button does (scroll, or drag the map). Keyboard shortcuts is
one view that fills the tab (SHL-131).

SHL-92: Map has Smooth zoom and Smooth pan, Map layers (off by default, OBJ-109), Unit warnings (on by default, OBJ-121), Unit names, Map unit limit (one number for standard maps and one for EUD
projects) and Ask about missing start locations.

SHL-93: Folders has the working folder (where new projects go; default `Documents/StarDraft`; Browse and Default) and
the StarCraft folder. A new StarCraft folder is used after a restart.

SHL-149: Integrations (Windows: the download has `stardraft-cli.exe` beside the program; macOS: the app has `stardraft-cli` in it; Linux: the AppImage, the Flatpak and an install have it beside the program) has MCP: the maps folder, the only folder
that the MCP server (SVC-116) can use (setting `AgentFolder`; the working folder until one is picked), Setup and Manual setup.
Setup has Set up Claude Code and Set up Codex: one click runs the agent's own program (`claude mcp add`, `codex mcp add`), on a thread, and replaces a
`stardraft` server from an earlier setup. The program is looked for on PATH and in the folders that its installers use. When it is not there or it fails, the command is
on the clipboard and a note says so. Manual setup has two buttons that
copy what connects a program to the server: Copy command (for Claude Code, in a terminal) and Copy JSON (an entry for other programs' MCP settings). A note
says where to paste it. The buttons are gray when `stardraft-cli` is not there, and on macOS while the app runs from its disk image or from the
copy that macOS makes of a download that was not moved (a note says to move it to Applications). In an AppImage the setup starts the AppImage
with the word `stardraft-cli`, in a Flatpak `flatpak run --command=stardraft-cli`. Nothing starts and no setting of another
program changes without a click.

SHL-94: General's Updates and crash reports section has Check for updates, Daily alpha builds, Check now and Crash reports (Ask, Send, Do not send).

### Settings

SHL-95: The settings are in one file (`stardraft::Settings`, JSON). `STARDRAFT_SETTINGS` or `--settings` gives another
file. On Windows a value that the file does not have is read from the registry (read only).

SHL-96: The menu options are kept as `Settings/<name>` and saved after each command, only the values that changed
(`apps/editor/core/app_settings.inc`). The table is read at the start.

SHL-97: A new setting has a default value that gives the old behavior.

### Themes and colors

SHL-98: The theme is Dark (default on Windows) or Light, with one of eight accent colors. On macOS and Linux the system's
theme and accent are the default, except in a test run.

SHL-99: All colors come from the tokens (`apps/editor/core/colors.inc`). `setThemeColors` (`apps/editor/theme.inc`) gives
each token a value for the theme and the accent. A color that is not a token has a value for each theme, or is a picture
of the game.

SHL-100: Every accent has the lightness of the default blue (OKLCH). The accent tokens, the selection, the chips and the
text on the accent come from the accent's hue. The default blue keeps its own values.

SHL-101: A theme or accent change paints every window again, the kit's tokens and the Windows controls' themes too.
The choice is kept in the settings (`LightTheme`, `Accent`, and the Automatic flags).

SHL-102: A panel that does not have the focus paints gray for the accent (`MutedAccent`): only the panel with the focus
has the accent.

SHL-103: Pictures of the game (the briefing preview, game text with its color codes, image and weapon previews, the
button card) stay dark in both themes.

### Languages and texts

SHL-104: `tr()` returns the translation of an English text in the language in use, or the text itself when the language is
English or the text is not in the table. A file name or a map's name is never translated.

SHL-105: The program has seven translations: Korean, Spanish, Russian, Chinese (simplified), French, Portuguese (Brazil)
and German. English is the source language.

SHL-106: A translation is a line `ENGLISH<TAB>TRANSLATION` in `apps/editor/res/lang/<code>.tsv`. The English column is the
exact text of the call site. `tools/ui_lang_gen.py` makes `apps/editor/res/lang/<code>.cpp` from it, and the .cpp files are
in the repository. The label of a trigger value's type or choice ("score") has its line in brackets, `(score)`, so that
a variable that a user named "score" stays as it is (`trigLabelText`).

SHL-107: CI runs `tools/ui_lang_gen.py` and fails when the generated files differ from the committed ones, and runs
`tools/ui_text_lint.py`. An accepted exception of the lint is a line with its reason in
`tools/ui_text_lint_baseline.txt`.

SHL-108: A text that users see follows the rules of PRINCIPLES.md, "Text". The lint reads `apps/editor/main_sdl.cpp`,
the editor's `.inc` files, the checker messages, the block texts, `README.md` and `docs/user/CHANGELOG.md`. It does not
read the kit gallery, the mod tools, log lines and the theme names.

### Help

SHL-109: The help pages are `website/help/*.html`. `tools/help_build.py` checks them and builds them into the program, so that
help works with no network. The same pages are on GitHub Pages. A broken link stops the build.

SHL-110: Each page but the index ends with "Sources and credits". Each field of the eight .dat files has a heading with
the id that F1 opens.

SHL-111: Help > Documentation opens the index. F1 opens the page of what has the focus (in the Data workspace, the field).
With a tab open, the pages show in the Help workspace. Without a tab, they show in the help window.

SHL-112: The help view has a search box (it finds sections), a list of pages, Back and Forward (Alt+Left, Alt+Right,
the mouse's and the keyboard's Back and Forward buttons), Send feedback about this page, Open in browser and Close. A link to a help page opens in the view. Any other link
opens in the browser.

SHL-113: "Send feedback about this page" opens Report feedback with the page named ("Help page: <title>"). A build with no
help pages opens the page on the web.

SHL-155: The help pages have the program's seven translations. A translation is a line of `website/help/lang/<page>.tsv`:
the English text of a part of a page (a heading, a paragraph, a list item or a cell) and the text in each language. A part
with no translation shows in English. The web has each language at `/help/<code>/`, with links between the languages. The
program loads the pages of its language from there and keeps them for the next start. The pages that are built into the
program are the English ones: they show until the program has loaded the others.

### Tooltips, status bar and Log

SHL-114: A tooltip shows after 500 ms with the mouse on a part that has one. When a tooltip was shown less than 500 ms
before, the next one shows after a tenth of the wait. It stays while the text under the mouse is the same, and goes when
the text changes, on a press, a wheel turn or a key, and when the mouse leaves. It goes after ten times the wait.

SHL-115: A tooltip wraps at 360 px. Shortcuts in it show as the system shows them. A tooltip that names a menu
command's key takes the key from the keymap (`tipKey`): the user's key, or no key when the command has none.

SHL-116: The status bar is flat (`kPanel`, a hairline on top and between the parts). The map's parts (mode and tool, mouse
place, zoom, selection, count) show only in the Map workspace with a map shown: mode and tool, mouse place and zoom at
the left; selection and count at the right, before the session's part. Key hints (on by default; the first is the key that hides the fog of war while it shows) are in the room between them,
when Program options > Status bar is on. A narrow window leaves out the count first, then the selection. The corner has 16 px for the size grip.

SHL-117: The latest message shows in the Log's bar. The status bar does not repeat it while the Log's bar is in the window.
A collaborative session has a part at the right of the status bar, green while others are in it.

SHL-118: The Log shows each status message and each build output line with its time, newest last. A message equal to the
one before is not added again, but an error always is. The Log opens by itself on an error and counts the errors in its
bar. At 400 000 characters the newest half stays. A fact for reports (the graphics driver and video card at the start)
goes only into the open Log, not onto its bar.

SHL-119: A click on the Log's bar opens or closes the Log. View > Panels > Log is Ctrl+M (not on macOS). A drag on the Log's bar
changes its height, also when the Log is closed. A click, View > Panels > Log and an error open the Log to its height from before
it closed, but at least 4 lines.

SHL-153: A line that is wider than the Log wraps. Its following lines start right of the time (10 characters in). The open
Log's bar has a button that clears the Log: the lines, the count of errors and the latest message. A crash report keeps its own last
lines, also those from before a clear.

### Message boxes, floating cards and keyboard

SHL-120: A message box has an icon at the left (Error, Warning, Question, Info), the text wrapped at 420 px, and buttons at
the bottom right named by their actions. Enter and Space press the button with the focus (first: the default), Escape
presses the cancel button, and the letter after "&" presses a button.

SHL-121: A core view asks through `shellAskYesNo`, `shellErrorBox` and `shellAskSaveChanges`. Only the host calls
`msgbox::ask`.

SHL-122: A floating card (Display, Symmetry options, Mining simulation, Rush distance, Measure, a trigger value's pick) is a child of
the main window over the map. Its header has the title and a close button, and moves the card inside the map's area. Esc
closes it. It does not dock and keeps its place while the program runs. All cards have the same look: the content has a
12 px margin, and its groups have the forms' section heading (the name, and a line under it). A card shows first at the
top left of the map's area, 16 px in; when a card already shows there, a header's height down and right of it (a
trigger value's pick: at the top middle). A card that is too long for the map's area then ends 16 px above its bottom, and
its content scrolls. The bars over the map are pills with
the cards' border: the remix's progress at the top middle, 10 px in; the live simulation's at the bottom middle, 16 px in (SVC-125).

SHL-148: The open map's file is compared with its time and size every 2 seconds. When another program changed it and it stays
the same for two checks, the map loads again in its tab, at the same place, with its history (VIEW-87). With unsaved
changes the program asks first, one time for each change (not when the only one is a history that an earlier load kept). A project's map and a shared map are not watched. Code: `apps/editor/core/file_watch.inc`.

SHL-123: Tab and Shift+Tab go through each part that a click uses, in the order of the screen: the menu bar, the top bar,
the document tabs, the rail, the left side bar from the top down, the map, the right side bar, the Log's bar. Enter and
Space press the part. The arrow keys move in a strip or a list. Esc gives the keyboard back to the map.

SHL-124: A part that a view paints itself shows the keyboard focus with a 2 px accent outline. The outline shows only after
a key moved the focus, not after a click (`apps/editor/core/item_focus.inc`).

### Start of the program

SHL-125: At the start, the program opens in this order: an invite link or a file from the command line; after an update or a
restart, the files of `Reopen`; the last session's tabs (when on); the last project (when on). Otherwise the start page
shows.

SHL-126: A second program with a map or project gives it to the first one through the single-instance channel and ends. An
invite link comes alone: any other argument with it ends the program with code 2. A managed editor (`--mcp-session`,
SVC-118) never gives its map to another program and never takes one.

SHL-127: The start steps record their time (`startMark`) for the `perf:` output. Only the start records them.

### Keyboard shortcuts

SHL-128: One keymap (`apps/editor/core/keymap.inc`, `stardraft::Keymap`) is the only source of the menu commands' keys.
The menus, the keys (`shortcutRun`), the two-key shortcuts, Find command, the tooltips (`tipKey`), the status bar's key
hints and the help page read it. Each menu item has a string id (the command table's, or `kMenuKeyIds`) that does not
change when its label changes.

SHL-129: The fixed keys do not change: the mode letters (T, U, D, S, L, Y), the tool and shape letters, the number row
and the player keys, Ctrl+1 to Ctrl+9, Alt+0 to Alt+6, the zoom keys, Ctrl+Tab, Ctrl+Shift+T, B, Enter, A and D,
Ctrl+Shift+M, the Classic triggers page's T, C and A, the held keys (Space, Ctrl+Space) and the map's keys (R, M, the
arrows). A key press runs the first fixed key that matches and is enabled; then a keymap command of that key whose scope
is on and that is enabled; then it starts a two-key shortcut.

SHL-130: A command's keys have a scope: Everywhere, or Map (the Map workspace only: Ctrl+T, G, L, U, R and Ctrl+Alt+T).
Two keys conflict when they are the same key, or one is the first key of the other, in scopes that overlap.

SHL-131: Program options > Keyboard shortcuts shows the menu commands under the names of their menus, with a search
(by name, by menu, or by key: "ctrl+d") and Reset all. Each command shows its keys as chips: a fixed key dim, its own
keys after it. A click on a chip records a new key for it; the plus icon adds a key (two at most); the cross removes one; Esc stops the
recording with no change. While a key records, Esc and Enter do not close the window. A change applies and is saved at
once.

SHL-132: A recorded key that another command has shows "<key>: also the key of <command> (<menus>)" with Use here (the other
command loses the key) and Cancel. A fixed key, Esc, Tab, Enter, F10 and Alt+F4, and on macOS Cmd+Q, Cmd+M and the
Control key, Cmd+H, Cmd+Option+H and Cmd+, (the application menu's), are refused with the reason, and the recording goes
on. While a key records, the macOS application and Window menus take no keys; the recording stops when its window
loses the keyboard.

SHL-133: The first key of a two-key shortcut that the keymap has (Ctrl+K, Ctrl+J, Ctrl+Shift+K, Ctrl+Shift+L) waits for
a second key: the recorded key is a two-key shortcut. A single key that is the first key of a two-key shortcut cannot be
recorded.

SHL-134: A changed command has a dot and Reset (its default keys). Reset all asks first, then gives every command its
default keys.

SHL-135: The user's changes are in the settings as differences from the defaults: `Keys/Version` (1) and
`Keys/<command id>` (a list of key texts; an empty list: no key). A command with no change gets the default keys of a new
release, but not a key that a changed command has. An unknown id is kept and has no effect. A key text that does not
parse, whose key no keyboard key gives, or that a fixed key has (SHL-129, in a scope that overlaps), is left out with a
Log line. Tests use the default keys; `--bind <id>=<keys>`
gives a test run its keys.

SHL-136: The right Alt key (AltGr) with a key runs no shortcut, and the recorder refuses it: on many layouts it types a
character, and Windows gives it as Ctrl+Alt. The default keys stay. A text field with the keyboard gets the Ctrl+Alt keys
first: no shortcut runs (Polish Ctrl+Alt+L types ł). Not on macOS, where Option is Alt.

SHL-137: F1, the default key of Help > Documentation, opens the help of what has the keyboard when there is one (a Data
field's page, a trigger check's part), else the contents.

SHL-147: The window's title names the build: a release's version ("StarDraft 2 - v0.9.3"), an alpha's or a preview's
version and kind ("StarDraft 2 - v0.9.4 alpha 2026-12-07 15:17", its tag's time in UTC; "v0.6.0 preview 1"), else
"dev" (a build made from a checkout, master's CI builds).

## Invariants

- SHL-I1: Each size comes from the kit's scale and each color from a token. No fixed pixels and no fixed color in a control.
- SHL-I2: Every command is in the menu bar, also when a button or a shortcut runs it (PRINCIPLES.md).
- SHL-I3: A command that cannot run is gray with a reason, not hidden (the exceptions are in SHL-23).
- SHL-I4: The core (`apps/editor/core`) has no Win32 header. `editor_core_check` compiles it without one.
- SHL-I5: A test run never takes the focus, never plays sound, and never reads or writes the user's settings, recent files
  or panes (SVC section "Harness").
- SHL-I6: The English text of a call site is the key of its translation. A changed English text needs a changed row in each
  .tsv, or the text shows in English.
- SHL-I7: A text that users see follows ASD-STE100 and the rules of PRINCIPLES.md; a new violation fails CI.
- SHL-I8: Closing, ending and replacing a tab never loses work without the save question, except an unsaved project with no
  work.
- SHL-I9: A setting has one place only (menu or Program options, not both), and its default value keeps the old behavior.
- SHL-I10: Every text token has a contrast of at least 4.5:1 to its ground in both themes and with every accent
  (CONTROLS.md; `contrast()` in `apps/editor/theme.inc`).

## Deliberate tradeoffs

- **One fixed rail order.** The order is the same for classic maps and projects, so that each item keeps its Ctrl+number.
  AI Scripts is the last item so that it takes no number from the others. A Cosmonarchy map is the exception: Data is
  second, as in a project, so Map data and the items after it are one place lower.
- **A language applies after a restart.** The texts are made at the start. The cost is one restart. The program asks and
  reopens the open files.
- **Program options apply at once.** There is no OK and no Cancel. This differs from the value pop-outs (PRINCIPLES.md,
  "Edit values in pop-outs"), because each option has its own command, and the command table and the tests need the same
  path.
- **Menu commands only.** Only the menu commands' keys can change (SHL-128). The fixed keys (SHL-129), the page keys
  of each view and the mouse's modifier keys stay: they go by the key's place, are held, or mean the same in each tool
  (UX-53). The two-key shortcuts of the menus (Ctrl+K and others) give a key to every item without a key of its own.
- **The cards are on the start page.** The New page has only the settings of one kind. This saves a screen between "New"
  and the settings. The kind is not a row of the New page: the owner's decision of 2026-12-12
  (docs/dev/new-map-page-plan.md).
- **One page for a new map.** The Generate map page was a page of its own, behind a card of the New page and a menu
  item. Now Start from on the New page selects the source, so a blank map and a generated map are one step apart and
  the settings that all sources share show once. File > New > Generated map is gone.
- **A review gate for new tools.** The ramp and bridge tools are only in builds that are not public, until they are
  reviewed.
- **The Log's bar shows the status message.** The status bar does not repeat it. The Log is the one place for messages.
- **One translation unit.** `apps/editor/main_sdl.cpp` includes the editor's `.inc` files into one unit. It is not split,
  because the parts share internal functions and state (DEVELOPING.md, "CI"). The quick development build cuts it with a
  script, `tools/split_editor.py`.

## Non-goals

- More themes than Dark and Light, or colors that the user picks outside the eight accents and the system's.
- A live change of language with no restart.
- A plugin system with its own interface (the plugin system is parked; the Plugins tab is for mods that are built in).
- Window layouts that the user names and saves.

## Code map

| Part | Files |
| --- | --- |
| Layout, docks | `apps/editor/core/dock_layout.h` (`tools/tests/dock_layout_test.cpp`; the snapshot cases `map-dock-*`), `apps/editor/sdl_panel_windows.inc`, `apps/editor/core/layout.inc`, `apps/editor/core/dock_prefs.inc`, `apps/editor/sdl_dock.inc`, `apps/editor/sdl_main_view.inc` |
| Rail | `apps/editor/core/views_rail.inc` |
| Commands, ids, modes | `apps/editor/core/ids.inc`, `apps/editor/core/commands_core.inc`, `apps/editor/core/documents.inc`, `apps/editor/core/map_edit_commands.inc`, `include/stardraft/commands.h` |
| Keyboard shortcuts | `apps/editor/core/keymap.inc` (the defaults, the fixed keys, the ids, the settings), `apps/editor/core/views_shortcuts.inc` (the tab), `apps/editor/sdl_menus.inc` (`shortcutRun`, `sequenceKey`), `src/commands.cpp` (`Keymap`) |
| Menus | `apps/editor/core/menu_model.inc`, `apps/editor/sdl_menus.inc`, `apps/editor/sdl_native_menus.inc`, `apps/editor/mac_menus.mm` |
| Document tabs | `apps/editor/core/views_tabs.inc`, `apps/editor/core/documents.inc`, `apps/editor/core/file_watch.inc` |
| Top bar | `apps/editor/core/views_topbar.inc` |
| Start page | `apps/editor/core/views_start.inc`, `apps/editor/sdl_start.inc`, `apps/editor/core/recent.inc`, `apps/editor/sdl_recent_previews.inc` |
| New page | `apps/editor/core/views_new_page.inc`, `apps/editor/core/views_new_page_rows.inc`, `apps/editor/core/views_new_page_paint.inc`, `apps/editor/sdl_new_page.inc` |
| Program options | `apps/editor/core/views_options.inc`, `apps/editor/sdl_options.inc`, `apps/editor/core/app_settings.inc`, `apps/editor/core/prefs.inc`, `include/stardraft/settings.h` |
| Themes, colors | `apps/editor/theme.inc`, `apps/editor/core/colors.inc` |
| Languages, text rules | `apps/editor/core/tr.h`, `apps/editor/ui_lang.h`, `apps/editor/res/lang/*.tsv`, `tools/ui_lang_gen.py`, `tools/ui_text_lint.py` |
| Help | `apps/editor/core/views_help.inc`, `apps/editor/sdl_help.inc`, `include/stardraft/help.h`, `tools/help_build.py`, `website/help/` |
| Tips, status, Log, boxes, cards, focus | `apps/editor/core/views_tip.inc`, `apps/editor/sdl_tips.inc`, `apps/editor/core/views_status.inc`, `apps/editor/core/views_log.inc`, `apps/editor/core/views_message_box.inc`, `apps/editor/sdl_floating_card.inc`, `apps/editor/core/item_focus.inc` |
| About | `apps/editor/core/views_about.inc`, `apps/editor/core/fun_mode.inc` |
| Start | `apps/editor/core/startup.inc`, `apps/editor/main_sdl.cpp` |

Other files of this area:

- `apps/editor/core/core.inc`: the portable core: includes every core file in order.
- `apps/editor/core/title.inc`: the window's title and the rail's state for the open tab.
- `apps/editor/core/views_changelog.inc`: the release notes window.
- `apps/editor/core/views_kit_gallery.inc`: View > Control kit, the gallery of every control.
- `apps/editor/core/views_list_pick.inc`: the searchable list picker.
- `apps/editor/core/views_number_prompt.inc`: the number form.
- `apps/editor/core/views_text_prompt.inc`: the text prompt.
- `apps/editor/core/views_stub.inc`: the placeholder pages for the Triggers, Assets and Project windows.
- `apps/editor/core/html_view.cpp`: the HTML view (litehtml on the program's Canvas): help and release notes.
- `apps/editor/core/html_view.h`: its header.
- `apps/editor/shell.h`: the host seam: what the editor's code asks of the window system.
- `apps/editor/sdl_bar_frame.inc`: a view with a kit scroll bar.
- `apps/editor/sdl_pending.inc`: the core's functions whose surface is still Win32 only.
- `apps/editor/sdl_window.inc`: the main window as a document window of the system.
- `apps/editor/sdl_dist.inc`: what an opened map gives the system (recent documents, Quick Look).
- `src/commands.cpp`: the program's commands as data (id, label, menu place, enabled and checked state), the key texts
  and the keymap (`Keymap`: the default keys, the user's changes, the conflicts).
- `apps/common/file_types.h`: the file types that open with the program.
- `apps/common/instance.h`: one program for all maps (a named pipe or a socket file).
- `apps/common/build_stamp.cpp`: the build's commit.
- `apps/editor/build_time.cpp`: when the editor was built (title, About, reports).
- `apps/editor/dev_pch.h`: the precompiled header of the quick development build (only for speed).

## Tests

- Without game data: `commands_test` (the command table, the key texts, the keymap), `settings_test` (the settings file), `help_test` (the help pages),
  `platform_test` (the self-update parts), `tools/ui_text_lint.py`, `tools/ui_lang_gen.py` (CI checks that its output is
  committed), `tools/help_build.py`.
- Snapshot cases (`tools/sdl_snapshots.py`): `start`, `start-noinstall`, `start-noinstall-nodata`,
  `start-noinstall-pick`, `start-noinstall-keys`, `start-scale2`, `start-recent-grid`, `start-recent-row`,
  `start-trackpad-scroll`, `start-menubar`,
  `cmbw-start-card`, `map-start-over-map`, `newpage-classic`, `newpage-eud`, `newpage-create`, `newpage-noback`,
  `project-newpage-esc`, `project-newpage-locked`, `dialog-options`, `dialog-options-light`,
  `dialog-options-tab-<name>`, `map-options-cycle`, `map-options-ctrltab`, `dialog-about`, `dialog-tip`,
  `dialog-message`, `dialog-error`, `dialog-prompt`, `dialog-listpick`, `map-tabs`, `map-tab-focus`, `map-tab-press`,
  `map-message-tab`, `map-key-rail`, `map-find-command`, `map-find-command-list`, `map-log`, `map-quit-tabs`,
  `project-close-*`, `help-index`, `help-page`, `help-search`, `help-links`, `help-f1-start`, `map-help-quick`.
- `--check menus` (`start-menubar`) prints the menu bar's items and keys. `--check keymap` (`start-keymap`) checks the
  default keys (SHL-128 to SHL-130). The Keyboard shortcuts tab: `dialog-options-tab-shortcuts` (and `-light`),
  `dialog-options-shortcuts-<case>` (search, searchkey, record, conflict, usehere, fixed, reserved, altgr, twokey, remove,
  reset); the keymap in the window: `map-keys-bind`, `map-keys-altgr`, `map-keys-field`, `map-keys-sequence`,
  `map-keys-unbound`.
- The window test (`tools/sdl_window_test.py`) checks a real window that never takes the focus.

## Open questions

- CONTROLS.md ("New page and start page", "The Options menu and the Program options window") describes a New page with
  two screens (cards, then settings), seven options tabs and "Properties (Ctrl+M)". The code has the cards on the start
  page, nine tabs, and Ctrl+M for View > Panels > Log. Which text should change?
- The 4.5:1 contrast rule has a function (`contrast()`) but the code does not show a test that checks every accent.
- The status messages "Sent the feedback. Thank you." and "Thank you" in the feedback dialog may conflict with the "no
  praise" rule of PRINCIPLES.md. It is not clear whether the lint baseline accepts them.
- macOS: Cmd+H is the system's Hide, which takes it before the window, so View > Zoom > Fit map (Ctrl+H elsewhere) has no
  default key there. Should Fit map get another key on macOS? (Not checked on a Mac.)
- `kRecentMenu` (15) is the menu's length. The start page and the quick open show all 50. The code does not say whether
  50 is a limit by design.
