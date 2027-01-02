# StarDraft 2 changelog

StarDraft 2 is a combined map editor and EUD editor for StarCraft: Remastered, for Windows, macOS and Linux.

## 0.9.10

### Triggers and briefings

- Triggers: make your own effects from the images of the game. Open Elements and click New element > Effect. Blend images in layers, give each one a color, a place and a movement, and see the result as it plays, in HD or SD. The new actions Show an effect, Move an effect and Hide an effect use it in the game. Effects need EUD Turbo. A layer can repeat in a pattern: a ring, a cross, a fan, a spiral, a trail or an area (right-click the layer). Ready-made effects give you a start, also for scenery: a pond, a wake, rain, snow and shade. An effect can have sounds, and Show an effect in a direction turns it, for example the way that the hero looks.
- Elements: show a PNG or an animated GIF on the map, made from the game's own effects. In an EUD project, open Elements and drop a file there. Crop it, change its size and colors, and see it as the game shows it, in HD and SD. Select Pixelated for square pixels that look the same in both, for black (null) ground. The new actions Show a picture and Hide a picture use it. All pictures, effects and units of a map share the game's 2,500 sprites.
- AI scripts: Find a block (Ctrl+F) lists the labels and blocks of a script. Type a part of a label, unit or command, and press Enter to go to the block.
- EUD triggers: text menus. In Definitions, make a menu of up to 11 lines, and type and color the lines on a picture of the game screen. Each line has its own actions, and they run when a player clicks the line with the mouse. A line can also have conditions: while they are false, the line is gray and a click does nothing. Lines can use variables that all players share, such as a stock, and each player's own, such as their gold. New blocks: Show a text menu, Hide the text menu, Text menu open. The project needs EUD Turbo.
- Elements: a new tab of EUD projects for everything that a map shows over the game: texts, icons, menus with buttons, pictures and effects. Define an element one time, and triggers can show it as often as you want. Add triggers makes the triggers to start with. A bar shows how many of the game's 2,500 sprites your elements take, and menus that replace each other can share theirs: drag one on the other in the list.
- Elements on the map: in an EUD project, the map has a new mode, Elements (Shift+E). New element has ready-made elements: a menu, a question, a shop, buttons with icons, resources and a title. The mouse shows what a click puts on the map. Put texts, buttons, icons, boxes and pictures directly on the map, and see them as the game shows them. Texts, buttons, icons and boxes can also be fixed to the player's screen. They lag a little while the player scrolls. Elements on the map use sprites only while a player looks at them, so a map can have many more. Start in an element to add a part to it. A button can have one of the game's command icons, at the left of its text, over it or with no text. Drag to move them: they align to each other. Drag a corner to change the size, and change the text, the color and the frame in the Inspector, as for units and locations. The panel lists all elements by name with the sprites that each one uses, and has a search box. Preview them at map start, with the buttons off, or with the mouse over them. Shows in the Inspector sets when players see an element: at map start, while one of their units is at a location, or from a trigger with the new action Show an element at its place. Ready-made elements start fixed to the player's screen. Select a button to see what a click on it does, and to add an action. With no elements yet, the panel and the Elements tab show the ready-made ones as pictures to click, with a link to the help.
- EUD triggers: show texts, icons and menus on the map or at a fixed place of the screen, for all players or a different one for each: their own score, power or warning. Values stay up to date. Buttons have brackets or a frame and a hotkey, and light up under the mouse. New blocks: Show an element on the screen, Show an element on the map, Hide an element, Button clicked, Turn a button on or off, Set the text of a label.
- Import a project: the triggers of an EUD Editor 2 or 3 project come in as triggers with blocks, which you can edit in the Triggers workspace. Code that no block fits stays as epScript. The import also takes the map's own unit, weapon, upgrade and technology values, and its report lists what came in with a change.
- EUD triggers: Move a location to a point can keep the size of the location. New actions keep it. The actions that are in your maps work as before: they shrink the location to a point.
- EUD triggers, for advanced maps: new blocks write 1, 2 or 4 bytes in memory, read a byte or 2 bytes, and use an EPD in place of an address.
- EUD triggers: many If / else blocks inside each other no longer stop the program.
- EUD triggers: the checker finds a message in the middle of the screen inside Run local block. It desynced multiplayer games.
- EUD triggers: command cards. In Definitions, build a unit's 9 buttons on a picture of the command card: the icon, the tooltip with colors and values, the hotkey, and the actions that run for the player who clicks. Then select the unit types that show it. While a button's conditions are false, it is gray or hidden. A button can cost minerals, gas and energy, and its tooltip shows the cost. A button can also have a target: the player clicks a place or a unit, and then the actions run. A button can open a second card, and the game's own buttons, such as Move and Stop, can be on the card too. New blocks: Move a location to the target, Show a command card, Close the command card, Set a unit type's command card, Reset a unit type's command card, Command card open. The project needs EUD Turbo.
- EUD triggers: Refresh the buttons works in StarCraft: Remastered. Before, it had no effect.
- EUD triggers: texts with an effect. Show text with an effect makes a text fade in, type itself with a cursor, appear word by word, decode from random letters or flash in. While it shows, the text can shine, pulse, blink, or have a gradient or a rainbow that moves. Then it goes with an effect too. One block does all of it, for a title, a boss warning or a story. The selected block plays the effect. Hide text with an effect takes the text away earlier.
- EUD triggers: Survive deadly hit keeps a unit alive when a hit would kill it, and then runs your actions, for example for a boss with a second phase.
- EUD triggers: Remove unit collision lets a unit walk or fly through others, so waves do not get stuck.
- EUD triggers: Place unit at point puts a unit exactly where you select, also doors and traps.
- EUD triggers: Keep unit beside unit and Keep location beside unit hold a distance and a direction from a unit that moves, for example to show an effect in front of a hero.
- EUD triggers: Unit attack started, a new condition, is true once for each shot or hit of a unit.
- EUD triggers: Selection circle color makes the circles of one player's units green, yellow or red.
- EUD triggers: Move this unit teleports one unit to a location. With Move this unit and Give this unit, a unit can keep its orders, so a portal does not stop an army.
- EUD triggers: Change a unit's speed makes one unit slower or faster, from 10% to 800%, also units that walk.
- EUD triggers: Push this unit throws a unit back or lets it dash. Walls, cliffs, buildings and other units stop it.
- EUD triggers: Block unit attacks stops the attacks and spells of one unit, for a stun or a safe zone. The unit can still move.
- EUD triggers: Custom unit color gives one unit any of the player colors, for example to show a hero. Change a unit's color now also colors the turret of tanks and Goliaths.
- EUD triggers: each player can see another leaderboard of kills, resources or score.
- EUD triggers: Set alliance for own units makes the units of one player enemies, so they attack each other, or allies again.
- EUD triggers: Single victory ends the game for one player who wins, and the others play on, for example in a race.
- EUD triggers: Computer target priority sets which unit type computer players attack first or last.
- EUD triggers: Tile state, a new condition, checks if the ground at a location or a point is walkable or buildable.
- EUD triggers: Chat open, a new condition, checks if a player's chat is open or not open. Chat open on this computer does the same for what one player sees, without the network.
- EUD triggers: Key held and Mouse button held stay true while a player holds the key or button in a multiplayer game. Before, they could be false for moments.
- EUD projects: many more player colors. In Map properties > Players and forces, select More colors at a player's color. The colors look the same on every tileset, in HD and SD.
- EUD triggers: Change player color gives a player one of these colors during the game. Change a unit's color then shows one unit in any player's color.
- Briefing: a sound of Play sound or Transmission has a play button, as in triggers.
- Briefing: the times below a long timeline no longer cover each other. A last text that stays for hours no longer makes the other blocks too small to see.
- Triggers: the warning icon of a condition or an action no longer covers its text.
- Triggers: when an update adds a choice to a list of a condition or an action, the choice has a dot until you use it.
- Code panes: Ctrl+wheel changes the text size, and Ctrl+0 resets it.
- EUD triggers: to select an item of a list works the same in every block and in texts. The box suggests variables and the current player while you type the item, for example in scores[0]. Before, Change a variable had a plain text box. "the current player" now also works there.
- EUD triggers: a player array asks which player in every block: the current player, Player 1 to Player 8, or a number or expression. Before, Change a variable always used the current player, and each block had its own list.
- Dynamic triggers: calculations and conditions with variables give the correct result. Before, products, differences, comparisons, "and" and "or", loops in conditions, and amounts from a variable were often wrong.
- Dynamic triggers: a number divided by 0 is 0. Before, the program stopped in the game.
- EUD triggers: an order to a dead unit, or to a variable with no unit, does nothing. Before, an order could bring a dying unit back.
- EUD triggers: Cloak and Decloak work in Order one unit.
- EUD triggers: Wait is no longer in the list, because the actions after it never waited in an EUD trigger. Use a timer. Maps with a Wait keep it, and Transmission has a warning about this.
- Data, in an EUD project: a value that crashes the game together with others now says so, for example a bullet's animation script on a unit. Units that cannot move or attack, and images that do not show, have a warning. The text is under the value, and in the log of Build.
- Classic triggers: Ctrl+click adds a trigger to the selection. Before, the first trigger was no longer selected.
- EUD projects: StarDraft finds the cause of an EUD error. Click Edit > Triggers > Find EUD error and type the code from StarCraft's message. StarDraft lists the blocks that can cause it, the most probable first, and a click shows the block. With Debug mode on, StarDraft also finds the block by itself (Windows): keep StarDraft open and play the map, and when the game stops, StarDraft shows the block with the error on it. The checker also warns about an address that the game does not permit.
- EUD projects: Debug mode also helps with EUD errors. When a block calculates a wrong address, player number or unit type, a message in the game names the trigger and the block, and the game does not stop there.
- EUD projects: the Project page has one option, Debug mode, in place of Debug build and Trace build. It is the same as the bug button beside Build.

### Map

- Mirror (M) on copied tiles and on custom terrain also mirrors the picture of each tile, so edges such as those of Solar Array fit. Before, only the places of the tiles were mirrored.
- F5 switches the map between HD and SD graphics, as in the game. Start mod now has the key Ctrl+F5.
- Water and lava move as in the game, in SD, HD2, HD and Carbot. View > Graphics > Animate water and lava turns this off. Exported pictures stay still.
- HD graphics: buildings such as the Hatchery, Spire and Queen's Nest no longer jump up and down by a few pixels while they animate. Other animated units and effects are steadier too.
- Drag a location, a unit or a selection box to the edge of the map view, and the map scrolls while you hold the mouse there.
- Shift and Ctrl work while you drag objects on the map, as they do while you place them. Hold Shift to put units and doodads anywhere. Hold Ctrl to do the opposite of the snap option, or to convert a doodad to terrain.
- A Refinery on the map shows as the finished building. Before, it looked half built.
- Overlays are more see-through: the default transparency is now 80%, not 60%. If you set your own, it stays the same.
- Overlay colors (Program options > Overlays) can be set to No color. For example, show only the tiles where buildings cannot go.
- Overlay colors: each color has its own transparency.
- Display card: a Transparency slider, and a button that opens the overlay options.
- When you paste terrain with Symmetry on, the status bar says that its copies were pasted too, and how to turn it off.
- A copied location keeps its name when you paste it into a map that has no location with that name. Before, it always got "copy1" behind its name.
- Overlays work while a simulation runs: the eye in the tool bar opens the Display card. Unit collision boxes follow the moving units.
- Unit warnings: right-click a unit that has a warning triangle and select Hide unit warnings, for example on an EUD map where the unit is there on purpose. Maps that you already opened keep their own setting. View > Map content > Unit warnings shows them again.
- Unit warnings: Program options > Map > Unit warnings turns the warning triangles off on every map.
- Two overlays have shorter names: Blocked town hall areas and Blocked resource areas.

### Collaborative editing

- When you delete or move another person's unit, that unit changes. Before, one of your own units could change instead.
- Two people can make or rename locations at the same time. Before, one location or its name could be lost.
- The host's map title and other texts stay when another person makes a location at the same time.
- Undo no longer takes back another person's new location.
- After a lost connection, your last units are on the map once. Before, they could be there twice.
- Everyone in a session needs this version. StarDraft tells you who must update.

### Cosmonarchy maps

- Establishing shot: Import picture takes PNG, JPG and BMP files. StarDraft makes the 8-bit PCX of 1920 x 1080 that the mod needs, with black bars when the picture has another shape.
- Cosmonarchy maps: Run AI script lists the AI scripts by name also when StarCraft: Remastered is not installed. Before, the list was empty.
- Cosmonarchy maps: Check map warns about start locations of Players 9 to 12. Cosmonarchy can stop when you make a multiplayer lobby with such a map.
- Data, in a mod: right-click an entry that you added and select Remove entry. Only the last entry of a list can go, and only when nothing in the mod uses it.
- Trigger commands: change each part of a calculation on its own, for example `10%`, `*` and `[unit_max_health]`. The + button adds a number, a variable or a game value.
- Trigger commands: a text that you type without quotes gets them.
- Trigger commands: more mistakes are marked, for example a calculation after `print` or `wait`, `{:.1f}` for a text, and a division by 0.

### Fixes

- Players and forces: a line says that StarCraft uses the force settings only in Use Map Settings games. Melee games ignore them.
- Data, Buttons: a drag on the command card moves the button that you press. Before, it moved the selected button.
- Map: beacons, traps and bunkers are under the other ground units, as in the game. Before, a beacon could cover a unit that stands on it.
- Map: a disabled door or trap stays disabled when you copy and paste it, as a sprite or as a doodad, and when you resize the map. The copy at the mouse shows the door open or closed too. Before, an open door became a closed one.
- Cosmonarchy maps: every save and export is a map that the mod can open. If the texts are too long for the mod, the export stops and says so. Before, it made a file that the mod refused.
- Windows: after a crash in the graphics driver, StarDraft starts with another driver. Before, it did this only when the crash came while it was drawing.
- Windows: at the start, StarDraft no longer opens Direct3D 12 on older video cards (for example the GeForce GTX 750 Ti), because this can stop the whole computer.
- Windows: on older GeForce cards, StarDraft starts with software drawing, because their drivers can stop the whole computer. It is slower. To use the video card, change Graphics in Program options > Appearance.
- Windows: if the computer stops in the first seconds, the next start uses another graphics driver.
- Linux: StarDraft no longer closes by itself when a dialog or a menu closes, for example Location properties. This happened now and then.
- Korean text of older maps shows correctly in map titles, unit names, locations, triggers and briefings. Before, it showed as unreadable letters.
- Code and names in text boxes show as they are when the program is not in English. Before, words such as "if" and "Subtract" in the code pane were translated.
- More of the program is translated: text menus, command cards, texts with an effect, the memory blocks, Change selection, the Edges tool and several tooltips and messages were in English in the other languages.
- The mouse wheel changes every dropdown that you rest the mouse on. Before, it did nothing on the Briefing page, in the Display card, in Replace a button, on a mod's Language and in New unit.
- Help: how to install StarDraft 2 on Windows, macOS and Linux.
- When a new version is out, StarDraft asks to update: at the start, and when you come back to it after a while. Not now stops the question for a day. Program options > Updates > Check for updates turns it off.

### Start page

- The cards have new icons: EUD map has a cogwheel in its map, and Cosmonarchy map has a crown.
- "EUD project" is now called "EUD map" on the start page and in File > New. It makes the same project folder as before.

### Feedback

- Right-click > Report feedback works on every page, dialog and panel, also in text boxes and empty areas.
- Report feedback names the part that you clicked, such as "Color (Player 1)", and says where it is. Before, it often named only the page.

## 0.9.9.2

**Terrain on Cosmonarchy maps: one cliff can go from one ground into another, and edges are complete.**

### Cosmonarchy maps

- Isometric terrain list: terrains that differ only in the ground around them also have one entry for all of them, for example High Dirt (Dynamic). It takes the version for the ground beside it, so one cliff can go from Dirt into Jungle.
- Isometric terrain list: right-click > Hide border variants leaves only the dynamic entry of each such terrain.
- Alt+click on the map picks the dynamic terrain where there is one.
- Isometric brush: the ground between two terrains now has complete edges, for example the Dirt between Asphalt and Snow. Before, the edges were cut off, black, or had pieces of another terrain's cliffs. Paint there again to correct a map that has them.
- Mod terrain mapper: New terrain can use each template on each Border.
- Mod terrain mapper: in Ash World, the High Dirt template has the 8 rects for a cliff beside Magma.

## 0.9.9.1

**Better terrain painting, most of all on Cosmonarchy maps, and blocks that look and work the same everywhere.**

### Map

- Terrain: Options > Snap terrain selection to nearest tile edges puts the sides of a rectangle selection on the nearest tile edges. When it is off, the selection takes each tile that you touch, as before.
- Edges, a new tool beside the Magic wand (Shift+W): click terrain to select its edges and cliffs, for example to protect them while you paint.
- Terrain selection: right-click > Change selection has Edges only, Without edges, Invert, Grow and Shrink.
- Spray: while you hold the button, it sprays at one steady rate. Before, it went faster and faster.
- Ramp: the map shows the ramp before you click. The brush is red where no ramp fits.
- Ramp: the tool makes a ramp in every place where a ramp doodad fits. Before, it refused many of them.
- Terrain > Tile: with more than one tile selected, hold Shift to see the size of the brush that places them at random. Before, it showed only after the first click.
- Terrain > Tile and Custom: a right-click or Esc that stops the brush also clears the selected tiles.
- Symmetry lines are easier to see on light terrain, such as snow.
- Protected terrain: painting beside protected tiles no longer changes the terrain on the other side of them.
- Terrain in a small window: the Minimap gets smaller, so that the list of terrains always shows. Before, the tools could cover the whole side.
- Gun, missile and flame traps show as they are in the game until a unit comes near: closed. Before, the map showed them open, ready to attack.
- Isometric brush: with size 0.5, a click on the same terrain gives new variants only to the place you click. Before, up to 4 places changed.

### Look and words

- Blocks look and work the same everywhere: triggers (EUD, Classic and Dynamic), briefings, AI scripts, animations and the choices of a mission. Drag a block from any place on it. Esc cancels the drag, and a long list scrolls when you drag to its top or bottom.
- Classic triggers, Dynamic triggers, briefings and AI scripts: Shift+click or Ctrl+click selects more than one block, to move, copy, cut, duplicate or delete them together. After Undo, the keys go on with the selected block.
- The lists of units, weapons, players, locations and switches look the same everywhere: triggers, briefings, AI Scripts, Data and Unit properties. Units have their pictures and the sections of the Units palette, players have their colors, and the ID is before the name.
- The same controls look and work the same on every page: the eye that shows or hides something, the play button, the search box, number boxes, picture grids and lists that you reorder by dragging.
- About 300 messages, hints and tooltips are shorter and clearer, in all languages. A message for each option says what you turned on or off, and what you showed or hid.
- Trigger and AI script blocks: shorter names, such as "Unit owner", and shorter, clearer descriptions, in all languages.
- Data workspace: the icon after the pencil opens the entry's name in Strings. It takes the place of the link under the name, such as "String 2".
- Messages that name a menu now name the right one, for example View > Map content for hidden units and terrain.

### EUD projects

- Triggers: each item of a list can have its own default value, for example item 0 Broodling and item 1 Marine. Select the list and click the item. The other items keep the list's default value.
- Triggers and Dynamic triggers: the code pane has line numbers. Line numbers, in the menu beside </>, turns them off.
- View > Workspaces > Trigger code pane has a check mark while the code pane is open.

### Mods of StarCraft: Remastered

- Use your own samase64.exe to start and build mods: File > Mod > Get Samase > Select file.
- Strings: a mod with its texts in stat_txt.xml opens, and changes go into that file. Before, StarDraft could not read it.

### Cosmonarchy maps

- Isometric brush: a terrain now goes on every terrain with the same ground tiles. For example, Higher Dirt goes on High Dirt that is surrounded by Crushed Rock, Lava or Jungle, and stays there without changing the terrain around it. High Crushed Rock goes level onto High Dirt that is on Crushed Rock, and High Jungle onto High Dirt that is on Jungle.
- Isometric brush: dragging no longer breaks the edges of terrains such as Jungle (Dirt) and Crushed Rock (Dirt), and dragging one terrain across another no longer leaves squares of a wrong ground.
- Isometric brush with symmetry: all copies get the same terrain. Before, painting where the copies meet could change the terrain on one side only.
- Cosmonarchy maps open about twice as fast.
- Isometric brush: low ground painted on high ground gets a cliff (Flagstones on High Dirt). Before, some terrains went flat onto ground of another height. Maps that have such borders keep them until you paint there.
- Isometric brush and paste: terrain painted across other terrain gets its proper borders, and terrain farther away stays as it is. Before, some edits left broken borders or changed large parts of the map.
- Detailed tiles now works for the terrains of the mod. At 0%, Structure has no pipes, planks or holes. Before, they came far too often.
- Mod terrain mapper: right-click a template tile to mark its variant as detailed or common.
- Town Center Markers: while you place one, red zones show where it cannot go, as for a town hall. It keeps 3 tiles from minerals and geysers. Hold Shift to place it anywhere.
- Data workspace: change the name of any unit with the pencil beside it, also of units that Cosmonarchy adds, such as Scenario Unit 1.
- Trigger commands: the old text of a command that you change or delete no longer stays in the map. Before, the map filled up with old texts, and the save stopped with "The map needs more than 65535 bytes of strings in STR". A map that is full of them saves again.
- Cosmonarchy and StarCraft 1.16.1 maps: a map with many empty strings saves again. Before, the save stopped with "The map needs more than 65535 bytes of strings in STR", also when the map had little text.
- Players page: a warning when a human player has the race Askosi or Bloodsummon. A Scenario game cannot start with them; use the action Set race in a trigger instead.
- Trigger commands: the name of the variable in `var`, `format`, `print_var`, `bank_link_var` and `campaign_link_var` is a list of the map's variables with a search. Type a name that is not in the list to add a new variable.
- Trigger commands: the mouse wheel changes the value under the pointer, as in the other triggers. Tab goes to the next value.
- Trigger commands: when you select another operator, such as at most, it stays also when you do not change the number after it.
- The newest units, such as Bloodsummon Sanguinary and Forerunner Insignis, have their own picture. Before, many had the picture of the Terran Maverick. The newest sounds play too.
- Units that have no picture in the mod yet, such as Bloodsummon Artery, show a box with a question mark, so that you can find and select them.
- Isometric brush: the pieces of a cliff or an edge fit together better, most of all in Twilight, Badlands and Ice World.

### Classic triggers

- Saved values of a mod can hold what a player has: set a value to the minerals, the gas or the number of units of a player. In a later mission, add it to the resources or create that many units. Add action has these for each saved value.
- Add a condition or an action, and its first value opens. Enter takes the value and opens the next one, so you can fill in a trigger with the keyboard only. Esc stops.

## 0.9.9

**Mods of StarCraft: Remastered, a history of your map that you can play back, and a new Classic triggers page.**

[Video: what is new in 0.9.9](images/0.9.9/whats-new.mp4)

### Map

- Map history: a map can keep its edits in its own file. Select Keep history in Map properties to start it. Edit > History > Map history shows the list, and has a button to start it.
- Timeline: View > Panels > Timeline shows the map history as a bar under the map. Drag along it to see the map as it was, or play the edits one after the other. You can save an old version as a new map. On Windows, Export video saves the playback as an MP4 file.
- Notes: add images (PNG, JPEG, BMP or GIF), and set how much of the map shows through them. StarDraft 0.9.8 does not show the notes of a map with images, or with notes that you lock, name or reorder.
- Notes: the panel shows only the settings that the tool or the selected notes use.
- Fog of war: while it shows, the status bar has the key that hides it.
- Notes list: each line, shape, text and image has its own row. Select, reorder, hide, lock or rename it there.
- Locations: the list and Location properties show the ID of each location, as triggers and scripts use it. The search in the list finds the ID too.
- Locations: drag a location in the list to change its ID. Your triggers follow. In an EUD project this saves the map and the triggers together.
- Paste with Snap units to grid on puts the units on the grid lines. Before, a copy of two or more units went some pixels off the grid.
- A paste of terrain or tiles has its middle at the mouse. Brushes of an even size are centered too.
- Terrain: the place that you move terrain from gets the most common terrain around it. Before, tiles left black null tiles and Isometric left Dirt. Options > Terrain move leaves null tiles brings the null tiles back.
- Tiles list: hold the middle mouse button to move the list, as on the map.
- Mirrored ramps face the other way. This works with symmetry, when you flip a copy, and in Create mirrored version. Before, the ramp on the other side could have the wrong tiles, and units could not always walk up it.
- Ramp tool: with symmetry on, one stroke makes the same ramps on all sides, equally wide.
- Ramp tool: ramps are wide enough for large units such as the Ultralisk where the cliff has room. Size 0.5 makes the narrowest ramp.
- Ramp tool: a click always places the ramps that the preview shows. Before, it sometimes placed none.
- A map keeps its terrain tool, brush shape and brush size. A new map starts with the ones you used last.
- Each map keeps its own display options: the overlays, the grid and what the map shows. Before, a change in one map changed all open maps.
- Overlays: transparency goes from 0% (solid) to 100% (invisible). Your earlier setting stays the same.
- Custom terrain: files that you add to the folder show in the list without a restart. Names can also have ( ) [ ] { } . , ' ! + = # @ ~
- Check pathing suggests terrain changes for pockets, gaps, narrow and closed passages and small regions. The map shows each suggestion before you apply it. For a place where units can get stuck, turn on Pathing problems, right-click the red mark and select Suggest pathing fix.
- The unit lists and the trigger search find a unit by each of its names, also a custom name with colors in it.
- Map files have their own icon in Explorer, different from the icon of a project.
- Classic triggers: edits are faster in a map with thousands of triggers.
- When you open a protected map, the status bar says that the map is view only. Before, a line about saving could cover it.

![Timeline: the history of a map as a bar under it, with two named versions](images/0.9.9/timeline.png)

![Map history: the list of edits, and the map as it was after the selected one](images/0.9.9/map-history.png)

![Notes: an image over the map, half transparent, and the list of notes](images/0.9.9/notes-image.png)

![Check pathing: a suggested terrain change, shown on the map before you apply it](images/0.9.9/pathing-fix.png)

![Ramp tool with symmetry on: one stroke made the same ramps on both sides of the line](images/0.9.9/ramp-symmetry.png)

### Look and words

- Each overlay has one name in the menus, on the Display options card, in Program options and in the help.
- The status bar shows the selected location or sprite: its name, place and size.
- The tabs of open files have an icon that shows what each one is: a map, an EUD project or a protected map.
- Classic triggers and Dynamic triggers are tabs with the same look as the tabs of the other pages.
- Map data, Triggers, Assets and Map properties have their tabs in the same place, at the top of the page. This leaves more room for the content.
- Map properties: the buttons beside the map size are no longer cut off in long languages such as German.
- The names in the side bar are no longer cut off, in all languages.
- Scroll bars are wider and easier to see.
- New map: Width and Height have a row each with every source, not only with Blank.
- Notes: an eye at the top of the list shows or hides all the notes.
- Data: the pencil beside a unit's name renames it, in maps and in EUD projects.

### EUD projects

- Triggers: the code pane shows the selected trigger's code also when the trigger has a comment. Before, it went to the top of the code.
- Click a build error in the Log to go to the trigger block that caused it. A failed build now also shows that block when you did not open Triggers before.
- Your own blocks: drag the parameters into another order, and see how often each one is used.
- A duplicate of New local variable no longer changes the name in the actions of the first one.
- Data workspace: the mouse wheel steps every list and number. Rows have Duplicate, Cut, Copy, Paste, Move and Remove.
- Image player: the names of the animations are no longer cut off.
- Image player: an attack fires its weapon's bullets at a target and shows their hits. SD graphics have the colors of the game.
- Project page: Browse selects another source map for the project.
- A button that you add to a command card, on the Buttons tab or with Replace a button, always shows in the game. Before, it stayed hidden when a button before it in the list had a later place. Build the project again to get this.
- When OneDrive leaves two versions of a file in the project folder, StarDraft shows both with their dates when you open the project. Select the one to use. The other one stays as a backup.
- StarDraft asks before it saves over a map or triggers that another program changed.
- Trigger edits are saved after a short pause, not on each change. This gives OneDrive fewer chances to make a second version.
- When StarDraft cannot save your triggers, it shows a message and tries again. Before, only the status bar or the Log said so.
- The built map no longer has the map notes and map layers of your source map in it. Before, other people could take them out of the map file. Build your maps again to remove them.

### Mods of StarCraft: Remastered (experimental)

- Make and edit mods: select Mod project on the start page, or File > Mod. This is new, and mods have been run in the game on one computer only. Keep a backup of your mod.
- Units, weapons, upgrades and technologies: change them in Data, or make new units from the units of the game, with their own weapon, graphics and button.
- Graphics and sounds: use your own sprite sheets, icons, wireframes, cursors, player colors and sounds. Animations are steps that you can drag and change.
- Campaign: use your own maps as missions, with intros, choices in the briefing room, and values that are saved from one mission to the next.
- Screens: move, change and add the controls of the menus and panels of the game.
- Game settings, unit effects and auras, for example a higher maximum supply or faster life regeneration near a unit.
- Texts and sounds can be different for each language of the game.
- Maps with a mod show its units and graphics, and you can place its new units.
- On Windows, Start mod (F5) starts the game with your mod, and Build program makes one .exe file to share. Both use Samase, a program by Neive that StarDraft downloads when you agree.

### Cosmonarchy maps

- Data workspace: change the units, weapons and flingy of the mod in a map, also the units that Cosmonarchy adds. StarDraft writes the changes as `table_edit` commands in the first trigger of the map. They work with the game type Use Map Settings.
- Data workspace: a unit has a Sprite value on the Units tab. The map view and the palette show the new sprite, and in the game the units on the map have it too.
- Map data has the page that was Data before.
- Data workspace and Map data: Damage bonus of a weapon is now called Armor penetration, as the mod uses it.
- Data is the second item of the side bar, as in EUD projects. Map data comes after it.
- Trigger commands: the newest ones, with `format`, which makes a text from variables. Variables can have a text or a decimal number.
- `var` and `timer` have their operation in a list. `var` can also round, and its value can be a calculation, such as `$base + $bonus * 2`.
- Calculations can have values of the game, such as `[player_minerals 1]` and `[elapsed_time]`. Select them from the list of a value. They need the newest version of the mod.
- `set_unit_vital_stat`, `set_unit_kills` and their conditions take calculations, such as `50% * [unit_max_health]`. A percent alone, such as `= 100%`, has a red mark, because the mod now reads it as 1.
- A value that the mod cannot read has a red mark, for example a text where the command needs a number.
- More units have their own ready sound, and the units with no range bonus from height are the same as in the mod.

### AI scripts (EUD projects)

- The list of scripts scrolls, and a long list has a search box.
- The mouse wheel steps numbers and lists.

### Classic triggers

- The Classic triggers page looks like the EUD Triggers page: the triggers are in a list at the left, each condition and action is a block, and lines separate the parts. Drag a line to change the width of a part.
- Players: a menu over the triggers, with the color and the number of triggers of each player. Select a player to see only their triggers, or use the check boxes for more than one. A new trigger is for the selected players.
- A long condition or action shows in full, on more than one line.
- A comment with line breaks shows in one line in the trigger list, and the letters of a name are no longer cut off at the bottom.
- Click Conditions or Actions to fold them. Compact list, in the menu beside </>, puts more triggers and actions on the screen.
- Classic triggers: a trigger that you turn off no longer runs in the game. Before, the game could still run it. For a map that has such triggers already, change a trigger and save the map again.
- Add condition and Add action no longer crash on a map made with Cosmonarchy.

![Classic triggers: the list of triggers, the selected trigger as blocks, and its text](images/0.9.9/classic-triggers.png)

### The program

- Long release notes and help pages scroll to their end.

### Collaborative editing

- Follow a person to see their brush, the unit, doodad or sprite they are about to place, and their view settings. Your own view settings come back when you stop following.
- On Linux, StarDraft no longer sometimes tries to reconnect to a session that the host ended.
- Everyone in a session needs this version or a newer one. StarDraft 0.9.8 cannot join.

### Languages

- The help pages are now in Korean, Spanish, Russian, Chinese, French, Portuguese and German. The new help on mods is only in English for now.
- AI script blocks, trigger property names and most error messages are in these languages too.

### Command line

- `stardraft-cli` and its MCP server do not have the campaign commands any more.

## 0.9.8

**Your own trigger blocks, timers, and a map workspace that you arrange your way.**

[Video: what is new in 0.9.8](images/0.9.8/whats-new.mp4)

### EUD triggers

- Your own actions, conditions and values, with parameters: make them in Definitions and use them in each trigger.
- Timers: start, pause and change them, and show the time left in a text.
- Variables for unit types, locations, players, weapons and other types. New local variable makes one inside a trigger.
- A unit variable can hold one unit for each player.
- Favorites: the blocks that you use most, in a category at the top of the list.
- New blocks: Unit count, Stars in space, and a camera that glides to a unit or follows one.
- A compact list for long triggers.

![EUD triggers: your own condition and action, with parameters, in a trigger](images/0.9.8/own-blocks.png)

![EUD triggers: variables for unit types, locations, players and weapons](images/0.9.8/variables.png)

![Timers: start, pause and change them, and show the time left in a text](images/0.9.8/timers.png)

### Classic triggers

- Triggers as text have syntax colors, and use the TrigEdit or the TrigEdit+ syntax.
- A unit's menu on the map finds the triggers that use its type.

### Map

- Panels: drag them to each side of the map, or out to a window of their own.
- Inspector: see and change the values of what you select. A bar at the selection has the most used commands.
- Notes: draw lines, shapes and texts over the map to plan it. The map file keeps them. Lines and shapes follow the
  symmetry.
- In-game view shows the game's own console, in SD and HD.
- Units, doors and traps show their state on the map: burrowed, lifted, open or closed.
- Doodads: the preview shows where the doodad fits, also at each mirrored place.
- Hold Shift to place units and doodads anywhere.
- Custom terrain: select several. The Brush and the Spray place them at random.
- Tiles: a filter for how much of a tile is walkable.
- Terrain: an option to paint right up to protected terrain.
- A warning on each unit that the game leaves out at the start.
- Locations: an eye in the list hides a location.

![In-game view: the map with the game's own console](images/0.9.8/in-game-view.png)

![Inspector: the values of the selected units, and the bar with commands](images/0.9.8/inspector.png)

### The program

- StarCraft 1.16.1 works as the game folder.
- Shorter right-click menus, and clearer toolbars.
- Hold Ctrl+Z to undo several steps.

### Fixes

- No crash when the program closes with Program options open.
- The search box on the start page works after a click.
- Times in seconds match the game at Fastest speed.
- Check map finds disabled sprites that can stop the game at the start of the map.
- The scrambled locations of a protected map no longer cover the map.
- Windows: the program starts without the Visual C++ Redistributable.

### Cosmonarchy BW

- In-game view shows the mod's widescreen console.
- StarCraft's terrains keep their own tiles on the edges.
- Trigger commands take variables, and more mistakes are marked while you type.

## 0.9.7

**A quality update.** Fixes for crashes and lost work, and many small improvements that mappers asked for.

[Video: what is new in 0.9.7](images/0.9.7/whats-new.mp4)

### Fixes

- No crash when you paint on a map with damaged isometric data.
- No crash when the program closes during a build, or while the palette still loads its icons.
- Classic triggers: no crash when a command with a condition is added to a trigger's last Comment.
- EUD triggers: Order one unit to another unit sends the order to the right unit. The wrong target could crash the
  game. A unit's order target, Select a unit and Add to a unit group are correct too.
- Map layers: tile variations are no longer lost at the next edit.
- Map properties: a new title, description or force name no longer changes other texts of the map.
- EUD triggers: the name field of a new trigger stays on its row when the list scrolls.
- EUD triggers: the code button stays on top of the blocks that scroll under it.
- Establishing shot: the page stays selected after a change, and blank lines at the start of the text are kept.
- Help: Undo and Redo no longer change the map behind the help.
- The Right Wall Missile Trap has the right icon in the unit lists.
- Narrow windows: Run once no longer covers the code button, and the establishing shot's fields fit.

### Triggers

- Classic triggers: type messages, transmissions and mission objectives on several lines, in the colors that the
  game shows.
- Classic triggers: Create unit with properties shows the properties by name, and you pick them from a list.
- Classic triggers: edit all triggers as text beside the list, or replace them all: paste them or import a file, see
  errors with their line while you type, then select Apply. The text can be at the right or at the bottom.
- EUD triggers: select several triggers, folders, variables, conditions or actions, and move, copy, paste or delete
  them together, as one undo step.
- EUD triggers: Find in triggers also finds the uses of a variable and of the triggers in Definitions.
- EUD triggers: the block search finds blocks by their classic names (for example "play wav"), and a dot marks the
  blocks that you never used.
- EUD triggers: play buttons for sounds, and comments and descriptions with several lines.
- EUD triggers: a renamed variable also changes in the values of a text.

![Classic triggers: a message typed on two lines, with the game's colors under it and all triggers as text at the right](images/0.9.7/classic-text.png)

![Create unit with properties: the properties show by name (cloaked, invincible)](images/0.9.7/unit-properties.png)

![EUD triggers: two triggers selected together in the tree](images/0.9.7/several-triggers.png)

### Map and data

- Import from map, in Map properties: take the title, players and forces from another map.
- Locations: Hide in a location's menu, Create location in a unit's menu, and a + at the center of each location.
- A map that another program changed loads again in its tab. With unsaved changes, StarDraft asks first.
- Mining simulation: Mine gas, with the number of gas workers for each base. Workers go around buildings.
- Simulation: the play bar is at the bottom of the map, with fewer buttons. Rush distance is a card over the map.
- Overlays have a Transparency setting (Program options > Overlays).
- Data editor: Reset to game values resets all selected entries.
- Data editor: in a list of options, type an option's number (16 for Hallucination) and press Enter.
- AI scripts: a code pane shows the script's commands.
- Map layers show only for a map that has layers. Program options > Map shows them for all maps.

![Mining simulation with Mine gas on](images/0.9.7/mining-gas.png)

### The program

- Maps open faster and use less memory.
- Generate map: the search for ramps is about 8 times faster.
- About 1,000 more texts are translated in each language: Korean, Chinese, Russian, German, French, Spanish and
  Portuguese.
- Light theme: more texts have enough contrast.
- Help: the mouse's and the keyboard's Back and Forward buttons work.
- Buttons, lists, tabs and cards look the same in each part of the program.

### Cosmonarchy BW

- A map saved from a StarCraft: Remastered map opens in the mod.
- A StarCraft map opens with the mod's files when StarCraft is not installed.
- Establishing shot: page thumbnails, a larger preview, and text in the colors that the game shows. Import from map
  takes it from another map too.
- Classic triggers: texts have the mod's own colors.

![Establishing shot (Cosmonarchy BW): pages at the left, the preview, and the text with its colors](images/0.9.7/establishing-shot.png)

## 0.9.6

[Video: the new features of 0.9.6](images/0.9.6/whats-new.mp4)

### AI scripts (EUD projects)

- Make your own AI scripts as blocks in the AI Scripts workspace: build orders, training, attack waves, and the
  game's own scripts as readable blocks.
- New script starts from a ready-made behavior: attack waves, the melee openings, Nuke here, Defend here and more.
  Ready-made armies add the buildings and units in the right order.
- Check for issues finds what stops a computer player, for a player that you pick: a missing building, gas or Pylon.
  Add buildings puts them in.
- Run your scripts with the Run AI script trigger block. Build puts them in the map.
- The Build block: choose what the script does next: wait until started, wait until done, or continue.
- Help for every block: what it does, its values, and whether the script waits there. It shows under the blocks
  and on the new AI script blocks help page.

![The Carrier rush script: build steps, Carriers and the attack](images/0.9.6/ai-scripts.png)

![The Build block's choice: wait until started, wait until done, or continue](images/0.9.6/ai-build-then.png)

![The help of the selected block under the blocks: what it does, whether it waits, and what to watch out for](images/0.9.6/ai-block-help.png)

### New

- Fog of war overlay: what a player sees, or all players. High ground, trees and other terrain block a ground unit's
  sight, with soft edges as in the game.
- View > Ranges > Sight shows what the selected units see, with the terrain that blocks it.
- Sight height overlay: the height of each tile as the game's vision uses it.
- Classic triggers as text: Edit > Edit triggers as text, with line numbers, Import file and Export file.
- EUD triggers: Run once, next to a trigger's name: its actions run the first time its conditions are true.
- EUD triggers: 16 new value blocks (finished units, a player's counts, the countdown timer, start locations and
  more), The tile under a unit, Rename a unit type, The game is multiplayer.
- EUD triggers: more chat conditions (Chat line ends with, Any chat line), for each player.
- EUD triggers: Create units with properties (hit points, shields, energy, cloaked, burrowed, invincible and more).
- Terrain: Select terrain selects all of one terrain on the map; Remix terrain gives a selection new terrain.
- Decorate terrain is a card over the map with a live preview, and options to filter the doodads.
- Report feedback: draw on your screenshots.

![Fog of war overlay on a campaign map: what all players see when the game starts](images/0.9.6/fog-of-war.png)

![Classic triggers as text, with line numbers, Import file and Export file](images/0.9.6/triggers-as-text.png)

![Select terrain: every tile of one terrain on the map is selected](images/0.9.6/select-terrain.png)

![Decorate terrain: a card over the map with filters for the doodads and a live preview](images/0.9.6/decorate-terrain.png)

![Report feedback: draw on a screenshot before you send it](images/0.9.6/feedback-screenshot.png)

### Help

- A new help window: a side bar tree of each page's headings, and pages in the order to read them.
- Help on, in right-click menus, opens the help at what you clicked.
- New pages for the editor's tools, the overlays, and every classic and EUD trigger.
- The .dat pages: each field's address, size and StarCraft: Remastered support, with facts checked in the game's code.

![The help window, with the side bar's tree of pages and headings](images/0.9.6/help-window.png)

### Map and data

- The map file keeps the protected terrain, the pinned doodads and the game the map is for.
- Data editor: values that crash the game cannot be set, and the status says why.
- Data form: seconds use the game's real frame time (42 ms).
- Classic triggers: the search finds text anywhere in a trigger, and stays fast on large maps.
- Classic triggers: Play WAV and Transmission list all sounds in the map and the game's sounds.
- Collaborative editing: other people's changes show as a faint tint in their color.
- Cosmonarchy BW: the newest terrain rules, Bloodsummon on the Players page, and support on Linux and macOS.

### The program

- The log bar can be any height. Drag it open from closed.
- The top bar's modes fit in a narrow window.
- The status bar shows the selection at its right end.
- Start page: the StarCraft folder banner also takes a modded StarCraft folder.

### Fixes

- EUD triggers: Give this unit gives its supply and counts too; Share vision works in the right direction.
- EUD triggers: Transmission has a time, so the portrait talks; camera blocks no longer stop the triggers after them.
- EUD triggers: text variables no longer write past their end; Clear the messages clears them.
- EUD triggers: directions are correct (0 is up, 64 is right); the tile blocks work in StarCraft: Remastered.
- EUD triggers: Draw dot image draws its dots; transparent pixels make no dot.
- A crash while drawing a frame on Windows.
- The triggers tree keeps closed folders closed.

## 0.9.5

[Video: the new features of 0.9.5](images/0.9.5/whats-new.mp4)

### Collaborative editing, for everyone (experimental)

- Invite people to edit your map with you: Invite in the top bar, then send the link.
- See each other's cursors, chat and edits as they happen. Shared maps are end-to-end encrypted.
- Works on Windows, macOS and Linux, also with large maps.

### New

- Overhauled map generation: terrain, bases and doodads from Noise, an Image or a Remix of another map, with a live
  preview that you can zoom and move, and Back and Forward through your tries.
- New map, Bases: add start locations, expansions, minerals and geysers to the terrain you made, the same for each
  player. Drag a base to move it, or its handle to change its size.
- New map, Image as tiles: Hue, Saturation, Brightness and Contrast change the tiles that the image gives.
- Remix: a new map that looks like a map you pick, with its isometric terrain or its own tiles, symmetry, and a
  progress bar with Stop.
- Terrain: the Remix brush paints new terrain like the map's (or like a selection).
- Dynamic triggers (classic maps): triggers as blocks with For each loops, variables, functions and timers. A save
  makes classic triggers from them. Import a LangUMS .l file.
- Select on the map: pick a trigger's location, unit or point with a click on the map.
- Map formats: save for StarCraft: Remastered or StarCraft 1.16.1 (the New page, Save as, File > Reopen as).
- Campaigns: decisions that choose the next map, and Build the campaign.
- Program options > Keyboard shortcuts: change the keys of the menu commands.
- Ruler: in the Select group of the terrain tool strip, it measures a line in tiles. Tools > Measure terrain area
  measures an area with a brush, a rectangle or a polygon.
- View > Display: show or hide terrain, doodads, sprites, units, start locations and locations.
- New overlay: Pathing problems, where a unit does not fit through.
- View > Edited graphics: see a project's .dat graphics changes on the map.
- Symmetry: rotation options, and copies for every tool.

### Map and data

- Units: Randomize mineral fields in the right-click menu. Copy position for many objects.
- A location's right-click menu: Find in triggers, with the number of triggers.
- Map data, Table view: a Weapons tab, and the same column names as the Data workspace.
- Copy values and Paste values between a classic map's Map data and a project's Data workspace.
- Make this map a project moves the map's unit, weapon, upgrade and technology values to the Data workspace.
- Help for a field from its right-click menu in the Data workspace.
- Cosmonarchy BW: the newest trigger comment commands, with their values.
- Terrain painted over a doodad removes the doodad when the new terrain does not fit it (a tree in a painted lake).

### The program

- Shorter menus and Program options: fewer submenus and tabs, and shorter labels.
- Program options: more space round the page list and the settings.
- Menus taller than the screen scroll, and pop-outs stay on the screen.
- The mouse wheel no longer changes a control while you scroll the page.
- Floating cards and palettes open in view and have one look.
- Tiles list: Ctrl+wheel zooms the tiles.
- Help on the web: https://stardraft.app/help/
- Crash reports: write what you did before the crash.
- Start page: Join Discord and stardraft.app links.

### Fixes

- Triggers: Give units inside For each player gives the units.
- Triggers: New variable > A text and A unit group no longer crash.
- Keyboard shortcuts: Tab no longer closes the program.
- Doodads 1 tile high from SCMDraft maps are in the correct row.
- Renaming a unit with a map-made name changes the name that the game shows.
- No "Could not find StarCraft" banner when Cosmonarchy BW is set up.

## 0.9.4

[Video: the new features of 0.9.4](images/0.9.4/whats-new.mp4)

### New

- Overlays: the eye button in the tool bar lists every overlay, with a preview when you point at one.
- New overlays: Creep, Provides cover, Doodad tiles and Unit collision boxes.
- Overlays, Symmetry options, Mining simulation and Measure area are cards over the map.
- View > Map only (F11): only the map. Esc shows the rest again.
- Heroes placed as sprites are in the Sprites palette.
- Sprite properties: right-click a sprite. View > Animate sprites.
- Ramp brush: Twilight High Dirt and High Basilica ramps, and Ice passages.
- Start page: recent maps as a grid or a list, and a right-click menu on each.
- Program options > Updates > Daily alpha builds.

### CMBW mod

- Each tab is a Cosmonarchy map or a StarCraft map. File > Reopen as changes it.
- Cosmonarchy maps use the mod author's terrain rules.
- The mod is found where Crown Launcher installed it.

### The program

- File menu: New and Import are submenus.
- Symmetry: one button in the tool strip.
- New map: type the width and the height.

### Fixes

- Heroes placed as sprites show above other sprites and stay heroes when copied.
- Maps with Remastered tiles no longer open as Cosmonarchy maps.
- Save as adds .scx to a name without an extension.
- Help opens from the start page.

## 0.9.3

[Video: the new features of 0.9.3](images/0.9.3/whats-new.mp4)

### New

- Symmetry copies: choose which copies to place and the terrain of each, from the ... button after the symmetry row.
- More symmetry options: the copies, their terrain and the mirrors in one window.
- Symmetry rotation: Isometric or Tile rotation, Stable or Precise rotation, Rotate brush, and mirrors along the 2:1
  diagonals.
- Create mirrored version (Ctrl+Shift+M): a mirrored copy of the selected terrain, ready to paste.
- Tools > Measure area: the size of a part of the map in tiles, with its walkable and buildable parts.
- Start page: recent maps as cards with a preview.
- Rush distance: the time and the way from point A to point B, in a window of its own.
- Mining Lab: its playback and settings in a window of its own.
- Options > Doodads > Keep doodads under painted terrain: painting terrain no longer removes doodads (on by default).
- Cosmonarchy maps: Edit as text in a trigger command's right-click menu.

### Map

- Doodads: a paste or a move shows the doodads' tiles where they go.
- Floating panels: the close button is at the top right.
- Classic triggers: the selected trigger stays selected when you come back from another workspace.

### Fixes

- Rectangle brush with a mirror: the copy of a 1-tile brush is in the right place.
- Deleting a doodad on a map made in another editor leaves the terrain, not the doodad's tiles or empty tiles.
- Doodads that are not on the tile grid are selected where their tiles are.
- Rectangle brush: each size follows the mouse tile by tile.
- Brush size and height: type any value up to 999.
- A very large brush no longer makes the editor stop responding.
- Windows: after the graphics driver stops while drawing, StarDraft starts with another driver.
- Custom terrain can hold null tiles (space), for blends with Space Platform's space.
- Mod terrain mapper: Ctrl+A accepts the matches also after you type a group number; Rectangle match suggests the
  right tiles more often.

## 0.9.2

[Video: the new features of 0.9.2](images/0.9.2/whats-new.mp4)

### New

- File > Import from SCMSCX: search scmscx.com, then download and open a map in one step.
- Fog of war tool (Shift+F): paint and erase the fog of one or more players.
- Edit > Resize map (Ctrl+Shift+R): drag the map's edges on the map. The new ground is the terrain picked in the
  Terrain palette.
- Map sizes of your own: type the width and the height.
- Pathing overlay: each region has an outline, and lines show where ground units can go between regions.
- Palettes: Ctrl+wheel makes the items bigger or smaller.
- View > Overlays > Psi power: which Protoss buildings have power from a Pylon.
- Stars in space: the game's moving stars over Space Platform maps.
- Protected maps open as view only. StarDraft does not save, export or copy from them.

### Map

- Mining Lab and Rush distance open in movable, resizable tool windows. Hide leaves the measurement running.
- Mining Lab: compact boost rows keep each search budget, helper toggle and Search/Continue button visible.
- Rush distance: measure one A-to-B route, pick or swap its endpoints, and toggle Player vision (off on opening).
- The arrow keys move the selected sprites and doodads.
- Town areas show the total minerals and gas of each town.
- Terrain select: Isometric shows the diamonds that each shape copies.
- Symmetry: Isometric rotation turns the copies as the diamonds do (2:1), and Tile rotation turns them as before.
- Symmetry: Stable rotation turns the middle of the cell under the pointer. Precise rotation turns the exact pointer
  position.
- Symmetry: Rotate brush (Tile, Custom and Rectangle) turns the tiles of each turned copy, with no holes. When it is
  off, the copies keep their tiles as they are.
- Symmetry: two new mirrors across the 2:1 lines of the diamonds (Alt+5, Alt+6).

### Triggers

- New blocks from EUD Editor 3's TETools: build, morph and train units, control groups, and more.
- Easier to read helper code: unit fields have names, not memory offsets.

### CMBW mod

- Recolor preview: see the mod's recolors on the map.
- Recolor action: paste the line that Recolor preview copies.

### Fixes

- SC:R's newer doodads (Space Platform, Desert, Twilight) show and can be placed.
- The end piece of a ramp is no longer marked invalid.
- Submenus stay on the screen.
- Briefing: Space in the text box no longer plays or pauses the preview.
- Map data > Technologies: the Changed filter shows techs that are set for all players.
- Unit properties: a click in the list keeps the search.
- Korean: locations are 로케이션.

## 0.9.1.1

### Fixes

- Cosmonarchy BW: maps save in the format the mod opens. Maps made with File > New could not be played in the mod.
- Downloads for macOS and Linux are back (0.9.1 had only Windows).
- Town areas: an area's town hall place can be over the mod's markers and over the map's own town halls.

## 0.9.1

[Video: the new features of 0.9.1](images/0.9.1/whats-new.mp4)

### New

- New language support: Portuguese (Brazil) and German.
- Copy and paste units between maps. Doodads paste only in a map of the same tileset.
- Tile variations: select up to 2 x 3 tiles, and the side bar shows their variations. Point to one to see it on the
  map, click to use it. Alt + wheel steps a tile through its variations.
- Pie palette for Units, Doodads and Sprites: hold Space and pick from rings at the mouse. Custom terrain has rings
  too.
- Edit > Arrange: align, spread, row, column, grid or circle for the selected units.
- View > In-game view (experimental): the map at the game's screen size (Ctrl+Shift+G).
- Plugins: Hyperion (experimental), with up to 64 players. Program options > Plugins is a choice of No plugin,
  Cosmonarchy BW or Hyperion.
- Mod terrain mapper (experimental): make a mod's isometric terrain tile by tile, with match suggestions.

### Map

- Terrain: Copy as text, and Ctrl+V of custom terrain text makes it the Brush.
- Symmetry: one button for all mirrors; up to 32 anchors and 64 brushes.
- Units: drag while pasting to paste copies along the way.
- Locations: right-click lists the locations under the pointer, to select one under others.
- Town areas use the game's resource area rule, each area in its own color.
- Zoom in to 1600%.
- Map title colors, an owner for many units at once, and a better Custom terrain list order.

### Triggers

- New action: Shift a location in a direction.
- A player from a variable or a value in more places. New values: Game time in seconds, The number of players, and
  more.
- For each unit accepts Men, Buildings and Factories.
- Sound files in epScript: a list of the files as you type a sound name.

### CMBW mod

- ISOM terrains is one choice of three: game terrains only, built-in mod terrains (deprecated), or a
  terrain rules file.
- The Units palette shows a mod's own unit icons.

### The program

- Open the last session's tabs on start (Program options).
- Faster start: 257 ms (was 475 ms).
- 50 recent maps and projects.
- Report feedback sends in the background.

### Fixes

- Installation doors and traps show and place correctly.
- The SD selection circle is as bright as HD's.
- Map layers stay after a save, a tab switch or a CLI save.
- Mining Lab: maps with no start location mine again.

## 0.9.0

Video: https://www.youtube.com/watch?v=abPD14vdoU8

### New

- Map layers (experimental): a Layers mode with a list of layers over the Background. Paint, move, hide, lock,
  duplicate (also linked copies that follow their original) and see-through opacity. A layer can sit outside of the
  map, as a place to try things out.

  ![Map layers: a layer with Solar Array painted on it, and its linked duplicate moved down the map](images/0.9.0/map-layers.png)
- File > Import a project (experimental): EUD Editor 3, EUD Editor 2 and euddraft projects become a new EUD project,
  step by step, with a report of what came in.

  ![File > Import a project: the parts of an EUD Editor 2 project, each with what it holds](images/0.9.0/import-project.png)
- Assets: Music and Dot images for EUD projects, with trigger blocks to play music tracks and draw dot images.

  ![Assets: the Music and Dot images lists of an EUD project](images/0.9.0/music-dot-images.png)
- Tools > Simulation (experimental): mining at each base (minerals a minute, round trips, boost searches) and rush
  distance between start locations or two points you drag on the map, with any unit and the fog of war.

  ![Tools > Simulation: mining with each mineral field's round trip, the cycle boost's numbered commands and the settings](images/0.9.0/simulation-mining.png)
  ![Rush distance between the start locations: each player's way and its time](images/0.9.0/simulation-rush.png)

### Map

- Terrain: Lasso (K) and a Move tool; tool keys M, N, C, Z (Shift for the filled shapes).
- A modifier key held on the map shows what it does next to the mouse.
- Several symmetry anchors, with a right-click menu: the brighter one is the main one, and the others repeat its
  pattern.
- The terrain mask works the same in every list and shows on the map, with a button to clear it.

  ![The terrain mask on the map: a chip names the masked terrain, with a button that clears it](images/0.9.0/terrain-mask.png)
- Custom terrain in folders.
- A 64 x 32 grid preset.
- Units with no icon show their sprite in the palettes; Units palette > View has List: icons and List: sprites.

### The program

- Program options by topic: General, Appearance, Mouse and keyboard, Map, Simulation, Plugins, Folders, Updates.
- Unit icons in the accent color (Program options > Appearance).
- Show system diagnostics: frames a second and memory in the status bar (Program options > Appearance).

  ![Program options by topic: Appearance with unit icons in the accent color and Show system diagnostics](images/0.9.0/options-appearance.png)
- Faster: a large map's first frame from 293 to 97 ms, and less memory with no map open.
- Windows: Automatic graphics tries Direct3D 12 first on video cards that support it.

### Fixes

- A click on a menu item with a submenu opens the submenu.
- Many small layout and wording fixes across the program.

## 0.8.7

[Video: the new features of 0.8.7](images/0.8.7/whats-new.mp4)

### Map

- One grid for the whole map: View > Grid has sizes from 2 to 256 pixels. Options > Units, Sprites and Locations each
  have Snap to the grid, on or off.
- Snap to the grid in the Edit menu and the right-click menu, for selected units, doodads and sprites.
- Magic wand (W), under Select: a click selects connected terrain, Shift+click adds, Ctrl+click removes.
- Terrain mask (experimental): Alt+click terrains or tiles, then painting changes only those.
- Turn and mirror what is on the cursor: R, M and top bar buttons, for terrain, units, doodads and sprites. Turning
  is experimental.
- Symmetry: a movable center, and Turns from 1 to 8.
- Spray density from 1 to 100%.
- Isometric: the Square and Circle brushes show their own shape, and Select keeps its own shape.
- Rectangle: the brush is in tiles, from 1 x 1.
- Ctrl+V makes custom terrain text on the clipboard the brush.

### Data

- Map properties > Players: a save keeps each player's type. The Custom (RGB) color is gone from the color list.

### Triggers

- Classic triggers: all the game's AI scripts are in the list, with Turn ON and Turn OFF Shared Vision by name.
- Classic triggers: a scroll past a value no longer changes it.

### Fixes

- Selected doodads and sprites keep their boxes when the mouse leaves the map.
- Windows: a drag of a palette window to a screen's edge no longer snaps it to half of the screen.

## 0.8.6

A stability release for Windows.

### Fixes

- Starting no longer stops the whole computer on older video cards (for example the GeForce GTX 770): drawing now
  uses Vulkan first, then Direct3D 12, then software drawing.
- When a start does not show its window, the next start uses another graphics driver.
- Too much memory use now ends StarDraft 2 with a crash report; the computer keeps working.

### The program

- Program options > General > Graphics: Automatic, Direct3D 12 or Software. The driver and video card in use show there
  and in the Log.

  ![Program options > General > Graphics: Automatic, Direct3D 12 or Software, with the driver and video card in use](images/0.8.6/graphics.png)

## 0.8.5

### Map

- Drag a side bar tab out to float it, or onto a side bar to dock it; a blue outline shows where it goes.

  ![A floating palette dragged over the right side bar: the blue outline shows where it docks](images/0.8.5/panel-dock.png)
- The status bar shows the mode's count: units and start locations, doodads, sprites, locations used of the slots.
- Terrain selections show their size; the Isometric paste preview shows the pasted terrain.
- Rectangle mode: drag copied tiles to paste them along the way.
- Isometric and Rectangle each keep their own brush shape.
- Custom list: Copy as text and Import from text, to share custom terrain.

  ![Custom list: Copy as text and Import from text in the right-click menu](images/0.8.5/custom-copy.png)
- The number row picks players 1 to 12 on any keyboard layout; zoom is Ctrl++ and Ctrl+-.

### Data

- Data > Strings for classic maps: edit, add, delete unused strings and change their order; every use follows.

  ![Data > Strings of a classic map: each string with its uses, New string, Delete, Move up and Move down](images/0.8.5/map-strings.png)
- Map properties > Players: every player type and race, Type and Race for players 9 to 12, extended colors. Type a
  number for a value with no name.

  ![Map properties > Players: Type and Race for all 12 players](images/0.8.5/players.png)
- Assets: search the map's sounds.

### Fixes

- Maps with Computer players that have no start location now start in StarCraft.
- Walkable black tiles no longer show as Zerg creep.
- Scrolling past a dropdown no longer changes it (rest the mouse on it to use the wheel).
- Less CPU and GPU use while the mouse moves.
- Check for updates works with user names in other alphabets and on older Windows 10.
- A held isometric brush no longer paints the same place again and again.
- Arrow keys move buildings up and left; the trigger type list's scroll bar works.
- Requirements with many "Always" entries fit in the map.

## 0.8.4

### The program

- Faster on big maps: scrolling, zooming, placing and dragging units stay smooth with thousands of units.
- Much less CPU and GPU use when idle: the window paints again only when something changes.
- Faster status bar, palette search, minimap, locations and overlays (unit ranges up to 6 times faster).
- Clearer texts in all five languages; dialog buttons name their action (for example Apply).

### Triggers

- New EUD conditions: "A unit's order is on a unit" and "A unit was killed by a player".
- New EUD action: "Set a unit variable to a unit's order target".

### Fixes

- A quick double-click on a recent map or a trigger command acts once.

## 0.8.3

### Map

- New shape tools: Line, Contour, Polygon, Rectangle, Ellipse and Diamond, outline or filled. Shift locks the angle or
  makes a square, circle or map-shaped diamond. Video: https://www.youtube.com/watch?v=rWf2oNXWwzk
- New Jumble tool (X): mixes the terrains under the brush.
- Erase (E) in every mode: Dirt on Terrain; deletes units, doodads, sprites and locations.
- Select several terrains or tiles (Ctrl+click): Spray and Fill use them all; Fill puts them in patches (Mix).

  ![Fill with three terrains selected (Ctrl+click) and Mix: the ground gets patches of each](images/0.8.3/fill-mix.png)
- Placing a resource, town hall or start location shows the red ground where it may not go.

  ![Placing a mineral field: the red ground round the start location where it may not go](images/0.8.3/resource-no-go.png)
- Isometric Select: Shift+drag adds, Ctrl+drag takes out.
- Tiles list: Shift adds to the selection, Ctrl takes out.
- Fill shows a paint bucket pointer; Fill of units and doodads is much faster.
- Tool strip: Spray/Jumble and the shapes share buttons; a click shows the group's tools.
- Pasted terrain can hang over any map edge.
- Protected terrain shows only in Terrain mode.
- Invalid resource depot and node: overlapping zones show as one area.
- An expansion's town preview stays on the ground level of its resources.
- Quick picker: Left and Right move through the grid.

### The program

- New language: French.

  ![StarDraft in French](images/0.8.3/french.png)
- Windows: starts on video cards without Direct3D 12 (Vulkan or software).
- About shows the right version.
- Map tabs scroll with the mouse wheel when they don't fit.

### CMBW mod

- The mod team's terrain fixes for every tileset but Installation: 821 black pieces get tiles.
- Units can belong to players above 12.
- Custom isom terrain editor: Ctrl+E works while the search box is in use.

## 0.8.2

### Map

- New Rectangle brush: a terrain's inside tiles in 2 x 1 rects, no edges (as in SCMDraft). The old Rectangle is now Tile.

  ![Terrain > Rectangle: the terrain list, and Solar Array painted in rects with a mirror](images/0.8.2/rectangle-brush.png)
- Ctrl+Alt+1 to 4 pick Isometric, Rectangle, Tile and Custom.
- Protect terrain (right-click a selection), shown by View > Layers > Protected terrain.

  ![Protected terrain in yellow, and the selection's menu with Protect terrain and Unprotect terrain](images/0.8.2/protect-terrain.png)
- Holding the brush no longer fills the ground with rare tiles.
- Symmetry keys Alt+0 to 4.
- View > Overlays: Invalid resource depot and Invalid resource node.
- Ctrl+arrows move units by 16 pixels; a paste follows the symmetry.
- The = key picks player 12.

### The program

- Each map opens in its own tab with no save question; a middle click closes a tab.
- New page: type any size from 16 to 256.
- Export map image: choose the units to include or exclude.

  ![Export map image: Include units and Exclude specific units](images/0.8.2/export-map-image.png)

### CMBW mod

- The custom isom terrain editor's canvas is complete, clean and much faster.
- Snow (High Dirt cliffs) and Dirt (High Dirt cliffs) paint as raised cliffs, not as hollows.

## 0.8.1

### Map

- Terrain > Custom has a search box.
- The Tiles list shows the terrain flags overlay.

  ![The Tiles list with the terrain flags overlay: low, middle and high ground as on the map](images/0.8.1/tiles-terrain-flags.png)
- Ctrl+click on a tile of the map picks it also when the Select tool is on.
- When StarCraft is not found, the start page has Load mod.

  ![The start page when StarCraft is not found: Load mod or Browse](images/0.8.1/start-load-mod.png)

### Briefings

- The briefing preview plays the background music: the Music list gives your race's music (as in the game), Terran,
  Zerg, Protoss or None.
- A Text message leaves the text box when its time is over, as in the game; the timeline shows each one's time.
- The preview's text wraps where the game wraps it.

  ![The briefing preview: the text wraps where the game wraps it, and the Music list](images/0.8.1/briefing-text.png)

### The program

- The mouse wheel over a side bar's tabs no longer changes the tab.

### CMBW mod

- Early feature preview: load the Cosmonarchy BW mod in Program options > Plugins: its units, terrain and triggers in
  the editor.
- Experimental ISOM terrain editor for mods with custom terrain.

  ![The experimental ISOM terrain editor: a mod terrain's rects, its terrain canvas and the tileset's tiles](images/0.8.1/isom-terrain-editor.png)

  ![New Terrain: a name, the reference border and the bordering terrain, each with its tile](images/0.8.1/isom-new-terrain.png)
- The unit palette uses the mod's own unit sections. The mod's ramps, caves, bridges and trees are in Terrain > Custom.
- Classic triggers: a position can be a location of the map.
- Keep resources 3 tiles from town halls works with the mod's units.
- The briefing preview plays the music of a mod map.
- Inner corners of Dirt (Space), Low Dirt (Space) and the high dirt terrains are on the correct sides.

## 0.8

### New

- Table view (Ctrl+E): edit a whole .dat file as a spreadsheet, an entry a row and a field a column. Change many cells
  at once (type a value, +10, *1.5, fill down), set flags with check boxes, sort, hide and move columns, and copy,
  paste, import and export CSV with your spreadsheet program. The bar under the table sums the selected numbers.

  ![Table view: the units of units.dat, an entry a row and a field a column](images/0.8/table-view.png)

  ![A field of flags in the table: its value in hex and a check box for each flag](images/0.8/table-flags.png)
- Map data has a Table view too: the unit, upgrade and technology settings of a classic map in one table.

  ![Map data in the Table view: the unit settings of a classic map](images/0.8/map-data-table.png)
- Command line: stardraft-cli.exe (in the Windows zip) opens, checks, changes and saves maps, for scripts and AI
  agents. `stardraft-cli skill` prints the guide for agents.

### Map

- The terrain pie palette (hold Space in Terrain mode) shows each terrain in its slice.

  ![The terrain pie palette: each slice shows its terrain](images/0.8/terrain-pie.png)
- Sort the Units, Doodads, Sprites and Locations lists. Ranges show for all selected units (not only 64).
- Also: a loading view while a map opens, Copy tile values, a search in the player color list, Shift+click for the
  second terrain, and a height for the Diamond brush.

### Triggers

- Classic triggers in three columns: the triggers, the selected trigger, and the selected condition or action.

  ![Classic triggers in three columns: the triggers, the selected trigger, the selected action](images/0.8/classic-triggers.png)

### The program

- Find a command (Ctrl+P): find and run any menu command by its name.

  ![Find a command: the menu commands with their menus, keys and check boxes](images/0.8/find-a-command.png)
- Program options in tabs, with Reset all program settings. New two-key shortcuts (Ctrl+K and Ctrl+Shift+L, then a
  letter) are in Help > Keyboard shortcuts.
- Windows: the program is StarDraft 2.exe. From 0.7: unzip the new zip and start StarDraft 2.exe (Check for updates
  opens the release page). Your settings stay.

## 0.7

### New

- The simulation is an experimental, early feature. It is StarDraft's own approximation of how StarCraft plays,
  not the game itself, so its results can differ from the game. It will take more adjustments to get it right: when
  something looks wrong, use Report feedback in the simulation's bar.
- Simulate melee mining (experimental): Tools > Simulate melee mining plays a melee game on the map with workers at
  each start location, and gives the minerals and gas a minute of each base, its race and each field's round trip.
  The bar's gear sets the workers on minerals and on gas.

  ![Simulate melee mining: a Zerg base with its workers, on creep](images/0.7/simulate-mining.png)
- Simulate combat (experimental): select units in Units mode, then Tools > Simulate combat of the selected units.
  The units fight on the map; the report gives the winner, the time, each side's losses and the trade. The bar's gear
  sets who fights whom: the computers together, the map's forces, humans against computers, free for all, or every
  unit against every other.

  ![Simulate combat: Marines and Medics against Zealots and Dragoons, with the bar](images/0.7/simulate-combat.png)
- While a simulation plays: speed from 0.25x to 64x, Skip to the end, Restart, the report, and Report feedback. Units,
  attacks, hit effects, deaths, burning buildings and creep show as in the game, with the game's sounds.
- In an EUD project, the simulation plays with the project's .dat edits: custom units, weapons and graphics fight and
  mine as you set them up.
- Video of the simulation, mining and combat, also with EUD changes: https://youtu.be/CVhCDOOUxCM

  ![The report of Simulate melee mining: each base's minerals and gas a minute](images/0.7/simulation-report.png)

### Map

- View > Layers > Creep: the creep of the map's Zerg buildings, with the soft creep edges of the tileset, in SD, HD2,
  HD and Carbot. The creep moves with a building while you drag it.

  ![Creep around a Hatchery, with soft edges](images/0.7/creep.png)
- Mineral fields show how much is left, as in the game: full from 750 minerals, fewer crystals below that.
- Tools is a menu of its own: the map checks, doodads where they fit, the map revealers and the simulation.
- Paste units (Ctrl+V): press 1 to 9 to give the copy to that player before you place it. Paste lets the selected
  units go.

### Triggers

- The unit type of Create units (and the other blocks with a unit type) can come from a number variable, a constant,
  or one player's value of a player array of unit types ("heroType of Player 3").

### Data

- New graphics for preplaced units (Project page): preplaced units whose graphics the .dat edits change are made
  again at the start of the map, in their places, for their owners and with their values, so they show the new
  graphics. Units in a transport, linked to an add-on or a Nydus Canal, of a type above 227, or on the map's edge keep
  the old graphics; the Log says how many and why.
- Hit points show and are typed in hit points (40 for the Marine), not in 1/256 of a hit point as units.dat
  stores them. The arrows and the mouse wheel step one hit point.
- The map shows each unit's image with the draw function that images.dat gives it, as the game draws it: cloaked,
  cloaking and decloaking, EMP shockwave, glow, shadow, warp texture, hallucination and warp flash. A change in Data
  shows on the map at once.

  ![A Dragoon with each draw function, from 0 to 17](images/0.7/draw-functions.png)
- Help: the .dat pages tell what more fields, flags and values do in the game, with new pages for sfxdata.dat and
  portdata.dat (wording from the StarCraft DAT page of Darkened Fantasies, with credit).

### The program

- Terrain brush strokes on large maps with many units are about 3 times as fast (a 256x256 map with 5000 units:
  11 ms a step instead of 39 ms).
- Switching between map tabs of the same tileset, and opening a second map of that tileset, are about 2 times as fast.
- The Triggers workspace opens and checks large trigger sets faster (1000 triggers: 0.1 s instead of 0.19 s).
- About and the README say that StarDraft 2 is a fan-made tool, not made, approved or endorsed by Blizzard
  Entertainment.

## 0.6.1.6

### New

- Custom terrain: save your own pieces of terrain and place them again, as doodads. Terrain > Custom lists the pieces
  of the map's tileset, with a picture of each. A "_" in a name makes a heading ("Jungle_Bridges_Left": Left under
  Bridges under Jungle). Sort by name or newest first. Click a piece, then click on the map to place it; drag to place
  it again; right-click or Esc stops. Q finds them too.

  ![Custom terrain: the saved pieces under their headings, one on the mouse](images/0.6.1.6/custom-terrain.png)
- To save a piece: select tiles (Shift+drag adds tiles, Ctrl+drag removes tiles), right-click, Save as custom terrain.
  Right-click a piece in the list to rename or delete it.

  ![A selection of tiles and Save as custom terrain in its menu](images/0.6.1.6/save-custom-terrain.png)

### Map

- Map properties > Crop or extend: change the map's size on a picture of the map, as with an image editor's crop
  tool. Drag the edges and corners to change the size; drag inside to move the map; drag past the edges to make the
  map larger. The picture shows the map as it will be, with the new ground at the edges; the parts that go are dim.

  ![Crop or extend: the map's new size on a picture of the map](images/0.6.1.6/crop-or-extend.png)
- Locations: Paste (Ctrl+V) puts the copy on the mouse, as in the other modes. Each click places it again;
  right-click or Esc stops. Each pasted location gets a name of its own (" copy1", " copy2" and so on).

  ![Pasted locations, each with a name of its own; the copy follows the mouse](images/0.6.1.6/paste-locations.png)
- Locations show only in Locations mode by default. View > Show locations in all modes shows them in the other modes
  too.

### The program

- Keyboard: Tab and Shift+Tab go through all parts of the main window that you can click, in screen order: the menu
  bar, the top bar, the tabs, the rail, the side bars, the map and the Log. Enter or Space presses the part, and Esc
  gives the keyboard back to the map. An outline shows the part after Tab. Tab also goes through all controls of the
  dialogs and of the "Save changes to the map?" question.
- Menus on Windows look like the system's menus. While a menu is open, move the mouse over another menu's name to
  open that menu. Submenus open next to their menu.

### Fixes

- Data > SFX data: the sounds play with StarCraft: Remastered's data too.

## 0.6.1.5

### Map

- Copy terrain or tiles in one map and paste them in another open map of the same tileset (Ctrl+C, then Ctrl+V in
  the other map's tab).

  ![Terrain copied from another map, pasted](images/0.6.1.5/paste-other-map.png)
- Isometric and Rectangle each have their own brush size. A change of the size in one does not change the other.

### Fixes

- Quick picker: you can type in its search box again.
- Middle mouse button (Pan map): the map starts to move as soon as you move the mouse, with no jump and no delay.
- Map properties: the text under Change the size and tileset names StarDraft 2, not StarCraft 2. StarDraft 2
  deletes the parts of the map outside the new size; the game does not change your map.

## 0.6.1.4

### Map

- Rectangle mode: tiles that you copy from the map (Ctrl+C) become the Brush's stamp. A click places them, a drag
  repeats them in a pattern, Fill fills with them, and Shift places them at random. Ctrl+V pastes them as before.

  ![Tiles copied from the map, placed with the Brush](images/0.6.1.4/copy-stamp.png)
- Sprites mode has the mirrors and Turns: a placed sprite gets its mirrored and turned copies, as units and doodads do.

  ![Sprites mode with the mirrors and Turns](images/0.6.1.4/sprites-mirror.png)
- With the mirrors or Turns on, the preview of a unit, doodad or sprite shows each copy where a click places it.

## 0.6.1.3

### Map

- Save: when a player that has units has no Start Location, or the map has fewer than 2, StarDraft 2 asks before it
  saves. Place them puts the missing Start Locations near the players' units, then saves. You can also save the map
  as it is, or cancel.

  ![Save: place the missing Start Locations](images/0.6.1.3/start-locations.png)
- Turns: a number from 1 to 8 replaces the half turn and quarter turn buttons. The brush and the placing draw at that
  many evenly turned places round the middle of the map. On terrain, a copy goes to the nearest diamond when the turn
  does not fit the diamonds.

  ![Turns: 3, with the top-bottom mirror](images/0.6.1.3/turns.png)
- Rectangle mode has the mirrors and the turns: the Brush, the stamp, Spray and Fill also place each tile at the
  mirrored places (the tile itself is not turned).

  ![Rectangle mode with the left-right mirror](images/0.6.1.3/rectangle-mirror.png)
- Tiles list: drag a box over the grid (or Shift+click) to make a stamp. The Brush places those tiles, and a drag
  repeats them in a pattern; Fill fills with the pattern. Hold Shift to place them at random.

  ![A stamp of tiles from the Tiles list](images/0.6.1.3/tiles-stamp.png)
- Tiles list: the filter has sub-categories under each terrain (the terrain alone, then its edges with each other
  terrain), and the doodads' tiles under each doodad group.
- Locations: select several locations (Ctrl+click or Shift+click, also in the list, or Alt and drag over the map) and
  drag one of them to move them all. Delete, copy and paste act on all the selected locations.

  ![Two locations selected, to move them together](images/0.6.1.3/locations-group.png)
- Palettes: each palette, in the side bar or in a window, keeps its own pick, tool, brush size and shape, spray density,
  player and mirrors. Palette windows have the type box and the mode's tools, as the side bar has.

  ![A palette window with its type box and tools](images/0.6.1.3/palette-window.png)
- Palettes: both side bars show their mode's tools over their list.

  ![The tools of both side bars](images/0.6.1.3/tools-both-sides.png)
- Each map keeps its own palette windows and its Isometric or Rectangle choice.
- The minimap's bottom edge drags: make the minimap shorter, for more room under it, or taller.

  ![A taller minimap](images/0.6.1.3/minimap-taller.png)

### Fixes

- Isometric terrain: the mirrors and the half turn put the copies on the exact mirrored diamonds, and a stroke at the
  middle of the map no longer paints more than the brush.

  ![Isometric terrain: a stroke and its mirrored copies](images/0.6.1.3/mirror.png)
- Typing in a palette window's search box no longer runs the map's one-letter keys.
- In a floating palette, Shift+click picks every item from the last pick, as the side bar's palette does.
- On macOS, Command+click and Shift+click in a palette window work, and Command+Z undoes one step, not two.

## 0.6.1.2

### Map

- Unit properties: the window is larger, and you can change its size. It opens at its last place and size.
- Unit properties: the list of the map's units has the columns Unit type, Owner, X, Y and Index. Click a column to sort
  by it, and click it again to sort the other way.
- Unit properties: drag units in the list to change their order (their index) in the map, while the list is sorted by
  Index.
- Unit properties: Unit ID changes the type of the unit. Burrowed, Hallucinated, Cloaked and Lifted are beside
  Invincible; a state that the unit cannot have is not available.
- Unit properties: Link selected units links two Nydus Canals, or an add-on and its building. Jump to linked unit shows
  the linked unit.

  ![Unit properties: the list of the map's units and the unit's properties](images/0.6.1.2/unit-properties.png)

## 0.6.1.1

### Map

- Unit properties: a list of every unit of the map at the left, with its number, type, owner and place, and a search.
  Click a unit to see its properties and its place on the map. Delete deletes the selected units. View > Units list
  opens it.

  ![Unit properties with the list of the map's units](images/0.6.1.1/units-list.png)
- Edit > Tools > Place map revealers: one map revealer on each square of 8 x 8 tiles, for the players that you select.
  Edit > Tools > Remove all map revealers removes them. View > Layers > Map revealers hides them on the map.

  ![Place map revealers](images/0.6.1.1/place-revealers.png)

  ![Map revealers on a grid](images/0.6.1.1/revealers.png)
- The palette's View menu: Extra large, twice the normal size, so that you can tell the ramps and other doodads apart.

  ![The palette's Extra large view](images/0.6.1.1/palette-extra-large.png)
- Doodads mode: with a doodad picked, Alt+wheel picks the next or previous doodad of the palette.

### Fixes

- A palette that you moved to the other side bar picks again: before, units could not be placed and terrain could not
  be painted from it.
- A build that cannot send crash reports (as the Flatpak) tells you where the report is, and to attach it to a report
  on GitHub or Discord.

## 0.6.1

### New

- Help: a Help workspace (F1, or the last item of the side bar) with pages that explain the program and each field of
  the .dat files: what it does, its raw value and its value in game units, with the sources. Search the pages, or
  press Q. In the Data workspace, F1 opens the page of the field under the mouse. The same pages are on the website.

  ![Help](images/0.6.1/help.png)
- The top bar shows Update when a new release is out. Click it to read the release notes and install. Help > What is
  new shows the notes of your version.
- File > Export map image (Ctrl+Shift+E): the whole map, the view or the selection as a PNG, up to full size in HD,
  with the units, doodads, locations and grid that you select.

  ![Export map image](images/0.6.1/export-map-image.png)
- Edit > Undo history (Ctrl+Shift+H): the list of undo steps. Click a step to go back or forward to it.
- File > Project > Import a project (experimental): import an EUD Editor 2 project (.e2s) or a euddraft project (.eds,
  .edd) as a new project, with its map, .dat edits, texts, plugins and scripts. A list shows what it could not import.
- Map properties, Players and forces, Map data and Classic triggers are items of the side bar. The Scenario menu is
  gone: its tools are in Edit > Tools. View > Workspaces lists the side bar's items and their keys.

### Map

- Floating palettes: each palette, or a mode's whole panel, can float in its own window, also on a second screen. Open
  more panels of a palette, each with its own type, filter, search and sort.

  ![A floating palette](images/0.6.1/floating-palette.png)
- Stacked units: Options > Units > Can be on top of others. The status bar shows how many units are under the mouse.
  Alt+click (Option+click on macOS) lists them, so that you can select one.
- Terrain: the brush paints the same tiles as StarEdit. Brush size 0.5 paints one corner.
- Rectangle mode: the Tiles list shows one tile group in each row, in the map's graphics (SD, HD or Carbot), with a
  scroll bar. Shift+click selects a rectangle of tiles.
- View > Layers > Pathing shows the game's pathing regions. Edit > Tools > Check pathing lists the places where units
  get stuck, and can fix a pocket of one tile.

  ![Check pathing: the regions and the problems](images/0.6.1/check-pathing.png)
- View > Overlays: the ranges of the selected units (weapons, sight, detection, a Pylon's psi field), terrain flags
  (walkable, height, line of sight, buildable) and the fog of war of a player at the start of the game.

  ![Terrain flags: ground height](images/0.6.1/terrain-flags.png)

  ![The fog of war of Player 1](images/0.6.1/fog-of-war.png)
- The View menu is in groups.
- Edit > Tools > Decorate the terrain: a few, some or many doodads where they fit the terrain, in the selection or on
  the whole map. The doodad spray also puts doodads only where they fit.
- Options > Units > Keep resources 3 tiles from town halls (on by default).
- Unit properties: Edit unit type works in a classic map too. It opens the unit in Map data.
- Map data: the Changed filter, pins, copy and paste of an entry's values, and Reset, as in the Data workspace.
- New page > Generate terrain: Rules for bases (up to 8, each with a Start Location), paths between the bases, and
  bases on high ground. The preview shows the bases.

  ![Generate terrain with rules](images/0.6.1/generator-rules.png)
- New page > Generate terrain: Doodads, from 0 (none) to 10 (many).
- New page > Larger preview: the map in the tileset's own tiles. Export it as a PNG.

### Triggers

- Quick add: press Q in the Triggers workspace or on the Classic triggers page, and type the name of a block, condition
  or action.
- Edit > Find in triggers (Ctrl+Shift+F): find triggers, conditions, actions, blocks and comments, and go to them.
- Trigger comments: each trigger has a comment under its name. Click it to type. In the Triggers workspace, a Comment
  block is a note between the blocks.
- Classic triggers: a trigger that has only a comment is a heading. Its arrow folds the triggers under it.

  ![Classic triggers: a comment and a heading](images/0.6.1/trigger-comment.png)
- Classic triggers: help under the selected condition or action, Ctrl+wheel zoom, and Ctrl+click or Shift+click to
  select several conditions or actions and delete them. The players of a trigger are in one dropdown.
- Triggers workspace: a NOT button on each condition.
- New blocks: Pan the camera, Shake the camera, The tile at a location, The tile at a point, Chat line starts with,
  Chat line contains, The number in the chat line, Play music, Stop the music, and Set the current player.
- Every so often stays on time in a long game.
- Help > Trigger checks: what each check looks for, with an example. Click a check's mark to open its help.

### Data

- The Data form has two columns in windows from about 1280 pixels wide.
- More values in game units: speed in pixels per second, ranges in pixels or tiles, angles in degrees and times in
  seconds.
- A project whose texts are larger than the game's stat_txt.tbl builds.

### The program

- Scroll bars on the Assets page, the Project page and the map pages.
- On macOS, Open starts in StarCraft's maps folder, Return renames in the Triggers tree, and Cmd+Backspace deletes.
- About: thanks to the people whose work StarDraft 2 uses.
- StarDraft 2 starts a little faster.

### Fixes

- Save works for a map in any folder that you can write to, also under Program Files.
- A palette no longer crashes on Linux and macOS when the map is in another mode.
- The Tiles list no longer crashes at its end.
- The quick picker in Rectangle mode no longer fills the memory.
- A Start Location no longer blocks other units.
- A map with very many pathing regions no longer stops the program.
- On macOS, typing in the quick picker no longer switches the mode.
- A click on the map while the mode's layer is hidden asks if you want to show the layer.

## 0.6.0

### New

- StarDraft 2 is now for macOS (Apple silicon) and Linux too, with the same features as on Windows.
- On macOS, the menus are in the menu bar, the shortcuts use Cmd, and save questions show on the window. Pinch and
  two-finger scroll move and zoom the map, as in Preview, and Alt + pinch sizes the brush.
- On macOS, drop a map on the Dock icon to open it. Finder shows maps in Quick Look, and the Dock icon shows the
  progress of a Build.
- On Linux, an AppImage to download and start, the system's file dialogs, and the desktop's light or dark theme. Maps
  open from the file manager in the program that is open.
- Program options > Theme and Accent color can follow the system.

### Map

- Options > Units > Snap buildings to tile edges, on by default. When it is off, buildings stay where you put them.
- Terrain mode: the keys 1 to 0 pick the first ten terrains of the list.
- Drag the edge of a side bar to make it wider or narrower.
- Location properties: type any Left, Top, Right and Bottom. The Type list follows the values, and when you pick a type
  in it, the values change to match it.

### The program

- New page > Generate terrain: Symmetry is a dropdown.
- The New page has no Back button. Use Cancel or Esc.
- Project page > Build options: Freeze protection.

### Fixes

- Quick clicks work on every button. Before, many buttons needed slow clicks.
- A double click counts only when both clicks are on the same item.
- When you quit, restart or update, StarDraft 2 asks about the changes in every tab, not only the open tab.
- Maps, projects and settings are saved to a new file first, so a full disk or a crash during a save does not empty
  the file.
- New project and New EUD project work when a project is open.
- Undo in the middle of a stroke no longer breaks the undo history.
- Text that you type in a Briefing or a map page is in the next save.
- Crash reports do not include your user name.
- If an update does not start, the version that you had stays.
- The updater no longer offers an older version to a newer build.
- The program uses less memory over a long session in the Data workspace.

### Known problems

- The text and some controls look a little different from 0.5.
- StarDraft 2 uses more memory than 0.5 (about 450 MB).
- On macOS, the app is not signed by Apple yet. The first time, right-click it and select **Open**.

## 0.5.0.8

### New

- Classic triggers: search the triggers, turn a trigger off, select several triggers with Ctrl or Shift+click, a
  right-click menu, and drag triggers and actions to put them in order.
- One editor for colored game text: the map's title and description, briefings, Data > Strings and classic trigger
  texts, with color swatches, alignment for each line, and Preview or Raw.
- New graphics for preplaced units (Project page > Build): preplaced units show your .dat edits in the game.
- Data: rename a unit, weapon, upgrade, technology or order in the game, and open its string.
- Data > Units: right-click > Paste everything copies a unit's values, display and button set onto another unit.

![Classic triggers](images/0.5.0.8/classic-triggers.png)

![Colored game text in a briefing](images/0.5.0.8/game-text.png)

![Data: Rename and String](images/0.5.0.8/data-rename.png)

### Map

- Terrain: the brush is one field with its shape, width and height. A link keeps the height the same as the width.
- Isometric terrain: Ctrl+click a second terrain in the list, then Shift+click or Shift+drag to paint it.
- Rectangle terrain: the tile list shows the tiles in the map's art (HD or Carbot).
- Terran add-ons placed near their building go on its add-on spot and are linked to it. They move with the building.
- Doodads: pin doodads to the top of the list (right-click a doodad in a project).
- Doodads overlap only where both have tiles, so ramp segments fit together.
- The right mouse button no longer moves the map. Use the middle button.
- Opening a map or project that is open already goes to its tab.

![Terrain: the brush's shape, width and height](images/0.5.0.8/brush-field.png)

![Isometric terrain: a second terrain on Shift](images/0.5.0.8/second-terrain.png)

![A Terran add-on linked to its building](images/0.5.0.8/addon.png)

![Doodads: pinned to the top](images/0.5.0.8/doodad-pins.png)

### Triggers

- Player arrays (before: "number per player") can hold unit types or locations, with a value for each player.
- New actions: center the camera on a unit, scroll lock, and set the game speed.
- New condition: a unit's build queue is empty.
- A Text variable's default value has colors, Preview and Raw.

![Triggers: a player array of unit types](images/0.5.0.8/player-array.png)

### Data

- Portraits switch fast.
- The animation timeline no longer flashes while it plays.
- The Changed filter is an icon.

### Fixes

- Feedback: Send shows its progress, then links to your GitHub issue.
- About: links to euddraft and eudplib, which StarDraft 2 uses.
- Korean, Spanish, Russian and Chinese for the texts that had no translation.

### Known problems

- Paste everything takes three undo steps and does not copy a unit's requirements.

## 0.5.0.7

### New

- New language support: Russian and Chinese (simplified).
- Quick open (Ctrl+Shift+O): jump to an open tab, or open a recent project or map.
- Drag and drop maps and projects onto the window to open them.
- Open .scm and .scx maps in StarDraft 2 with a double-click (Program options > Maps).
- Map properties: apply color to the title and description, with an inline preview.
- Data: pin entries to the top of the list (right-click an entry).
- Program options > Mouse: choose whether the middle mouse button pans or drags the map.

![StarDraft 2 in Chinese](images/0.5.0.7/chinese.png)

![Quick open (Ctrl+Shift+O)](images/0.5.0.7/quick-open.png)

![Map properties: text colors](images/0.5.0.7/map-text-colors.png)

![Data: pinned entries](images/0.5.0.7/data-pins.png)

![Program options: Mouse and Maps](images/0.5.0.7/program-options.png)

### Map

- Unit ranges (View > Show ranges) match the game: sight, target acquisition, ground and air. They follow units while
  you drag them.
- Siege tank turrets are drawn on top of the tank.
- Move cursor over selected units, doodads and sprites.
- No player selector in Doodads mode.
- Terrain paste fits units to the pasted terrain.
- Faster start-up, doodad spray, unit spray and paste, and minimap.

![Unit ranges: sight, ground and air](images/0.5.0.7/unit-ranges.png)

![Siege tank turret](images/0.5.0.7/siege-tank.png)

### Data

- Undo for importing, renaming and removing sounds.

### Fixes

- Very large numbers in trigger values no longer crash the program.
- Failed saves show an error; project files that fail to load are no longer overwritten.
- Damaged game string tables and tileset files show an error.
- Feedback and crash reports are no longer lost or sent twice.
- The Working folder button in Program options reads "Browse…".
- Grayed items in the Options menu are easier to read.
- Clearer texts throughout.
- The New page no longer offers "The terrain of a map".

## 0.5.0.6

### StarDraft 2

StarDraft is now StarDraft 2. The name is a homage to the original StarDraft by Camelot Systems from 1998, which
started the StarCraft modding scene. StarDraft 2 aims to be its spiritual successor for StarCraft makers in 2026 and
later. The version numbers stay as they are.

![Help > About StarDraft 2](images/0.5.0.6/about.png)

### Triggers

- No block acts only for the current player now. Victory, Defeat, Set alliance, Run an AI script and the "most" and
  "fewest" conditions have a player value: the current player by default, or a player you select (actions: also all
  players or a force).
- If and Loops are categories of the Add list. If has two blocks: If, and If / else.
- The right-click menu of a trigger has Add a condition and Add an action, with the same categories and blocks as the
  Add list.
- A click outside an open pop-out only closes it.
- Draw ends the game for all players, with no warning about the current player.

### Map

- The middle mouse button scrolls the map as before 0.5.0.2 (the farther from where you pressed, the faster).
- Ctrl+1 to Ctrl+9 go to the items of the side bar in order, also in a classic map.

## 0.5.0.5

### Map

- View > Layers: show or hide terrain, doodads, sprites, units and locations. A hidden layer cannot be edited.
- View > Show minimap: the minimap can hide, so the panel under it gets the whole side.
- The middle mouse button scrolls the map as before 0.5.0.2: the farther the mouse from where you pressed, the
  faster. A right-drag moves the map with the mouse.
- Ctrl+1 to Ctrl+9 go to the items of the side bar in order, also in a classic map (Ctrl+2 Map data, Ctrl+3 Map
  triggers).
- A paste stays on the mouse after a click: click again to paste again. Right-click or Esc stops.
- The map's title and description keep their new lines in StarCraft.

![The map without its doodads (View > Layers)](images/0.5.0.5/layers.png)

### Tiles (Rectangle mode)

- The brush size counts tiles: size 2 is 2 x 2 tiles. The size row says tiles or diamonds.
- With several tiles selected in the Tiles list, the Brush scatters them: each tile is one of them at random.
- The isometric brush paints over null tiles.

### Triggers

- If and For each buttons beside Add an action: each opens a list of its blocks.
- A click away from a value no longer leaves its chip highlighted.

![If and For each beside Add an action](images/0.5.0.5/if_for_each.png)

### Settings and crash reports

- StarDraft keeps the options of the menus (graphics, grid, snap, doodad placing, layers, the palette's view and
  more) after a restart or an update.
- A crash keeps its report on this computer. At the next start, StarDraft asks if it can send it (Send, Always send,
  Do not send). Program options > Crash reports: Ask, Send or Do not send.

![The question after a crash](images/0.5.0.5/crash_question.png)

## 0.5.0.4

### Ranges on the map

View > Show ranges of the selected units: around each selected unit, its sight range (yellow), its ground weapon's
range (red) and its air weapon's range (blue). A tank's or goliath's turret counts too. EUD projects use their own
units.dat and weapons.dat.

![The ranges of a goliath and a siege tank](images/0.5.0.4/ranges.png)

### Tiles (Rectangle mode)

- The selection box is whole tiles while you drag it.
- Fill in the selection fills all of it. With several tiles selected in the Tiles list, each tile is one of them at
  random. The map's right-click menu also has Fill selection.
- Drag a box over tiles in the Tiles list to select them all. Ctrl+drag adds to the selection.
- Favorites: right-click a tile (or the selected tiles) in the Tiles list and select Add to favorites. The
  Favorites filter shows them. StarDraft keeps them for each tileset.

![A box dragged over the Tiles list](images/0.5.0.4/tile_box.png) ![The Favorites filter](images/0.5.0.4/tile_favorites.png)

### Triggers

- Increase or decrease a unit's hit points, shields or energy. An increase stops at the unit's maximum. A decrease
  stops at 0, and a unit with no hit points dies.
- Order one unit: with no target (stop, hold position, burrow, siege mode …), to a location, to a point (x, y), or
  on another unit (attack, follow, repair, load, spells).
- The generated code is shorter: StarDraft's helper functions are in a file of their own (generated/sdlib.eps), and
  triggers.eps uses only the ones it needs.

### Other changes

- Enter on a selected unit opens Unit properties.
- New releases are also posted in the Discord's #general channel.

## 0.5.0.3

### Korean and Spanish

StarDraft is now in Korean (한국어) and Spanish (Español). The language follows Windows. To change it, use
Options > Program options > Language (it applies at the next start). Game names (units, weapons) stay as the game
files give them.

![StarDraft in Korean: the map with a new ramp](images/0.5.0.3/korean_map.png)

![The start page in Korean](images/0.5.0.3/korean_start.png)

![Program options in Korean, with the language and the map unit limit](images/0.5.0.3/korean_options.png)

### Doodads

- Doodads go only on the terrain they are made for: StarDraft now checks every tile under a doodad, not only its
  top row. Doodads no longer go over the wrong terrain (for example, over rocky ground at a corner).
- Ramps and other cliff doodads go on cliffs that you paint in StarDraft, on all tilesets.
- Space Platform: Solar Array, Low Platform and Dark Platform have their correct names.

![A ramp on a cliff painted in StarDraft](images/0.5.0.3/ramp.png)

### Map pages

- Classic triggers, Map data and Players set each change in the map at once. There is no Apply button. Each change
  is one undo step.
- Map data: each weapon shows what it attacks (ground, air, or ground and air).
- Map data: to rename a unit, click the pencil button next to its name. The name shows as Program options > Unit
  names sets it.

![Map data: weapons with their targets, and a renamed unit](images/0.5.0.3/map_data.png)

![Classic triggers without Apply](images/0.5.0.3/classic_triggers.png)

### Other changes

- Keys for the tools of each mode: V select, B brush or place, A spray, F fill.
- Program options > Map unit limit: the most units a map can have (3400 for standard maps, 1700 for EUD projects).
  Placing, spraying and pasting units stop at the limit.
- Triggers: a new condition, "the current player is (less than, more than, exactly, …) Player N", for If blocks
  in For each player.
- New map: the buttons are Randomize seed, Randomize values and Randomize all.
- Right-click "Report feedback on …" works in the windows over the main window too (Unit properties, a location,
  Program options).

## 0.5.0.2

- The middle mouse button drags the map: the map follows the mouse, with no speed-up.
- With Spray, the map shows only the spray circle: no single unit, doodad or sprite in the middle (Spray places
  random picks around the mouse).
- The top bar's feedback button says "Report feedback".
- The start page asks for your feedback: right-click anything and select "Report feedback on …".
- The log no longer lists slow frames.

## 0.5.0.1

- Each new version is now a release of its own (0.5.0.1, 0.5.1, ...), with the version in its name.
- Help > Check for updates finds this version: a test of the update from 0.5 Alpha.

## 0.5 Alpha

The first public version. This is an alpha: please save often, keep copies of your maps, and report issues.

### Start

1. Unzip the release's zip file into a folder and run `StarDraft 2.exe`. StarCraft: Remastered must be
   installed. StarDraft 2 reads the game's files from it (if it does not find them, use Options > Program options >
   StarCraft folder).
2. StarDraft 2 starts with a new project. File > Save asks where to keep it. A project is a folder with
   `project.stardraft`, the map, its scripts and its data changes. Double-click `project.stardraft` to open it.
3. Build (Ctrl+B) makes the map to play (`<name>_EUD.scx`). The first build downloads
   [euddraft](https://github.com/armoha/euddraft). Copy the map into StarCraft's `Maps` folder to play it.

StarDraft 2 also opens and saves regular maps (.scm, .scx) without a project.

### Maps

- Terrain brushes in different shapes and sizes, spray, fill, replace, and copy and paste with symmetry.
- Select terrain in the shape of the brush: diamond, square or circle.
- Units, doodads, sprites and locations, with snap and placement rules (Options menu).
- HD, SD and Carbot graphics.
- A new map with generated terrain (with symmetry), or with the terrain of a map that you have.
- Scenario > Map properties: the title, description, tileset and size. Scenario > Players and forces: the players.
- Show town areas (View menu): the buildable area and the resources around each base.
- Press Q to find a unit, doodad, sprite or tile by its name.

### Classic maps

- A classic trigger editor.
- The Data page: the unit, upgrade and technology settings for each player, as in the game.
- Classic maps keep up to 3,400 units, save and load, and replays.

### EUD projects

- The Data workspace edits every .dat file, the strings, requirements, button sets and the unit display. Previews
  show what each value does: ranges, the image player with its iscript, portraits and the command card.
- Triggers are blocks in plain sentences that become epScript: values from the game, loops, keys and the mouse,
  text with colors, and the game's countdown timer. A checker marks EUD errors and desyncs, and the code shows beside
  the blocks.
- Link your own .eps files. StarDraft 2 builds them as they are, and a build error names the file and the line.
- The bug button beside Build turns on debug mode: the triggers check their indexes in the game, and Build writes a
  trace file. epTrace (from euddraft) reads it while the map plays and shows which script lines use the most time.
  The Project page and the log show its report.

### Briefings and sounds

- A mission briefing editor with a preview that plays the briefing as the game plays it.
- The map's sounds play as in the game.

### The program

- A light and a dark theme, with eight accent colors.
- Options > Program options (Ctrl+,): the theme, the volume, the unit names, the start options and the StarCraft
  folder.

### Feedback and crashes

- Right-click buttons, labels, or panes and select "Report feedback on …", or use Help > Report feedback. Feedback is
  anonymous. Do not include private information.
- If StarDraft 2 crashes, it sends a crash report by itself (the version, Windows, the video card, where it crashed,
  the last log lines; no maps). Can be turned off in Program options.
- Help > Check for updates gets the newest build. StarDraft 2 also looks for one on start (Options > Program options
  to turn it off).
