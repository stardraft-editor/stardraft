# Assets

The Assets workspace (the rail's "Assets", `Workspace::Files`) holds the sounds, the music, the dot images and the other
files of a map, and the map's string table has its own page. This spec says what they do. Rule numbers (AST-n) keep their
number for life. Paths are relative to the repository.

## Purpose and users

A map holds more than terrain and triggers: sound files, other files and a table of strings that its text and names use.
The Assets workspace lets a user see these, listen to them, add and remove them, and see where they are used.

- **Classic mappers** (melee and UMS) put sounds into a map and name them in briefings and triggers. They need to import
  a WAV or OGG file, hear it, and know which briefing uses it. A classic map has the Sounds and All files tabs and no
  EUD parts.
- **EUD mappers** also have a list of music tracks and dot images for the blocks Play music track and Draw dot image,
  and Build turns them into code.
- **Modders** (later) get their own sounds in the game sound list (a Cosmonarchy BW tab lists the mod's sounds).

## Behavior

### The workspace

- AST-1: The Assets workspace is in the rail of a classic map and of an EUD project. Its header shows the title "Assets" and
  two tabs with icons: Sounds and All files. An EUD project also has Effects and Pictures, between the two.
- AST-2: The References panel at the right lists the briefings that use the selected sound. A briefing counts once for each
  group of players. A click on a link shows that action in the Briefing workspace. Names compare without case.
- AST-3: On the All files tab, a selected file that no briefing uses but the map's text names shows "The map's text names
  this file" in the References panel.
- AST-4: A table with no rows shows "None" (dim).

### Map sounds

- AST-5: The Map sounds table lists every sound file of the map (a file in the archive whose name ends in .wav or .ogg, in
  any folder), then the game sounds that the map names by path only.
- AST-6: A row has Play, the name, the kind, the length and the size. The kind is the file's extension for a file of the
  map, and "Game WAV" or "Game OGG" for a reference. A name that neither the map nor the game has shows "Missing" in red.
- AST-7: The remove cross at the row's end (shown under the mouse) removes the file, or the reference, as one undo step.
  The status line says how many briefings still use the sound.
- AST-8: Add sounds... is over the list of the map's sounds, at the search's right. It opens the system's file dialog. Each file must decode (WAV by SDL, OGG by stb_vorbis). It is put
  into the map as `staredit\wav\<file name>`. All files of one import are one undo step. The first one is selected. A
  file that does not decode is named in the status bar and is left out.
- AST-9: An import whose dialog answers after another map came to the front puts nothing into any map and says so.
- AST-10: Rename (a button under the table, shown for a file of the map) asks for a new name. The file gets the new path and
  the briefings that play it get the same path, as one undo step. A name that the game or StarDraft uses, a name that starts
  with `stardraft\`, or a name that a file has already (in any case) is refused.
- AST-11: With no map open, the sounds are the game's. Import, rename and remove do nothing.
- AST-12: When the map has sounds, a search box above the Map sounds table filters them by the text in the name. A search
  that keeps no sound shows "No map sound has the search text".

### Game sounds

- AST-13: The Game sounds table lists every .wav and .ogg file under `sound\` in the game's data, sorted by name without
  case. A Cosmonarchy BW tab lists the mod's data instead, and the heading says "Cosmonarchy BW and game sounds".
- AST-14: The search box above the table keeps the sounds whose name has the text, in any case. When nothing matches, the row
  says "No game sound name contains the search text". With no game files it says to select the StarCraft folder in the
  program options.
- AST-15: A game sound's length shows only for the selected sound (reading every file takes long).
- AST-16: The Add button (at the row's right, shown under the mouse) adds the game sound's path to the map's list of
  sounds, by reference: the game plays its own file and the map does not hold it. A sound that the map has already shows
  a check mark. In the Map sounds table, the remove cross removes a reference.
- AST-17: A sound that a campaign map names as `staredit\wav\name.wav` is found by the end of its path (the folder and the
  name, without the extension), also under `campaign\...` and as .ogg (Remastered). The game's own folders come first,
  then English, then other languages, HD before SD.

### Playing

- AST-18: All audio goes through the one playback function: `openPlayback` in the Windows program and `openPlaybackSdl`
  in the SDL program. In the SDL program, `playbackDeviceSdl` is the only place that opens an audio device. One device
  serves every sound, each sound is a stream of its own on it, and the volume is the program's volume setting.
- AST-19: A test run (`gSilent`) plays nothing: the function gives no stream. A snapshot's state line counts the asks and
  names the last sound (`gSoundAsks`, `gSoundAsked`).
- AST-20: The device opens when a sound is first needed. It stays open while the Briefing or the Assets workspace shows
  (a wireless headset then stays awake and the next sound starts at once). Elsewhere it closes after 20 seconds with no
  sound. A failed open is tried again after at least 2 seconds.
- AST-21: Only one preview plays at a time. A click on Play (or a double click on the row, or Space with the row selected)
  plays the sound. The same action while it plays stops it. When it ends, the button shows Play again (the page asks
  every 200 ms while a sound plays).
- AST-22: A sound's bytes come from the map's archive first, then from the game's files. A sound is decoded once and kept
  by its name and its file's size.
- AST-23: A map sound is WAV or OGG. MP3 is only for a project's music track.

### Music and dot images (EUD project only)

- AST-24: The lists are in `media.json` next to the project file. Each track's file is in the project folder `music/`,
  each picture's in `dots/`. A path that is not a plain relative path inside `music/` or `dots/` (no root, drive,
  backslash, `.` or `..`) is refused when `media.json` loads, and again where Build uses it.
- AST-25: Add music... takes OGG, WAV and MP3 files. Each is copied into `music/` under a free name (a bad character becomes
  `_`; a name that is taken gets " 2", " 3"), and its length is read. One add is one undo step. A file that cannot be read,
  or is not one of these kinds, is named in the status bar and left out.
- AST-26: The track's name is the file's name, made free of the other tracks' names ("calm", "calm 2"). The block pickers
  show the name.
- AST-27: The Music table has Play, the name, the kind (the extension), the length, the file's size and the remove cross. A
  track whose file is not in the project folder shows "Missing" in red.
- AST-28: Add dot images... takes PNG, BMP, GIF and JPEG files with fewer than 1000 pixels (width x height). Each is written
  into `dots/` as a PNG. A larger picture is refused with its size in the message.
- AST-29: The Dot images table has a preview in EUD Editor 3's 21 dot colors (white is the background: the row shows
  through), the name, the size and the remove cross. A double click renames a dot image.
- AST-30: Rename changes the name of a track or an image. The name must not be empty and must differ, without case, from the
  others. The blocks that name the item get the new name in the same step. Undo gives them the old name.
- AST-31: Remove takes the item out of the list. Its file goes to the project's trash (`.stardraft/trash`) and Undo
  brings it back. An added file goes to the trash on Undo and comes back on Redo. The trash is emptied when the project
  opens.
- AST-32: F2 renames the selected track or image, Del removes it, Space plays the selected track.
- AST-33: A `media.json` that cannot be read gives empty lists. Edits are refused with a message and the file is never saved
  over.
- AST-34: The same two commands are in File > Project: Add music... and Add dot images....
- AST-35: In the Assets workspace (not on the Effects tab: TRG-268), Undo takes the newest step: a step of these lists or a step of the map. The list's
  step comes first when the map has not changed since it, or has nothing to undo. The steps of the pictures (AST-70) are in the same list.

### Music and dots in Build

- AST-36: Build writes `generated/BGMFlexible.eps`, `generated/music/<n>/st<k>.ogg`, `generated/sd_mpqadd.py`,
  `generated/sdmusic.eps`, `generated/dotData.eps` and `generated/sddots.eps` from the lists. With empty lists these files
  are removed.
- AST-37: An OGG track is cut, not encoded again. A WAV or MP3 track is encoded to Ogg Vorbis (variable bit rate, quality
  0.4; three channels or more become two). The same sound gives the same bytes. A source that did not change keeps its
  parts.
- AST-38: A track is cut into parts of 2.28 seconds, at the first packet at or after each 2.28 seconds, as EUD Editor 3
  does it (ffmpeg's segment muxer, `-c copy`).
- AST-39: Each player's computer plays the track of its own player. The playing reads and changes only that computer's values,
  so Play music track is allowed in a Run local block.
- AST-40: Draw dot image makes units (every dot is a unit that has a nuke dot's color). Every computer makes the same
  units, so the checker refuses it in a Run local block.
- AST-65: The drawing reads a picture's dots through the value that the list of pictures keeps for it. That value is the
  EPD of the picture's array, so the code adds to it and does not call `EPD` on it again. The copy of EUD Editor 3's
  dotTool.eps that an import writes (AST-43) gets the same change.
- AST-41: A dot takes the nearest of the 21 colors (the squared RGB distance; the first of equal ones). A pixel with
  an alpha below 128 is the background (white): it makes no dot.
- AST-42: Build stops and names the track or the picture when its file cannot be read, decoded or written.
- AST-43: An imported project whose scripts call EUD Editor 3's BGMPlayer or dotTool by name keeps its module names: its scripts
  folder (`ee3Folder`) gets `BGMFlexible.eps`, `dotData.eps` and `sd_mpqadd.py` too.
- AST-44: Play music track with a track that the project does not have is an error. Stop, Pause and Resume the music track
  are errors in a project with no music tracks. A Draw dot image block with an image that the project does not have is an
  error.

### Effects (EUD project only)

- AST-66: The Effects tab has the list of the project's effects at the left and the page of the open one at the right (TRG-261).
  A row has a small picture of the effect's lowest layer, the name, and an error icon when the effect has a problem. New effect
  is over the list. A right click gives Rename (F2), Duplicate and Delete (Del). Up and Down go through the list. A block that
  names a deleted effect has an error.

### Pictures

- AST-67: The Pictures tab has the project's pictures: PNG, GIF, BMP and JPEG files that the map shows with the game's own
  effects. A picture is made of dots: a dot is a sprite with one frame of a stock image, in one of the looks, or in the color of
  a player that the map does not use. The tab has the list at the left, the file with its crop frame, the result in HD and in SD
  (an animation plays), and the settings at the right.
- AST-68: Add pictures... (also File > Project > Add pictures..., or a drop on any tab but All files) copies the files into
  `pictures/`. One add is one undo step. The status bar says which file could not be read.
- AST-69: There is no command to make a picture. A change of the settings or the crop makes the dots again in the background,
  one picture at a time, after a pause of 0.45 seconds, and the page shows the work so far. A project that opens with its dots made shows them in HD and SD at once
  (after the game's art is read). The dots are saved in the file
  `<picture>.dots` beside the picture, with the settings that they are made from. Build stops when a picture has no dots for its settings.
- AST-70: A change of the settings, a rename (F2), a remove (Del) and an add are undo steps. A rename changes the blocks that name the
  picture. A removed file goes to the trash (AST-31).
- AST-71: Without "Keep background", a background of one color is left out, and the terrain shows there. "Best quality" says
  if HD or SD counts more, because one dot has different art in the two. A dot paints nothing far outside the picture: some effects have two parts
  far from each other, and such a dot goes only where both parts are in the picture.
- AST-72: The game has 2500 sprites. The pictures, the effects and the map's units share them, and the pictures have at most
  2400 dots together. The tab shows the dots in use and the room. Build stops when they do not fit (also TRG-260).
- AST-73: The colors that the pictures need go to players that no one plays and that have no units (the CRGB section of the
  built map). With effects in the project, the player whose color the effects have keeps it. A map that uses all players has
  pictures without such colors.
- AST-74: "Pixelated" makes the picture of square pixels, the same in HD and in SD. They are two images of the game that are full
  rectangles, painted over each other, so what is not in the picture is black there, with a black edge of up to 384 px at the right and below: it is made for
  null tiles or a dark ground. Build finds where the triggers show the pictures and makes a picture that is at the right or below first, so
  it lies over the edge of its neighbor. A picture shown at several places, at a location that triggers move, or at a
  location from a constant or a parameter, can still be covered. The colors are white, yellow, red, green, black, light cyan and the warp texture's blues and grays, darker or
  lighter in steps, or with a half see-through layer of the warp texture over them (purple, pink and teal). The pixels are as small as Dots
  allows (one map pixel in a picture that has no more pixels than Dots), and in an animation also so that a frame moves 300 dots at most in the mean. A file
  that is at most half as large as Size keeps its own pixels. "Best quality" does not show.
  The game does not show a rectangle whose middle is past the map's edge or in the fog of war. So less than 100 px from the
  map's edge, parts of the picture are missing or have a wrong color. Dots that do not show wait in the map's bottom left
  corner, where a player with sight there sees them above the minimap.

### All files

- AST-45: The All files tab lists every file of the map's archive with Name, Kind, Size and Keep in export. The kind is
  Layers, Notes, Map history, Map settings, Export settings, or the extension in capitals ("File" when it has none).
- AST-46: Add files... takes any files. A WAV or OGG file goes to `staredit\wav\`. Another file goes in by its file name. A
  name that the game uses is refused ("the game uses that name"). A file with a name that the map has already (any case)
  replaces it, and the status says how many were replaced. One add is one undo step.
- AST-47: Extract... saves the selected file to a place the user picks (also for a StarDraft file). Replace... gives the
  selected file new data. Rename and the remove cross work as for sounds. Replace, Rename and remove are not for
  StarDraft's own files (AST-48).
- AST-48: StarDraft's own files (names that start with `stardraft\`: the layers, the notes, the map's history, the map
  settings, the export list) cannot be renamed, replaced or removed here. They have their own places.
- AST-49: Keep in export is a check for each file. By default a file is kept, but StarDraft's own files are not. The
  layers, the map's history and the export list itself are never kept (a dash shows). A change is one undo step and is stored as a file of the map.
  Turning the check off for a file that the map uses says that the exported map cannot play it.
- AST-50: When the archive has files with no name that can be read (or that cannot be read), a note says that a save leaves
  them out.
- AST-51: The All files tab has a search box over the file names.
- AST-52: A file dropped on the window while the Assets workspace shows goes into the map with the other files of the drop:
  all kinds on the All files tab, only WAV and OGG on the Sounds tab. Another file on the Sounds tab is named in the status
  bar and not imported. A map, a project or a folder opens as on the other workspaces. One drop is one import and one undo
  step.

### The map's string table

- AST-53: A map's strings are STR (16-bit offsets) or STRx (32-bit). A read takes STRx when it has it, else STR. A write takes
  STR when everything fits its 16-bit offsets, else STRx, and removes the other section.
- AST-54: A string table has at least 1024 slots. Empty slots point to one shared empty string.
- AST-55: String ids start at 1. Id 0 means "no string". Add puts a text into the first empty slot, else at the end.
- AST-56: Where the map uses a string is one list of fields (`mapStringFields`): the scenario's name and description (SPRP),
  the force names (FORC), the unit names (UNIx and UNIS), the location names (MRGN), the switch names (SWNM), the sound
  files (WAV), the text and the sound of each trigger action (TRIG), and the text and sound of each briefing action (MBRF).
  The uses and the renumbering read the same list, so they agree.
- AST-57: A Brood War map's unit names are read from UNIx, else from UNIS. Both sections get new ids, but only the one the
  game reads counts as a use.
- AST-58: Data > Strings of a classic map is a list with the id, the text in one line, and the number of uses ("Not used"
  when none). Filters: All strings, Used, Not used, Same text as another. The search takes words of the text, or the id.
- AST-59: The selected string shows in the game's look and in the game text editor. Its uses are in the References panel at the
  right, grouped (Map properties, Forces, Unit names, Locations, Switches, Sound files, and the triggers and briefings), and
  a click opens the page of the use.
- AST-60: The editor's text goes into the map 500 ms after the last key, when the focus leaves the editor, or before another
  string shows. Each such commit is one undo step.
- AST-61: Add makes a string "New string" in the first empty slot and selects it. Delete works only on a string that nothing
  uses; else it says that the map uses it.
- AST-62: A move (the up and down buttons, a drag of a row, Alt+Up and Alt+Down) gives the string another id. Every use in the
  map follows the string. It is one undo step. A move that would put an id past 65535 into a 16-bit field changes
  nothing.
- AST-63: When a change makes the table more than 65535 bytes, the map keeps it in STRx and the status line says that only
  StarCraft: Remastered opens it.
- AST-64: A string's text is kept as bytes. The program shows it as UTF-8 when the bytes are valid UTF-8, else as Korean (CP949) or Windows-1252.

## Invariants

- AST-I1: Each edit of the map's files and strings is one undo step. The map saves and opens again with the same files,
  texts and uses.
- AST-I2: A string that the map uses is never deleted, and a move never leaves a use on the wrong string.
- AST-I3: A media list's file path is checked again at each use. A path outside `music/`, `dots/` and `pictures/` never reaches a read,
  a write or a remove.
- AST-I4: A project's files that an undo step removes are kept in the trash until the project closes. Undo never loses a
  user's file.
- AST-I5: All audio goes through the playback function. A test run never makes a sound (AST-18, AST-19).
- AST-I6: `media.json` that did not load is never saved over (AST-33).
- AST-I7: Music playing is local to each computer and never makes a desync. Draw dot image makes units, so it is never
  local (AST-39, AST-40).
- AST-I8: The map's sound files read on a thread after the scenario loads. A page that needs them waits for them
  (`Editor::filesRead`).

## Deliberate tradeoffs

- **MP3 only for music.** A map sound is WAV or OGG, because the game plays only those. A music track is converted to Ogg
  Vorbis at Build, so MP3 is allowed there. Gave up: one list of kinds for both.
- **Dot images have fewer than 1000 pixels** (AST-28). EUD Editor 3 refuses more, and a bigger picture makes too many
  units for the game.
- **The music parts and the dot colors follow EUD Editor 3** (AST-37, AST-38, AST-41). Maps and scripts made with that
  program keep working (AST-43). One difference: a transparent pixel makes no dot (AST-41), where that program
  counts its hidden color. An import and Build use the same rule. Gave up: a cleaner music format of our own.
- **A removed file goes to the trash, not to nothing** (AST-31). Gave up: disk space until the project closes.
- **Add by reference** (AST-16). The map names a game sound and does not hold it. Gave up: the map's independence from the
  game's files.
- **Own files stay out of the file list's actions** (AST-48). They have their own places (the layers, the notes), so a
  rename here would break them.
- **A decoded track is large** (about 10 MB for each minute). Only the last 2 files stay decoded.
- **Empty states stay empty** (UX-22). A table with no rows shows "None".
- **Strings: ids are the game's ids.** A move changes ids, so every use must follow (AST-62). Gave up: stable ids across
  a move.

## Non-goals

- Editing the content of a sound (cutting, volume).
- A sound or music format that the game does not play for a map sound.
- Campaign media, such as a movie of a campaign, in this workspace (see Open questions).
- Smacker or WebM video as an asset of a map. The decoders are for the Data workspace's portraits (data-editor.md).
- Playing a sound in a way that lets a test hear it. Tests are silent.
- The briefing's own sound actions (briefing editing is in triggers.md).

## Code map

- Library: `include/stardraft/media.h`, `src/media.cpp` (lists, WAV, MP3, OGG cut and encode, dot colors, generated
  modules), `include/stardraft/strings.h`, `src/strings.cpp` (STR and STRx, uses, renumbering),
  `include/stardraft/map_file.h` and `src/map_file.cpp` (`archiveNameUsable`, the archive's files),
  `include/stardraft/editor.h` and `src/editor_triggers.cpp` (`setArchiveFiles`, `removeArchiveFile`, `renameArchiveFile`,
  `soundReferences`, `keepInExport`, `exportFlattened`, `moveMapString`), `src/project_build.cpp` (`gameSoundFiles`).
- Pictures: `include/stardraft/effect_picture.h`, `src/effect_picture.cpp` (the search), `effect_picture_kit.cpp` and `src/effect_picture_kit.h` (the dots' art), `src/effect_picture_pixels.cpp` (square pixels),
  `effect_picture_code.cpp` (the map's code), `src/data/picture_dots.inc`, `apps/editor/core/pictures_model.inc`, `views_pictures.inc`.
- Core: `apps/editor/core/views_files.inc` (the page), `media_model.inc` (the lists and their undo),
  `sound_lists.inc` (sound names, game sounds, bytes of a sound), `views_map_strings.inc`, `strings.inc`,
  `views_briefing.inc` (`soundUsesOf`).
- SDL program: `apps/editor/sdl_files.inc` (playback, import, add, replace, extract), `sdl_dock.inc` (drops),
  `sdl_map_strings.inc`, `sdl_data.inc` (the SFX data sound).

Other files of this area:

- `apps/editor/vorbis.c`: stb_vorbis, compiled once: OGG Vorbis sounds.

## Tests

- `tools/tests/media_test.cpp`: free names, refused paths, WAV, MP3 and OGG handling, parts of 2.28 seconds, the 1000 pixel
  limit, Build's files, a missing file stops Build, Korean file names, the music and dot blocks, local blocks, euddraft builds
  with the tracks and EUD Editor 3's modules.
- `tools/tests/effect_picture_test.cpp`: the crop, the colors, the background, the frames, the file of the dots; with an install
  also the search, and a map with pictures that euddraft builds.
- `tools/tests/strings_test.cpp`: each kind of use follows its string in a move, a used string cannot be deleted, each edit
  is one undo step, the map saves and opens again.
- Snapshot cases in `tools/sdl_snapshots.py`: `assets-media-empty`, `assets-media-lists`, `assets-media-lists-light`,
  `assets-media-lists-scale2`, `assets-media-korean`, `assets-media-allfiles`, `assets-media-undo`, `assets-media-redo`,
  `assets-pictures`, `assets-pictures-empty`, `assets-pictures-undo`, `drop-sound-assets`, `drop-image-assets`, `map-assets-allfiles`, `files-double-click`, `map-files-search`,
  `map-text-input`, `text-input-cjk`, `map-data-strings`, `data-sfx-double-click`.

## Open questions

- Campaign media: no code in the Assets files is specific to a campaign's movies or sounds. The code does not say whether
  a campaign has its own media list.
- The References panel of the Assets workspace lists briefings only (`soundUsesOf`). Triggers that play a sound by its
  string are shown only as the note "The map's text names this file" (All files tab). The code does not say whether the
  Sounds tab is meant to show that note too.
- `src/smacker.cpp` and the WebM decoder sit with the portraits. The code does not show an Assets use for them.
