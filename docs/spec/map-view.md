# Map view

The Map workspace's frame: the camera, the mouse and the keys, the modes and tools, the minimap, undo and redo, and the
pages that change the map as a whole (map properties, players and forces, map strings, resize). The things that the
tools edit are in [map-objects.md](map-objects.md) and [terrain.md](terrain.md).

## Purpose and users

The map view is where every mapper spends most of the time. Classic mappers need the camera and the modes to feel like
the editors they know (SCMDraft, StarEdit keys where they fit). EUD mappers need a fast, exact view and undo they can
trust for large edits. Modders need the pages to follow the map's own data (a mod's colors and races).

The view is portable: the core (`apps/editor/core`) holds the rules and the SDL program (`apps/editor/sdl_*.inc`) only
translates events and shows windows.

## Behavior

### Modes and tools

- VIEW-1: There are eight modes, in this order in the mode bar: Terrain, Units, Doodads, Sprites, Locations, Notes (OBJ-127), Elements (TRG-348, only in an EUD project), Map layers.
  Map layers shows only for some maps (OBJ-109).
  A click picks the mode on the release, while the mouse is still on the segment. The segment shows an icon and a
  name, or the icon alone when the names do not fit.
- VIEW-2: Ctrl+T, Ctrl+U, Ctrl+G, Ctrl+R and Ctrl+L pick Terrain, Units, Doodads, Sprites and Locations mode, and Shift+D
  picks Notes mode, Shift+E Elements mode. They work in the Map workspace only.
- VIEW-3: Each mode has its own tools. Terrain: Brush, Spray, Fill (Replace is a tool in the code with no strip button;
  Fill with Shift does the same), Select, Line, Contour, Polygon, Jumble, Erase,
  Rectangle, Filled rectangle, Ellipse, Filled ellipse, Diamond, Filled diamond, Bridge, Ramp, Magic wand, Edges, Move, Lasso,
  Paint fog, Erase fog. Units: Place or select, Spray, Replace, Fill, Erase. Doodads: Place, Spray, Fill, Erase.
  Sprites: Place, Spray, Erase. Locations: Select, Erase. Notes: OBJ-129. Map layers: Move layer.
- VIEW-4: V, B, A and F pick the tools Select, Brush (place), Spray and Fill. E picks Erase in every mode.
- VIEW-5: Terrain mode has four kinds, in this order: Isometric, Rectangle, Tile, Custom. Ctrl+Alt+T goes to the next one.
- VIEW-6: View > Map content shows or hides a kind of object (terrain, doodads, sprites, units, map revealers, creep, protected
  terrain); locations have View > Show locations (off by default). A click in a mode whose kind is hidden edits
  nothing and the status bar says so.
- VIEW-7: A press that is an undo step (a stroke) ends where it is when the mode or the tab changes. The step is kept.
- VIEW-8: Terrain is edited on the map only. A tool that paints where it is pressed does nothing outside the map and the
  status bar says so. The selection tools and the shapes may start outside it. To have terrain outside the map, paint
  on a layer and move the layer.
- VIEW-9: Each mode's palette is in the side bar or in a floating window (View > Panels > Floating palettes). Its search box has the
  cue "Search <things>" (terrains, units, doodads, locations, sprites, layers). Q opens the quick picker of the mode's
  items.
- VIEW-10: Holding Space on the map opens the pie palette (the mouse only) in Units, Doodads and Sprites mode, and in
  Terrain mode while Custom is on. Letting go over an item picks it;
  letting go in the middle changes nothing. In modes where Space is not a palette, Ctrl+Space is the overview.

### Mouse

- VIEW-11: The left button uses the tool. The right button never moves the map; the left one only at the view's edge
  (VIEW-132).
- VIEW-132: A drag at the edge of the view scrolls the map: a drag of units, doodads, sprites, locations or selected
  terrain, a new location or a location's new size, and a selection box. In the 28 pixels (96-dpi) at an edge, or past
  it, the map moves that way while the mouse is held there, also when it stands still: 15 times the distance into the
  zone, in screen pixels a second, at most 1800. It stops at the map's edge. A press near an edge does not scroll until
  the mouse was away from that edge. A paint or erase stroke never scrolls the map.
- VIEW-12: While you place, paste or paint, a right click stops it and goes back to Select. In Terrain mode's Tile and
  Custom it also clears the picked tiles, as Esc does; V and the Select button keep them. In Select, a right click opens
  the map's menu; the thing under the mouse is selected first when it is not selected.
- VIEW-13: The middle button held moves the map. With Options > Middle button hold > Pan map, the camera moves
  toward the mouse, faster the farther the mouse is from where the button went down, with no move inside 8 pixels
  (speed is 6 times the distance beyond that, in screen pixels a second). With Drag map (the default value), the map follows the mouse.
- VIEW-14: Alt+click is the pipette: the item under the mouse becomes the pick (terrain, tile, unit kind and player,
  doodad; in Locations mode a copy to paste). On two or more units it opens the stack list.
- VIEW-15: Esc works in steps. First it stops a trigger value's selection on the map (TRG-135), then a stroke or a
  shape, then it goes back to Select with nothing picked, and in Select it clears the selection. A stroke ended by Esc
  is one undo step.
- VIEW-16: A held Spray tool sprays once on the click, then after 0.3 seconds again and each 0.15 seconds, always at
  the same rate. A drag sprays along its way, once for each brush radius. The press and hold is one undo step.
- VIEW-17: The cursor shows resize arrows on the edges and corners of the selected location, the move cursor over a
  selected object that a press would move, and the paint bucket while a click would fill.
- VIEW-18: The number row picks the player (1 to 0 are Players 1 to 10, - and = are 11 and 12) by the key's place on the
  keyboard, for any layout. In Terrain mode these keys pick the palette's terrain. A key does nothing while a text
  field has the keyboard.
- VIEW-19: Alt+wheel changes the active brush by one size (the sizes of the size list). With a doodad picked and no spray,
  it picks the next or previous doodad. In Terrain mode with no brush, it gives the tile under the mouse its next or
  previous variation. Otherwise it does nothing; Alt+wheel never zooms.
- VIEW-77: While a trigger's value is selected on the map (TRG-135), a card at the top of the map names the value and
  its block, with Cancel. Only the camera works: the wheel, the middle button, the minimap, the arrows (they move the
  view) and the zoom keys. The tools, the edit keys and the mode, player and tool keys do nothing; the map's edit, mode
  and player commands are gray. The cursor is the hand over what a click selects, else No. A right click stops the
  pick, as Esc.
- VIEW-78: The map's menu has Copy position in every mode (not Map layers): the menu's map point in pixels as "x, y"
  (on a unit: the unit's place). With more than one unit, doodad or sprite selected in its mode, it copies the place
  of each, one "x, y" for each line. The status bar says what was copied.

- VIEW-79: What the map shows (View > Map content, and Map content on the Display card): Terrain, Doodads, Sprites, Units,
  Start locations, Unit warnings (OBJ-121), Locations, Notes (OBJ-127), all on by default. Start locations off: the start locations are not drawn or picked
  (as Map revealers). Locations on: the locations show in every mode (View > Show locations); off: only in Locations
  mode. The View menu's overlays submenu and the card are named Display.
- VIEW-131: Each map has its own display: the overlays, the ranges, the fog's player, the grid with its size, and Map
  content. A change in one map leaves the other open maps as they are. The map opens again with the display that it had,
  from its file on this computer (`Maps` beside the settings file, `Display`), never from the map file. A map with none
  yet, and a new map, start with the display used last. While the user follows a person (SVC-128), that person's display
  is not saved as the map's. The graphics, the animations and the overlays' colors and transparency are the same for all maps.

- VIEW-81: A floating palette window or a floating card (Display, Symmetry options, Mining simulation, Rush distance, Measure) may
  go partly off the screen (a card: partly out of the map's area, in the window) where the user moves it. Its top and 96 px
  of its width (its strip or header) stay on the screen, so the mouse can always take it again. A palette window that
  opens (or comes back) is on the screen whole, as far as it fits; a card keeps its place, and a smaller window moves
  it in only that far.
- VIEW-82: Program options > Overlays has Transparency (0 to 100 % in steps of 5, 80 % by default), for the terrain
  overlays, their tint in the palettes and the unit collision boxes. 0 % is solid and 100 % is invisible. At 60 % each
  overlay has its own opacity (most are 56 to 62 % see-through; Walkable ground, Sight-blocking ground and the collision boxes are more
  solid). Between these points the opacity changes evenly. A value of 0.9.7 (0 to 90 % more see-through than the own
  opacity) gives the same look on this scale, to the nearest step. Each overlay color can also be No color: the
  places with that color have no tint on the map and in the palettes, the others keep theirs, and Display has no dot for it. Beside each color is
  its own transparency: it follows Transparency until the user sets a different value, and again when it is set to the same value.
  The Display card has the slider Transparency too, and a settings button in its header that opens Program options > Overlays.

### Camera and zoom

- VIEW-20: The camera stays near the map: at most half a view past each edge. A map smaller than the view keeps its
  middle in the view. Terrain of layers outside the map and the new rectangle of Resize map widen this box.
- VIEW-21: The wheel zooms at the mouse, 1.2 times for each notch. Ctrl+wheel zooms too. The map point under the mouse
  stays under it. Zoom is from 1/16 to 16 times.
- VIEW-22: Ctrl++ and Ctrl+- (and + and - on the number pad) zoom 1.25 times in and 0.8 times out around the middle of the
  view.
- VIEW-23: A trackpad's two-finger scroll moves the map and a pinch zooms. Alt+pinch changes the brush. A macOS smart zoom
  goes in two times, and again goes back.
- VIEW-24: With Smooth zoom on (the default value) the zoom glides to its goal (about a tenth of a second); more notches
  move the goal on. Off, and in snapshots and tests, the zoom is at its goal at once.
- VIEW-25: Fit map (Ctrl+H) shows the whole map with its middle in the view's middle, at most 4 times. Opening a map fits it
  at once; if the view has no size yet, the fit waits for it.
- VIEW-26: Actual size (Ctrl+0) is zoom 1, around the middle of the view.
- VIEW-27: A jump to a place (a unit in the list, a location, a click on the minimap, Fit map, Actual size, the overview)
  glides there in about a fifth of a second. With Smooth pan off, and in tests, the view is there at once. A pan or
  a wheel zoom stops a glide.
- VIEW-28: Arrow keys with nothing selected to move scroll the map by 64 screen pixels for each press.
- VIEW-29: Ctrl+Space (or Space where it is no palette) held shows the whole map with an outline at the mouse. Letting go puts
  that place in the middle of the view at the old zoom. With a mouse that did not move, the old view comes back.
- VIEW-30: In-game view (Ctrl+Shift+G, experimental) zooms to the part of the map that the game shows: 640 by 480 pixels
  with SD graphics, 853 by 480 with HD, 960 by 540 on a Cosmonarchy map. Any other zoom ends it, and its check in
  the View menu goes. A pan does not end it. The game's console covers the bottom part: the picture of
  the race of the player that new units go to (Terran when the map leaves the race open), read from the user's StarCraft
  and never part of StarDraft: with HD graphics the left, right and center parts in `HD2\game\consoles\<race>`, with SD
  graphics `SD\game\tconsole.DDS`, `pconsole.DDS`, `zconsole.DDS`. An install from before Remastered has
  `game\tconsole.pcx` (and `p`, `z`) in place of them. An install with none of these gives three plain blocks.
  A Cosmonarchy map shows the mod's widescreen console (`game\tconsole_ws.pcx`), Askosi's and Bloodsummon's too.
- VIEW-31: The grid is off by default. Its cell is 32 by 32 pixels at first. View > Grid offers fixed sizes (Ctrl+K and a
  digit) and Custom: width and height 1 to 8192, offsets 0 to 8191. G shows or hides it.
- VIEW-32: View > Map only (F11) shows the map in the whole window with every other pane and the menus hidden. Floating
  cards stay. Esc also ends it, but only when Esc has nothing else to do on the map (VIEW-15). It ends when the workspace or
  the tab changes. The map's middle stays where it was in the view.

### Minimap

- VIEW-33: The minimap shows the map fitted and centered, one pixel for each tile, with units as dots in the players'
  colors and the view as a tinted box.
- VIEW-34: A click on the minimap glides the view there. A drag moves the view at once. A right click opens the dock's
  menu. Alt+click makes a ping for the others in a shared session.
- VIEW-35: The arrow keys on the focused minimap move the view by a quarter of its size. The minimap is one Tab stop.
- VIEW-36: View > Panels > Minimap shows or hides it. It is shown by default.

### Undo and redo

- VIEW-37: Ctrl+Z undoes and Ctrl+Y or Ctrl+Shift+Z redoes in the workspace that shows: Data, Triggers, AI scripts, the
  Assets media lists, else the map. Each has its own steps.
- VIEW-103: Undo or Redo with its shortcut held down goes on, one step at a time: the first step at the press, the second
  after 500 ms, then one step each 150 ms, counted from the end of the step before. The release stops it at once, also
  when a step is slow. Another key, or Shift pressed or released, stops it too.
- VIEW-38: The map keeps up to 100000 steps or 2 GB of section data. A step shares every section that did not change from
  the step before, so a step costs only what it changed. The oldest steps go first; the newest one always stays.
- VIEW-39: A stroke (a paint, spray, place or paste that the mouse button holds) is one undo step. A stroke that changed
  nothing leaves no step.
- VIEW-40: Undo and redo do nothing during a stroke; the status bar asks to release the mouse button.
- VIEW-41: A new edit clears the redo steps.
- VIEW-42: Text typed on a map page is a step of its own, closed when Undo runs; Undo takes it back.
- VIEW-43: After an undo or redo, the map is modified unless it is the state of its last save or open. The status bar names
  the step ("Undo: Add 3 units"), or says how many steps.
- VIEW-44: Edit > History > Undo history (Ctrl+Shift+H) lists the steps under the Undo icon, newest first, with the current place
  checked. A pick undoes or redoes every step to it at once, with one reload. It shows at most 300 steps on each side.
- VIEW-45: A step's name comes from the sections that changed: "Move a string", "Change the map size", "Change the
  tileset", "Change the terrain (%d tiles)", "Add 3 units", "Delete 1 doodad", "Move 2 sprites", "Change 1 location",
  "Change the players and forces", "Change triggers", "Change the fog of war", "Protect the terrain (%d tiles)", and
  "Change the map" when none fits. Edits have no name text at their call site.
- VIEW-46: In a shared session, an undo keeps the terrain cells that the others changed.
- VIEW-47: A step that changes archive files (layers, sound files, notes) holds those files too, so undo restores them.

### Map history and seeds

- VIEW-96: A map can keep a history: a log of its edits in the map's own file (FMT-94). It is off by default and set for
  each map (`Editor::setKeepHistory`) in Map properties > History: Keep history, with the number of entries and what they take in the
  file, and Clear history, which begins it again. Off, it says what a history is. On, it also says that the history is in the map file and that File > Export leaves it out, what a
  history includes and does not (VIEW-83), and Map history and Show timeline open the
  window (VIEW-89) and the Map workspace with the strip (VIEW-91). Off and Clear ask first when there are entries, and so does on when the file has a history that this
  version cannot read. It starts with the map as it is when it goes on. Off removes the entries; the
  next save writes a file without them. A protected map and a `.chk` file cannot keep one.
- VIEW-83: An entry is one undo step that changed the size, the tileset, the terrain (ISOM, MTXM, TILE), the units, the
  doodads, the sprites, the locations with their names, the fog of war, the protected tiles or the map layers. A step
  that changes only other data (triggers, map properties, texts, sounds, EUD project files) makes no entry, and the
  history never changes that data.
- VIEW-84: An entry holds the values from before the edit, not the tool that made it. So the way back does not depend on
  a tool's algorithm, and each earlier state comes back byte for byte in the sections that the history covers. A
  location's name goes back into the string that it had; when another field uses that string now with another text, the
  name gets another string. Locations that had one string for their names get one again.
- VIEW-85: The history is one line of entries with no branches. Undo takes the last entries out and Redo puts them back; a
  new edit after an undo drops the entries that the undo took out.
- VIEW-86: An older state has two commands. Restore to this point asks first, then gives the map the state after an entry (or at
  the start). It is one undo step and one new entry at the end: the later entries stay. Save as new map asks for a file and
  writes the state to it, as File > Export does; the new map opens in a tab, and this map does not change. An older state is only looked at until one of the two is chosen.
- VIEW-87: When the map file opens and what the history covers is not as at its last save, another program changed it:
  one entry "Changed in another program" holds the difference, and the way back goes on past it. When the map's layers
  then go because they are of the map before that change, they go from the newest state too, with no entry. When the
  open map loads again (SHL-148) and its file has no history now, it keeps the one that it had.
- VIEW-88: Each random edit of the map (the sprays, Jumble, the fills with several picks, new variants, Remix, Decorate,
  random mineral fields, the next one of several picks, the tile variants of the isometric tools) takes a seed from
  `Editor::nextSeed`: the map's seed mixed with the number of the seeds taken before. The same map seed and the same
  edits give the same map, on every system. The program gives each map a random seed when it opens; a map with a
  history keeps its seed and its count, and each entry says which seeds its edit took. Pictures that move (sprites, Immersive
  mode) and the creep that the view draws are not edits and take none.
- VIEW-89: Edit > Map history shows the entries, the newest first, with their numbers and times, and a picture of the map
  after the chosen one (the terrain, units and start locations, as the minimap has them). Restore to this point (Enter) is gray on the newest entry and in a shared session. Save as new map
  closes the window. For a map that keeps none, the window says what a history is and has Keep history. Participants of a shared map have no Map history.
- VIEW-90: An entry, and the start, can have a name of the user's: a snapshot. The name goes into the map's file with its
  entry. Naming is no undo step, but the map counts as modified. An undo takes the name out with its entry, and Redo
  brings it back. A right click on the entry (in the window, on the timeline) names it, F2 does in the window; an empty
  name removes the name.
- VIEW-91: View > Panels > Timeline shows the map's history as a strip under the map: Go to start, Play, the speed, a track with a mark for each
  named snapshot, and the newest edit of the state that shows with its number and time. A map that keeps its history has
  the strip until the user hides it (one setting for all maps); the history goes on without it. Timeline at the right end of the Log's bar
  does the same as View > Panels > Timeline. Both only show and hide the strip: for a map that keeps none, it says what a history is and has Keep history, which
  begins one. A protected map, a
  `.chk` file and a map with a history of a newer version say why it cannot. The strip's menu has Map history. While an earlier state shows, the strip has Save as new map and Restore to this point (on a narrow strip only
  the second one; the menu has both). In Map only it shows from the first earlier state on. It is gray over a live game, a trigger
  value's pick, Resize map and the Decorate options, and participants of a shared map have none.
- VIEW-92: A drag on the track, the wheel over it, Left, Right and Home show the map as it was after an entry, in the map
  view and on the minimap, with the size and the tileset of then. Only the drawing changes: a save, Export and Build take
  the map as it is now. Meanwhile the view moves as usual, the map takes no edit, the commands of the map's tools, Unit
  list and Check pathing are gray, and a click on the map or an edit in the Layers panel only says that a restore is
  needed. The track's right end, End, Esc, another tab or workspace and each new entry show the map as it is now again (in
  a shared session the entries of the others do not). The first way back over a long history takes some frames, and each
  shows the map of the place that it came to; after it each state shows at once.
- VIEW-93: Play goes from the state that shows to the newest one, then the map as it is now shows. From the newest state it
  begins at the start. Go to start shows the start of the history and pauses a playback. Space does the same as Play and Pause while an earlier state shows or the strip has the keyboard.
  An entry has 0.25 seconds at speed 1, and a speed is 0.5 to 64. Until the user picks one, it is the lowest speed of 1 or
  more that takes at most 75 seconds. A drag on the track holds the playback until the release.
- VIEW-94: The strip's menu > Immersive mode is the playback's own. Until the user picks, it is as the
  program's Immersive mode, on or off. It changes the playback and its video only, not the edits. With it on, the playback shows each entry with the sounds and effects of the edit. An entry that
  changed 12 tiles or more, but no doodad, size or tileset, comes as the brush laid it: a stroke
  in the steps and the direction that it was painted in (FMT-94). A change with no such record (a fill, a paste, one dab, a
  history from before the record) comes from one end to the other, with a front in the shape of the isometric brush. It
  has 1 to 4 times the time of VIEW-93 by the number of its tiles. An entry with less than 40 ms comes at once, and at
  more than 50 entries a second some are passed over. The strip's menu > Natural isometric edges (on by default): while a
  stroke of the isometric brush comes, the part that is there has the borders that the brush makes. Its last step has the
  edit's own tiles.
- VIEW-97: The strip's menu > Follow edits (off by default): while the timeline plays, the view glides to the changes of the
  last 1.3 seconds, near enough to see them, and stays while they are in it. A pan or zoom by the user stops it until the
  next Play.
- VIEW-98: The strip's menu > Export video (Windows) writes the playback from the start to the newest state to an MP4 file:
  1920 x 1080, 60 pictures a second, at the strip's speed, with the sounds when the strip's Immersive mode is on. It shows the part of
  the map that the view shows; with Follow edits it starts and ends with the whole map. Cancel leaves no file, and a file
  with the same name stays as it was until the video is complete.
- VIEW-99: With units, doodads, sprites or locations selected, the selection bar at the bottom of the map has their
  actions: the owner (units), Properties, Duplicate, Copy, Select same type (units), Simulate combat (two or more units, not on
  a Cosmonarchy map), Delete. With a copy on the mouse that
  can turn: Turn, the two mirrors, Cancel. Each button runs the menus' command. It hides while a drag goes on, a tool
  places, a live game or an earlier state shows, and in a view that is too small. View > Panels > Selection bar turns it off.
- VIEW-100: A unit shows its states (Unit properties, the Inspector): burrowed in the ground, a lifted building in the air, cloaked half
  see-through and bent (so that it can still be seen), hallucinated in the game's blue. While Animate units is on, a change of
  the state plays the game's own animation; a unit that has the state when it first shows is there at once.
- VIEW-101: A door or a trap (a unit's sprite, or its doodad) is shown as the game shows it at the start: a disabled door is open, another
  door is closed, and a trap is in the wall or the floor, disabled or not. A door's change plays the game's animation. Test: `map-sprite-trap`.
- VIEW-102: The map's right-click menu is short: the clipboard, what changes the selection, then Select (every way to select), Copy
  as (Terrain, a location: Copy position with the other texts), Unit vision and ranges and Symmetry as submenus, then the thing under the
  mouse with Properties at the end. A location's Elevations are a submenu. An item that never works in the mode is not there.
- VIEW-95: A right click on the track, or on the map while it shows an earlier state, has that state's commands: the name,
  Restore to this point and Save as new map (VIEW-86), and Map history with that entry chosen.

### Map properties, players and forces

- VIEW-48: The Map properties page edits the scenario's title and description, the tileset, the size and where the content
  goes. A title or description is an edit of SPRP. A pick in the tileset list goes into the map at once (the size
  stays, one undo step). The size changes through Resize map or Crop or extend.
- VIEW-49: The sizes that the page offers are 64, 96, 128, 192 and 256. A typed size is 16 to 256. The size and tileset
  change is one undo step (`Editor::resizeMap`).
- VIEW-50: `resizeMap` accepts 16 to 1024 tiles, and needs the map's ISOM data. The shift is made even in x, and x/2 plus y
  even, so that terrain corners stay corners. What is outside the new map goes: units, doodads, sprites. Locations
  and the protected tiles move with the map.
- VIEW-51: A new tileset gives each terrain the one with the same name, else the one with the same role, else the fill
  terrain. Doodads that the new tileset does not have go. New ground gets the fill terrain.
- VIEW-52: Resize map (Edit > Resize map, Ctrl+Shift+R) shows a rectangle over the map with 8 handles. A drag in it moves
  the content. Enter makes the change as one undo step. Esc leaves. What is outside the rectangle is dim.
- VIEW-53: In Crop or extend, the rectangle keeps at least 2 tiles of the map in each direction, and the arrow keys move
  it 2 tiles. In the on-map Resize mode, each side is 16 to 256 tiles, and Enter and Esc are its only keys.
- VIEW-54: Resize mode ends when the map changes in another way (undo, another tab) or the workspace is not the map's.
  It does not start in a shared map: the status bar says the size cannot change while the session is open.
- VIEW-55: Crop or extend (Map properties) is the same change on a picture of the map. The picture shows the map after the
  change, made by `resizeMap` on a copy at most every 120 ms. The change takes that copy's map, so what OK makes is
  what the preview showed. The facts under the fields name what is deleted.
- VIEW-56: The Players page has twelve players. Players 1 to 8 have type, race, force and color; Players 9 to 12 have type
  and race only. There are four forces, each with a name (a map string) and four flags: Random start, Allies,
  Allied victory, Shared vision. A line under them says that StarCraft uses the force settings only in Use Map Settings
  games: in Melee it ignores them.
- VIEW-57: A player's type and race show a number that has no name as Unknown with its number, and keep it. The game sets
  the values "(game)" while it runs.
- VIEW-58: A player's color is a number of COLR (or CRGB when the map has it), Random, Player's choice or a custom RGB
  (the game uses it only in multiplayer games). A Cosmonarchy map offers the mod's colors and races. In an EUD project the
  list ends with More colors, which opens a pop-out with the colors of the game's palette that are the same on every tileset
  (numbers 14 to 199, no two that look the same): the game's own player colors first, in its order, then the others by family. The picked color is kept as a custom RGB, so undo, the map
  view and shared maps work as for other colors, and Build gives it with EUD (PRJ-130).
- VIEW-59: A save writes the game's slots (OWNR) as the page shows them, except that a Computer player with no units and no
  start location is Inactive (its type stays in IOWN).
- VIEW-60: The page lists what StarCraft needs to start: at least two players, at least one human, a start location for
  each player that owns units, and at least two start locations.
- VIEW-61: Before a save, a map that StarCraft would refuse for start locations asks: Place them, Save anyway or Cancel
  (with "do not ask again"). Place them is one undo step: for each player with units and no start location, one near
  the middle of the units, then more until the map has two.
- VIEW-62: A change to players or forces is one undo step.

### Map strings and pages

- VIEW-63: Data > Strings of a classic map lists the string table with each string's id, text and use count. Search and
  filters (all, used, unused, same text) narrow it.
- VIEW-64: Moving a string (drag, Alt+Up, Alt+Down) gives it a new id and every use in the map follows it. It is one
  undo step.
- VIEW-65: Delete works only on a string that nothing uses. Add puts a new string in the first empty id that nothing uses,
  else after the last. Each is one undo step.
- VIEW-66: The uses of the selected string show in the References sidebar; a click opens the use's page.
- VIEW-67: A map page that has Apply and Revert shows a dot while it has changes that are not applied. Apply puts them in as
  one undo step. Pages with no bar put each change in at once.

### Recolor, Immersive mode

- VIEW-68: Tools > Cosmonarchy > Recolor preview is a tool window. The map shows the recolor while the window is open or
  Keep recolor preview is on. Export map image pauses it, so the picture has the map's own colors.
- VIEW-69: Immersive mode (also called Fun mode in code) is off by default (Program options > Appearance). A build with `STARDRAFT_IMMERSIVE=OFF` has no option.
- VIEW-70: With Immersive mode on, edits give feedback: painted terrain plays a sound by its terrain kind and throws tile
  shards, a placed unit thuds and says its ready sound, a delete puffs. Program options has its strength, Low to Max (a slider while the mode is on;
  setting ImmersiveLevel, 1 to 4, default 4): the loudness, the number of shards and the size of the pops. A placed doodad and
  an edit of 80 tiles or more shake the view at Max only. The timeline's playback has the same strength.
- VIEW-71: Immersive mode finds edits by comparing the map with the copy of the last frame. A map that is read anew (open,
  undo, redo) or another tab only takes a new copy and makes no feedback. Tests play no sound.

### Edited graphics (an EUD project's .dat edits)

- VIEW-72: In an EUD project, View > Graphics > Edited graphics shows the units with the project's units.dat, flingy.dat,
  sprites.dat and images.dat edits: image, subunit, facing (Unit Direction), draw function, remapping, iscript (first
  frame, overlays, idle) and selection circle. The item shows only in a project. The default value is on when the edits
  change one of these values, else off. The user's choice is kept for each project in the user's settings, not in the
  project file. It is separate from the Build option New graphics for preplaced units.
- VIEW-73: A unit that the game makes before the edits run, and that the remake code does not make (the Build option is
  off, or a case of PRJ-51), keeps the game's graphics on the map while Edited graphics is on: image, draw function,
  script, facing and selection circle. When the edits change the look of its type, it has an "old graphics" marker at
  the top right of its box, at a zoom of 50% or more. The status bar says why while the mouse is on the marker.
- VIEW-74: Map sprites (THG2) and the doodads' sprites always show the game's graphics.
- VIEW-75: Edited graphics changes no placement rule, size check or snap. Placement uses the game's units.dat.
- VIEW-76: An edit of a value that does not change graphics (hit points) does not reload images or restart
  animations. The key is the values of the VIEW-72 fields only.

## Invariants

- Every edit of the map is one undo step, or part of one stroke. Undo and redo never run in a stroke.
- The camera never goes more than half a view past the map (or the extended box of VIEW-20).
- A zoom or a jump never changes the map.
- The map view only changes the map through the Editor; the mouse code holds no map data of its own.
- A mode or tab change cannot leave a stroke open.
- The tests and snapshots have no glide, no sound and no mouse of the user: they never drive the user's desktop.

## Deliberate tradeoffs

- The right button is for clicks (stop, menu); only the middle button moves the map. This avoids moving the map by mistake
  when a menu is meant (2026-10-15).
- Alt+wheel never zooms. It is the brush's key, so a wheel with Alt held must not change the zoom in the middle of a stroke.
- Undo waits for the end of a stroke in place of cutting it, so a step is never half of an edit.
- The map's history holds old values and not actions: larger, but a later version of a tool cannot break an old map's
  history (2026-12-22). It also holds a second copy of what it covers, to go on after another program's change.
- Undo names come from the map before and after, not from each call site, so a new edit has a name without extra text.
- The undo history is limited to 300 steps on each side in the list, because a name compares two map versions.
- Resize keeps the preview map for OK because the terrain core picks some tiles at random; a second run could differ.
- Immersive mode is off by default: it is for fun, not for work.
- Edited graphics shows the edits, not the first frame of the game: the "old graphics" marker is the cost (TRD-47).

## Non-goals

- No changes to the map keys (the number row, the mode and tool letters, R, M, the arrows): they are fixed keys
  (`core/keymap.inc`, SHL-129). The menu commands' keys change in Program options > Keyboard shortcuts.
- No undo across workspaces: each workspace has its own history.
- The map's history has no branches and does not merge maps.
- No 3D or tilted view.

## Code map

- Input and camera: `apps/editor/core/map_input.inc`, `map_commands.inc`, `map_edit_commands.inc`, `map_scene.inc`,
  `map_image.inc`, `apps/editor/sdl_main_view.inc`, `core/map_mod_mark.inc`.
- Select on map (VIEW-77): `apps/editor/core/map_pick.inc`, `apps/editor/sdl_map_pick.inc` (the card),
  `sdl_main_view.inc` (its keys), `sdl_menus.inc` (`mapPickBlocks`: the gray commands).
- Modes and tools: `core/modes.inc`, `views_modebar.inc`, `views_toolstrip.inc`, `views_palette.inc`, `palette_view.inc`,
  `palette_tools.inc`, `views_pick_pie.inc`, `views_quick_pick.inc`, `views_search.inc`.
- Minimap: `core/views_minimap.inc`.
- Each map's display (VIEW-131): `apps/editor/core/map_display.inc`, with the settings of `core/view_look.inc`.
- Undo: `src/editor.cpp` (pushUndo, undo, redo), `src/editor_history.cpp` (names), `core/undo_history.inc`,
  `apps/editor/sdl_history.inc`.
- Map history: `apps/editor/core/views_map_history.inc` (the window), `apps/editor/sdl_history.inc`,
  `apps/editor/core/views_timeline.inc` (the timeline and its playback), `apps/editor/sdl_timeline.inc` (its menus),
  `apps/editor/sdl_timeline_video.inc`, `include/stardraft/video_writer.h`, `src/video_writer.cpp` (its Export video),
  `include/stardraft/isom_lay.h`, `src/isom_lay.cpp` (the borders of a stroke while it comes),
  `include/stardraft/map_history.h`, `src/map_history.cpp` (the log and its file), `src/editor_map_history.cpp`
  (what it covers, restore, export, a state in the map's place: `HistoryLook`), `include/stardraft/history_walk.h`,
  `src/history_walk.cpp` (its states to and fro, a brush's order of an entry's tiles), `include/stardraft/edit_random.h`
  (the seeds' numbers).
- Pages: `core/views_map_props.inc`, `views_players.inc`, `views_color_pop.inc`, `views_map_strings.inc`, `views_resize.inc`,
  `map_resize_mode.inc`, `views_map_pages.inc`, `src/strings.cpp`.
- Recolor and Immersive mode: `core/views_recolor.inc`, `core/fun_mode.inc`.
- Edited graphics: `core/map_scene.inc` (syncMapUnitGraphics, spritesFor, the marker), `include/stardraft/dat_preview.h`,
  `src/dat_preview.cpp` (the fields and the graphics key), `src/sprites.cpp` (applyEdits, applyUnitEdits).

Other files of this area:

- `apps/editor/sdl_selection_bar.inc`: the selection bar (VIEW-99; the snapshot case `map-selection-bar`).
- `apps/editor/core/modes.inc`: the drags on the map, the tools of each mode and the layers.
- `apps/editor/core/palette_items.inc`: the palette's items (units, terrains, doodads, sprites) and the recent picks.
- `apps/editor/core/panel_state.inc`: each palette panel's own state.
- `apps/editor/core/names.inc`: the entries' names in the palette and the map.
- `apps/editor/core/app_state.inc`: the map tab's state (the palettes' values, the mode, the tool).
- `apps/editor/core/tool_hints.inc`: the key hints in the status bar.
- `apps/editor/core/undo_history.inc`: Edit > Undo history.
- `apps/editor/core/views_minimap.inc`: the minimap.
- `apps/editor/core/views_map_props.inc`: the Map properties page.
- `apps/editor/core/views_variations.inc`: the Variations strip in Terrain mode.
- `apps/editor/core/views_palette_float.inc`: the floating palettes' views.
- `apps/editor/core/views_panel_tabs.inc`: the panel tabs on each side of the window.
- `apps/editor/core/views_loading.inc`: the loading view while a map opens.
- `apps/editor/sdl_map_pages.inc`: the map pages on this system (Map properties, Players and forces).
- `apps/editor/sdl_palette_float.inc`: the floating palettes on this system.
- `apps/editor/sdl_palette_panels.inc`: the palette panels on this system.
- `apps/editor/sdl_panels.inc`: the Map workspace's side panels on this system.
- `apps/editor/sdl_pictures.inc`: the palette's pictures on this system.
- `apps/editor/sdl_symmetry_options.inc`: the symmetry options window.
- `src/previews.cpp`: the palette pictures of terrains and doodads, drawn on the CPU (SD or HD2 art).

## Tests

- `tools/tests/editor_test.cpp` (undo, resize, start locations, strings), `strings_test.cpp`, `new_map_test.cpp`.
- `tools/tests/map_history_test.cpp` (VIEW-83 to VIEW-88, VIEW-90, VIEW-94, VIEW-96: random edits with each tool, back and forward
  byte for byte, undo between, save and open, another program's change, the same seed twice, names, the walk and the look,
  a brush's order).
- `tools/tests/dat_preview_test.cpp` (VIEW-72, VIEW-76: the fields and the graphics key), `dat_test.cpp` (the selection
  circle and Unit Direction from the edits). Snapshot cases `map-edited-graphics-on`, `map-edited-graphics-off`,
  `map-edited-graphics-remake` (`--check editedgraphics`: the marker, the kept unit's graphics, no reload after a hit
  point edit).
- Snapshot cases (`tools/sdl_snapshots.py`): `map-wheel-zoom`, `map-wheel-smooth`, `map-trackpad-pan`,
  `map-trackpad-ctrl-zoom`, `map-pinch`, `map-brush-pinch`, `map-smartzoom`, `map-midpan`, `map-edge-drag` (VIEW-132), `map-key-esc`,
  `map-key-arrows`, `map-key-undo`, `map-undo-midstroke`, `map-undo-saved`, `map-undo-selection`, `map-undo-history`,
  `map-dialog-history`, `map-dialog-history-off`, `map-dialog-history-older`, `map-history`, `map-history-restore`,
  `map-history-restore-undo` (VIEW-89), `map-timeline`, `map-timeline-new`, `map-timeline-button`, `map-timeline-button-hide`, `map-timeline-forget`, `map-timeline-close`, `map-timeline-maponly`,
  `map-timeline-decorate` (VIEW-91), `map-timeline-past`, `map-timeline-drag`, `map-timeline-wheel`, `map-timeline-way`,
  `map-timeline-keys`, `map-timeline-esc`, `map-timeline-held`, `map-timeline-gray`, `map-timeline-layers`,
  `map-timeline-location-menu`, `map-timeline-hidden-location`, `map-timeline-tab`, `map-timeline-size` (VIEW-92),
  `map-timeline-play`, `map-timeline-start`, `map-timeline-start-play`, `map-timeline-pause`, `map-timeline-end`, `map-timeline-last`, `map-timeline-speed` (VIEW-93),
  `map-timeline-immersive`, `map-timeline-immersive-own`, `map-timeline-immersive-off`, `map-timeline-plain-edges`, `map-timeline-tileset` (VIEW-94), `map-timeline-follow`,
  `map-timeline-follow-left`, `map-timeline-follow-size` (VIEW-97), `map-timeline-video` (VIEW-98), `map-timeline-menu`, `map-timeline-map-menu`,
  `map-timeline-name`, `map-timeline-restore`, `map-timeline-restore-undo`, `map-timeline-restore-cancel`, `map-timeline-restore-new` (VIEW-90, VIEW-95), `map-file-watch-history`
  (VIEW-87),
  `map-props-typing-undo`, `map-player-keys`, `map-rclick-map`, `map-rclick-minimap`, `map-minimap-taller`,
  `map-dialog-resize`, `map-dialog-resize-drag`, `map-dialog-resize-keys`, `map-resize-apply`, `map-resize-undo`,
  `map-props-players`, `map-players-races`, `map-data-strings`, `map-save-start-dialog`, `map-save-start-place`,
  `map-save-start-anyway`, `map-save-start-cancel`, `map-mode-unselect`, `map-terrain-off-map`, `map-menu-copypos`
  (VIEW-78), `data-trig-pickunit-hidden` and `map-classictrig-pickloc-esc` (VIEW-15, VIEW-77).

## Open questions

- The page limit of 256 in the size field is lower than the 1024 that `resizeMap` accepts. The code does not say why.
