# Projects

Status: current (master, December 2026).

## Purpose and users

An EUD project is a folder that holds a map, the code and data that euddraft builds into a playable map, and StarDraft's
own files. This area covers: the project file, the tabs and modes of a project, Build with euddraft, debug and trace
builds, epTrace, the Project page and project import.

Users: EUD mappers (STRATEGY.md, "Users") use all of it. Classic mappers do not need a project: a map that they open by
itself stays a classic map. Modders use the same Build for their own .dat edits.

## Behavior

### The project file and the folder

- PRJ-1: A project is a folder with `project.stardraft`, a text file in euddraft's `.eds` syntax: `[section]` headers
  and `key : value` lines.
- PRJ-2: `[project]` is the first section. It holds `name` and `map` (the map to edit), and may hold `output`, `debug`,
  `trace` and `remake`. Inside the program, `[project]` is the `.eds`'s `[main]`, and `map` is its `input`. The protected
  terrain and the doodad pins are in the map's data (FMT-93), as for any map.
- PRJ-3: Every other section is one euddraft plugin or one script. A section whose name ends in `.eps` or `.py` is a
  script; the section name is the script's path.
- PRJ-4: The file is written as UTF-8 without a byte order mark, with CR LF line ends, and a header comment.
- PRJ-5: A line in a section that StarDraft does not write stays as it is when the project is saved. Sections that
  StarDraft does not manage (for example `[MSQC]` lines written by hand, other euddraft plugins) stay too. Blank lines are not kept.
- PRJ-6: New project: `EudProject::create` makes `<parent>/<name>/` with `scripts/main.eps`, the map copied in as
  `<name>.scx`, and the sections `[main]` (`input`, `output: <name>_EUD.scx`), `[eudTurbo]` and `[scripts/main.eps]`.
- PRJ-7: A project name cannot be empty and cannot hold `\ / : * ? " < > |`. The folder must not exist, or must be empty.
- PRJ-8: Opening a project reads `project.stardraft` when it is in the folder. A folder with only a `.eds` (or a `.eds`
  file) opens too: StarDraft reads the `.eds` and writes `project.stardraft` from it. A `.eds` without `[main]` and a
  project file without `[project]` do not open.
- PRJ-9: A project whose `name` is missing or is "project" is named after its folder.
- PRJ-10: `<name>.eds` is made by Build from `project.stardraft`. Changes to the `.eds` are lost.
- PRJ-11: The settings that only StarDraft knows (`debug`, `trace`, `remake`; an older project's `doodadpins`, `protectedterrain`) are not
  written to the `.eds`.
- PRJ-12: `output` is kept relative to the project folder when the file is inside it, else as a full path. The Project
  page sets it, adds `.scx` when there is no extension, and the folder is made at build time.
- PRJ-124: Browse at Source map on the Project page gives the project another `.scx` or `.scm`. `map` is kept as `output` is
  (PRJ-12), and no map file is copied or changed. The new file is checked first (it opens, Brood War format, not
  protected, not the output file), then the open map gets its save question, then the project opens again in its tab's
  place. It is refused for an unsaved project and for a shared map.
- PRJ-125: When two versions of a file conflict, OneDrive keeps one as `<file>-<computer>`. When a project opens, the
  program looks for such copies, with this computer's name, of the project file, the map, the scripts in the folder and
  the files of PRJ-13 (`EudProject::syncCopies`). For each one that differs from its file, a question shows both versions
  with their dates and sizes: Use sync copy, Keep current file or Decide later. The version that is not used gets a
  backup name, `<file> (backup <date> <time>)`, and no file is deleted. Decide later changes nothing, and the question
  comes again at the next open. Copies that hold another computer's name are not found.
- PRJ-126: An edit in the Triggers workspace goes into `triggers.json` 1.5 seconds after the last edit, and at most 10
  seconds after the first one that waits. A save of the map, a build, another tab, a close and the end of the program
  write it at once. A crash can lose the edits that wait.
- PRJ-128: A write of `triggers.json` that fails (another program holds the file) is tried again every 5 seconds until it
  works, and the edits stay in the program. The third failure in a row shows a message that the triggers are not saved,
  and a Save shows it each time. A close or the end of the program then puts the edits in a backup file and asks: Try
  again, Close anyway or Cancel. When a newer version of the program saved the file, or it could not be read, edits are
  never written, and the first edit shows a message.
- PRJ-127: Before the program writes `triggers.json`, or saves the map over its own file (Save, and Build's save), it
  checks if another program changed the file since it was read or written here: `triggers.json` by its content, the map
  by its time and size. Then a question comes first. For `triggers.json`: Load changed file or Keep my version. For the
  map: Save or Cancel. The other version stays beside the file with a backup name. The other files of a project (`dat/`,
  `project.stardraft`) have no such check.
- PRJ-13: Where each part of the project is stored: the .dat edits in `dat/<name>.dat` (a complete .dat; none when
  nothing is edited), the other tables' edits in `dat/strings.json`, `requirements.json`, `buttons.json` and
  `unit_display.json`, the triggers in `triggers.json`, the music tracks and dot images in `media.json`, the AI
  scripts in `aiscripts.json`.
- PRJ-14: The code that StarDraft generates is in `generated/` and is listed in the `.eds` as sections named
  `generated/<file>`. A section in `generated/` is not a script that the user edits; it cannot be moved or removed on
  the Project page.
- PRJ-15: Generated sections come right after `[main]`, before the scripts, so the scripts run with the edited values in
  place. The code of the .dat edits comes first, then the other generated code. `generated/remake.eps` comes before
  `generated/triggers.eps`.
- PRJ-16: `generated/triggers.eps` imports its helpers from `generated/sdlib.eps`, a file that Build writes beside it
  (it is not a plugin: it has no section).
- PRJ-17: A generated file with nothing to say is removed, with its section: no .dat edits, no triggers, no remake units,
  no AI scripts.

### Linked scripts and the script list

- PRJ-18: A script can be linked from anywhere on disk. Its section name is its path relative to the project folder
  (`../shared/main.eps`) when it is on the same drive, else its full path.
- PRJ-19: StarDraft never writes to a linked file. Build, remove and move do not change it. Removing a link removes
  only the section; the file stays on the disk.
- PRJ-20: euddraft loads a linked script from its place, and the files that it imports from its own folder.
- PRJ-21: The Project page lists the scripts in build order. The first one in the list runs first. A script can be moved
  one place up or down; it cannot move past a generated section.
- PRJ-22: Euddraft plugin sections that the page sets up elsewhere (`eudTurbo`, `unlimiter`, `noAirCollision`,
  `bgmplayer`, `dataDumper`, `MSQC`, `chatEvent`) are not in the script list. Other plugin sections show as "euddraft plugin".
- PRJ-23: A script row shows when its file changed, and says "after the last build" when the file is newer than the output map.
- PRJ-24: A script whose file is not there is marked on the page. Build stops before euddraft and names the file ("the
  linked file ... is not found"), and tells the user to put the file back or to remove it.
- PRJ-25: File > Project > Add script makes a new script with an empty `onPluginStart` (when the file does not exist),
  or adds an existing one. A file outside the project folder keeps its full path.
- PRJ-26: A failed build whose log names a module and a line ("Module "x" Line 3") selects that script on the Project
  page and writes the file and the line to the log and the status bar. An error in the triggers' generated code selects
  its block in the Triggers workspace instead.

### Build

- PRJ-27: Build (File > Project > Build, Ctrl+B) is only for a project. In a classic map it is not there.
- PRJ-28: Build runs these steps in this order: music and dot images, the triggers' code, the .dat edits and the other
  tables' edits, the AI scripts, the remake code, the map saved into the project, the map that euddraft gets, then
  euddraft. The first step that fails stops the build and is named (`failedStep`).
- PRJ-29: The editor and `stardraft-cli project-build` run the same steps (`prepareBuild`, `compileBuild`).
- PRJ-30: Before the steps, Build writes the text that the user is typing in the map pages, the Briefing and the Data
  workspace into their data. A value in the Data workspace that is not a number stops the build.
- PRJ-31: A protected map is not built.
- PRJ-113: A project's map that has StarDraft's own files (FMT-28: the notes, the layers, the history, the map's data) is
  not what euddraft gets, because euddraft copies each file of the map into the built map, and the players would get them.
  euddraft gets a copy without these files (`generated/<map>`).
- PRJ-32: The build uses the triggers, tables and strings as the editor has them open. When a file did not load in the
  editor (a broken `triggers.json` or .dat file), Build reads the file again. A triggers file that still does not load
  stops the build, with a request to repair it.
- PRJ-33: A game table that does not load stops the build only when the project has edits for it. Without edits, nothing is lost.
- PRJ-34: A trigger with an error in the checker stops the build. The log lists each problem as `Trigger "name": message`.
- PRJ-35: A map that StarCraft will not start (no start locations, wrong players) gets a question first: Build or Do not
  build. A map without start locations asks the start-location question (place them, save anyway, cancel). A test run
  never builds such a map.
- PRJ-36: The map is saved into the project when it is changed, when it is not saved at the project's map path, or when its
  slots are not saved.
- PRJ-37: Build writes the `.eds` and runs euddraft in the folder of the `.eds`, with the `.eds`'s file name as the argument.
- PRJ-38: A build succeeds when euddraft exits with code 0 and prints no line with `[Error]` or a Python `Traceback`. On
  Linux and macOS, a crash of euddraft (a signal) is an error that says so.
- PRJ-39: The build runs on a thread. Its output goes line by line into the Log. Only one build runs at a time; Build
  and the top bar's button are gray while it runs.
- PRJ-40: A new build clears the errors of the last build in the Log. Lines of the Log that report an error show as errors.
- PRJ-129: In the open Log, a line of the newest build that names a line of the triggers' code is a link (the accent
  color, underlined). A click on it, or Enter with the caret in it, selects its block in the Triggers workspace, as the
  failed build did (PRJ-26). A drag selects text. An older build's lines are no links: their line numbers are of other code.
- PRJ-41: Build uses StarDraft's own copy of euddraft. When there is none, the first build downloads the newest release.
- PRJ-42: A new project has EUD Turbo on (`[eudTurbo]`). The Project page shows it, More units and sprites
  (`[unlimiter]`), Air units do not push apart (`[noAirCollision]`), New graphics for preplaced units, Debug
  mode and Freeze protection as options. With elements on the map, the triggers do the work of `[unlimiter]` (TRG-381).
- PRJ-43: Freeze protection is on unless `[freeze]` has a `freeze` line (`freeze : 0`). It is on in a new project. On
  macOS the option is off and disabled, and the `.eds` always has `freeze : 0`, because euddraft's freeze crashes there.
- PRJ-44: Build writes the keys and buttons that the triggers read to `[MSQC]`, and the chat texts to `[chatEvent]`
  (and `[MSQC]`). Lines in `[MSQC]` that the user wrote stay, and so does a `[chatEvent]` section of the user's own (TRG-74).
  Build also writes `QCDebug : false` (TRG-174).
- PRJ-45: When the project has AI scripts, Build writes `generated/aiscript.bin` (the game's `aiscript.bin` with the
  project's scripts) and adds a `[dataDumper]` line that loads it when the map starts. Other `[dataDumper]` lines stay.
  With no AI scripts, the file and the line are removed.
- PRJ-46: Build makes the music tracks' and dot images' code from `media.json` before the triggers' code.

### New graphics for preplaced units (remake)

- PRJ-47: The game makes preplaced units before the .dat edits run, so they keep the old graphics. With the option on,
  Build takes each preplaced unit whose type the edits give other graphics out of the map that euddraft gets
  (`generated/<map>`), and `generated/remake.eps` makes the unit at the start. The project's map does not change.
- PRJ-130: When a player has a custom RGB color, or the map has a CRGB section and the triggers' code changes player colors
  (Change player color, a write to the properties Unit color and Minimap color or to 0x581D74 to 0x581DE1; a read does not
  count), Build writes `generated/player_colors.py`. It takes the CRGB section out of the built map, because StarCraft:
  Remastered does not read the EUD colors of any player when the map has it. At map start it writes, for each player with an
  RGB color or a color number, the number of the fixed palette color that looks nearest (CIE L*a*b*) to
  0x581D76 + 8 x player (units; the game reads the first of the 8 bytes) and 0x581DD6 + player (minimap). It runs before the
  triggers. The project's own map keeps CRGB.
- PRJ-131: Random and Player's choice exist only in CRGB, and no palette color is near Pink, Navy and Magenta. Build says which
  players of a map of PRJ-130 get another color than Map properties shows. The colors of pictures (AST-73)
  are in CRGB with their exact RGB. When CRGB has to go, or the triggers change player colors, `player_colors.py` gives those players the
  nearest palette color, and Build says so. It also says which players they are when triggers change colors.
- PRJ-48: The remake code makes the units in the map's UNIT order, on their place, for their owner and with their values
  (hit points, shields, energy, resources, hangar, cloaked, burrowed, lifted, hallucinated, invincible).
- PRJ-49: The units' records are in `generated/remake_units.py`, a Python module of data. The code is one loop over the
  table, so the code does not grow with the number of units.
- PRJ-50: Each different set of values is one unit property of the map (64 in a map). A unit with default values gets
  `CreateUnit`. Units whose values need more than the free properties stay in the map.
- PRJ-51: A unit stays in the map, with the old graphics, in these cases: in a transport, linked to an add-on or a Nydus
  Canal (both units of the link), a unit type above 227, on or past the map's edge, and no free unit property. Build
  counts each case in the Log.
- PRJ-52: The free unit properties are the map's free ones (from UPUS) less those that the project's scripts use
  (`CreateUnitWithProperties` or `UnitProperty(` in the scripts, the files beside them, and the `scripts` folder).
- PRJ-53: When the map's `.eds` was not made by Build (for example by `euddraft_tool compile`), `remake.eps` is left out of
  the `.eds`, because the units would be in the map twice.
- PRJ-54: A project map in the `generated` folder is never removed or written over. If there are units or
  StarDraft's own files (PRJ-113) to leave out, Build stops and asks the user to move the map.
- PRJ-55: The map view's Edited graphics (VIEW-72) uses the same plan as Build to mark the units that keep the old
  graphics (VIEW-73).

### Debug mode and epTrace

- PRJ-105: Show element errors is on the Project page when the project has a text, an icon or a menu in Elements (TRG-334).
- PRJ-64: Debug mode is one option on the Project page and the bug button beside Build (SHL-60). It turns the index checks
  (PRJ-56) and the trace (PRJ-57) on or off together. It shows as on when a project has one of them, and Build then turns on both.
- PRJ-56: The index checks (`debug: 1` in `[project]`) make the triggers' code check list indexes that the game works out. An
  index out of range shows a message, and the triggers use the first item. They also check addresses (TRG-72). The key is not written to the `.eds`.
- PRJ-57: The trace (`trace: 1` in `[project]`) is written to the `.eds` as euddraft's `debug: 1`, and only when it is on.
  euddraft then writes `<output>.epmap`, an id for each script line that the code records.
- PRJ-58: A build with the trace off removes an old `.epmap`, because it does not fit the new map.
- PRJ-59: epTrace (`epTrace.exe` beside `euddraft.exe`) exists only on Windows. It reads StarCraft's memory, so it starts with
  administrator rights. It starts only when the `.epmap` exists.
- PRJ-60: epTrace writes `<output>.epmap.prof` when its window closes. The program checks every 500 ms whether epTrace
  has ended, then writes a summary to the Log (the top 10 lines by samples) or says why there is no report.
- PRJ-61: A report with no samples gets its own message: code that runs only at map start cannot be seen.
- PRJ-62: The Project page shows the report's top 15 lines with their percentage. A click on a line selects its block in
  the Triggers workspace, when that line of `generated/triggers.eps` has the same text now, else opens the script.
- PRJ-63: Paths in epTrace's files are Windows paths. They compare equal whatever the letter case and separators.
- PRJ-132: After a build with Debug mode on, StarDraft waits for StarCraft.exe and looks for the map in its memory. It only
  reads the memory, and only then. The table with the running line starts with the 16 bytes H1 of the `.epmap`. It is
  read each 5 ms: an entry for each function that is called, 0 between the trigger cycles. When the same entries, not 0,
  stay for 1 second, or the map goes and a new "EUD ERROR: 0x…" text is in the memory, the game stopped there. The
  Log then has the error's code and the block's name as a link, and the Triggers workspace shows the block: the nearest line of
  `generated/triggers.eps` that called the line that stopped the game. The block has a red outline, the error sign and the
  text "StarCraft stopped here: EUD error 0x…", until the next build or a change of the block. A new build ends the watch before it. When Windows
  does not permit the read, the Log says it one time. With more than one StarCraft.exe, StarDraft looks in each of them.
  When the game stopped and there is no new code, the only code in the memory is the error's (the same error came before).
- PRJ-133: Find EUD error (TRG-380) has the code filled in when a running StarCraft shows one error now.

### Running other programs and euddraft copies

- PRJ-65: `runProcess` starts a program with the arguments as they are (no shell), no console window and no input. It
  gives its output line by line, stdout and stderr merged, and returns the exit code, or -1 when it cannot start.
- PRJ-66: StarDraft keeps its own copies of euddraft, one folder for each version, in `euddraft/<version>/` under the
  program's data folder (`%LOCALAPPDATA%\StarDraft` on Windows, `~/Library/Application Support/StarDraft` on macOS,
  `$XDG_DATA_HOME` or `~/.local/share/StarDraft` on Linux).
- PRJ-67: The copy to build with is the chosen one if it exists, else StarDraft's newest copy. Copies of EUD Editor (Windows) are
  listed but never used for a build.
- PRJ-68: A version is read from the `VERSION` file beside `euddraft`, not from the folder name. Versions compare as
  dotted numbers.
- PRJ-69: The newest release comes from the GitHub releases of `armoha/euddraft`, and the asset of this platform. It
  downloads with `curl` and unpacks with `tar` (Windows and macOS) or `unzip` (Linux).

### Documents, tabs and modes

- PRJ-70: A tab is a map. A tab is in project mode when it has a project, else in classic mode. A page tab (the start page,
  the New page) is neither.
- PRJ-71: The project commands (Build, project folder, Add script, Project settings, the Data, Triggers, Project and AI
  scripts workspaces, the triggers' code view, the Data table and entry commands) are only for project mode. They are
  gray in a classic map.
- PRJ-72: A classic-data command (Map data, classic triggers) is for a classic map. In a project, it is there only when the
  project's map has that data (a classic map that became a project keeps it).
- PRJ-73: `openProject` accepts a folder, `project.stardraft` or a `.eds`. A project that is open already is not opened
  again: its tab comes to the front.
- PRJ-74: A project's map opens with the game's data, never with a mod's data. A map of a mod is never a project.
- PRJ-75: Opening a map file whose folder has a project file (or a `.eds`) that names the same map opens the project.
- PRJ-76: A dropped `.scm`, `.scx`, `.chk`, `.stardraft`, `.eds` or folder opens. For any other file the status bar says it
  is not a map or a project.
- PRJ-77: Paths of open documents compare as text (letter case where the system ignores it, slashes, a trailing separator)
  with no disk access, because a network share can make a disk access wait.
- PRJ-78: A project that is opened is listed in the recent projects, not in the recent maps.
- PRJ-79: A restart writes the maps and projects that are open to the setting `Reopen`; the new program waits up to 15
  seconds for the old one to end, then opens them.

### New projects

- PRJ-80: The program does not start with an unsaved project (the start page shows: SHL-64). The start option `--untitled`
  (a snapshot run) makes one: a 128 x 128 Badlands map in a folder under the unsaved root, `<process id>-<time>/Untitled/`.
- PRJ-81: An unsaved project that nobody changed is replaced when a file opens. Changed means: the map is modified, can undo,
  `triggers.json` exists, `dat/` has a file, or there is more than one script.
- PRJ-82: Closing an unsaved project without saving deletes its folder. Folders of unsaved projects whose program
  does not run any more are deleted (the process id is the folder's name) only when `newUntitledProject` runs (`--untitled`).
  A test run does not do this.
- PRJ-83: Save for an unsaved project asks for a name and a folder. Everything moves to `<folder>/<name>/`; the map and the
  files that have the name get the new name; `Untitled_EUD.scx` and `Untitled.eds` are not copied. The tab goes on as the
  saved project, and the old folder is deleted.
- PRJ-84: File > New > EUD map takes the name, the location, the output file and "Start from" (the open map or a new blank
  map, 128 x 128 Badlands). A project from the open map moves that map into the project.
- PRJ-85: The open map must be a Brood War map (it must have UNIx) to become a project, and it must not be protected. The
  map's classic triggers, settings and briefings stay in the project's map. A map of a mod is refused (MOD-15). When
  the map has its own unit, weapon, upgrade and technology values (entries that do not use the defaults), a question
  asks whether they move to the Data workspace. Move: the values of those entries, and of the weapons of those units
  when they differ from the defaults, go into the project's .dat values (classicSettingsToDat), and the map's
  settings get the default values in their place (a unit keeps its own settings for its name; upgrades and
  technologies use the defaults). A move that fails does not stop the project: the map keeps its values and the
  message says so. Unit test `dat_test` (settings to .dat).
- PRJ-86: The dialog shows the folder that the project will make, with each file and what it is.

### Project import

- PRJ-95: File > Import project reads an EUD Editor 3 project (`.e3s`), an EUD Editor 2 project (`.e2s`, `.e2p`) or a
  euddraft project (`.eds`, `.edd`), and makes a new project from it.
- PRJ-96: The import has two steps in the library: `scanImport` says what each part holds and how it comes over; `importProject`
  makes the project. The wizard has four steps: Project, Map, Parts, Summary. Next is off until the step is complete.
- PRJ-97: A part comes over in one of three ways: as StarDraft's own data (Native), from the old editor's last build folder
  (Build), or not at all (None, with the reason).
- PRJ-98: The parts are: `.dat` values, texts, button sets, requirements, status panels and wireframes, scripts, code that
  only the old editor makes, other files, euddraft plugins, notes for entries, build settings and unsupported parts. The
  user can leave out each part.
- PRJ-99: The import never changes the old project. It writes only into the new project's folder.
- PRJ-100: The new project is made with `EudProject::create`, so the same name rules apply. The output map is
  `<name>_EUD.scx` in the folder, unless the user keeps the old output path.
- PRJ-101: A script comes over as written in the file (to edit) or, when a matching build folder is found and some script
  needs it, from the old editor's last build. The second is the default only for `.e3s` projects.
- PRJ-102: A path in the old file that is a network path or a device path is not used. A file or folder name from the old
  file is made safe (no folder parts, no characters that Windows refuses).
- PRJ-103: The result lists what came in and what did not, with the reason. A part that the user left out is listed as "not selected".
- PRJ-104: The import is marked "Experimental" on each step. The first step says that the old project does not change and
  has Report feedback.
- PRJ-104a: EUD Editor 2's extra .eds text (`extraedssetting`) is all its lines, up to `extramainsettings` or the end of
  the plugin settings, as EUD Editor 2 reads it. Its sections become plugins or scripts. The lines of `extramainsettings`
  go into [main]; a line for a setting that the project sets itself (input, output, debug) is reported, not added.
- PRJ-104b: The map's own unit, weapon, upgrade and technology values (its settings sections, as in PRJ-85) go into the
  project's .dat values, and the map's settings get the game's values in their place: each value is in one place, and
  the Data workspace shows the value that the game uses. Where the old project also changes a value, the value is the
  one its build gave: EUD Editor 2 adds its change to the map's value (its writes are Add and Subtract; a Subtract
  stops at 0); EUD Editor 3's value stays (it sets its values). A unit type that the map places (or a subunit of one)
  keeps its hit points and shields in the map too: the game makes those units before the .dat edits run. A map with
  files that StarDraft cannot read back (a protected map) is not written: it keeps its values, and the report says so.
  `tools/import_data_check.py` applies the map's settings, then EUD Editor 2's writes.

## Invariants

- PRJ-I1: The project's own map and files are the source of truth. Everything in `generated/`, and the `.eds`, can be made
  again from them. Build can delete or rewrite them.
- PRJ-I2: StarDraft never writes to a linked script, and never to a file of the old project that an import reads.
- PRJ-I3: Build never leaves the project's map changed by the remake step: only the map that euddraft gets loses units.
- PRJ-I4: The generated code is deterministic: the same project gives the same code and the same `.eds` each time.
- PRJ-I5: A failed step stops Build before euddraft runs, and names the step. Euddraft never runs with a missing script.
- PRJ-I6: An unsaved project's folder is under the unsaved root only, and only a deleted-process folder is cleaned at start.
- PRJ-I7: euddraft's own settings that StarDraft does not know stay in the project file as they are.

## Deliberate tradeoffs

- PRJ-T1: StarDraft builds only with its own copy of euddraft (one folder for each version). Copies of EUD Editor and of
  the user are listed, not used, because their versions are not ours to manage. We give up building with a copy that the
  user prepared (see Open questions).
- PRJ-T2: The remake option takes units out of the map that euddraft gets and makes them in code. This is the only way
  to give a preplaced unit new graphics, because the game makes preplaced units before the .dat edits run. We give up
  exactness for the units in the cases of PRJ-51, which keep the old graphics.
- PRJ-T3: The remake table is a Python module (data only), not an epScript list, because in epScript each value of a
  list is an object of its own.
- PRJ-T4: Freeze is off on macOS, whatever the project says, because euddraft's freeze crashes there. The project keeps the setting.
- PRJ-T5: A linked script stays where it is and is never copied, so that a shared library has one copy. The cost: a
  moved file stops the build until the user links it again.
- PRJ-T6: The project file is the `.eds` syntax, so that euddraft can build the folder by itself and other tools can read it.
- PRJ-T7: The import is experimental and reads only; it does not try to be exact for every old project. The wizard shows
  what each part gives before it makes anything.
- PRJ-T8: Background music and Files in memory are not on the Project page (`kProjectMusicAndFiles` is false). A project
  that has the sections keeps them, and Build uses them.

## Non-goals

- No building of a classic map. Only a project is built.
- No change of a file that the user linked or imported from.
- No own build system: euddraft builds. StarDraft makes its input.
- No import into an existing project, and no export back to EUD Editor.

## Code map

- `include/stardraft/eud_project.h`, `src/eud_project.cpp`: the project file, sections, scripts, plugins, remake plan, `.eds`.
- `include/stardraft/euddraft.h`, `src/euddraft.cpp`: copies, release download, running a build.
- `include/stardraft/player_colors.h`, `src/player_colors.cpp`: the player colors of an EUD map and their code.
- `include/stardraft/project_build.h`, `src/project_build.cpp`: the steps before euddraft (`prepareBuild`, `compileBuild`).
- `include/stardraft/eptrace.h`, `src/eptrace.cpp`: epTrace's report.
- `include/stardraft/game_watch.h`, `src/game_watch.cpp`, `apps/editor/core/game_watch.inc`: the map in a running StarCraft.
- `include/stardraft/process.h`, `src/process.cpp`: `runProcess`.
- `include/stardraft/project_import.h`, `src/project_import.cpp`, `src/nrbf.cpp`, `src/import_ee2_triggers.cpp`, `src/import_ee3_*.cpp`,
  `apps/editor/core/views_import_project.inc`.
- `apps/editor/core/project_build.inc`, `apps/editor/sdl_build.inc`: the editor's Build (questions, thread, Log).
- `apps/editor/core/project_page.inc`, `views_project.inc`, `apps/editor/sdl_project.inc`: the Project page.
- `apps/editor/core/views_new_project.inc`: the New EUD project dialog.
- `apps/editor/core/documents.inc`: tabs, modes, `openProject`, `openAny`, unsaved projects, restart.
- `tools/euddraft_tool.cpp`: a command line for euddraft and projects.

## Tests

- `tools/tests/trigger_test.cpp`: Build of triggers, the Debug, Trace and Freeze settings in the file and the `.eds`, linked
  scripts, `scriptError`, a missing linked file, epTrace's report (`eptrace::parse`).
- `tools/tests/dat_test.cpp`: a project with .dat edits compiled by euddraft, the remake plan and its cases, reopening a project.
- `tools/tests/import_test.cpp`, `import_ee2_test.cpp`, `import_ee3_*_test.cpp`: the import of each kind.
- `tools/tests/platform_test.cpp`: the Log's text with the user's name made generic.
- Snapshot cases (`tools/sdl_snapshots.py`): `dialog-newproject`, `dialog-import-1` to `dialog-import-4`, `import-project`,
  `project-scriptpreview`, `project-topbar`, `untitled-project`, `data-newproject-build`, `map-tabs`, `drop-project`,
  `project-script-reopen`, `map-dialog-message-build`.

## Open questions

- `compileBuild` passes no chosen euddraft copy, so the editor builds with StarDraft's own newest copy. The code does not show
  a place in the Project page where the user chooses a copy.
- `runProcess` on Windows puts each argument in double quotes with no escape for a quote inside it. The code does not show
  whether a path with a quote can occur (a file name cannot hold one on Windows).
- `setPlugin` puts a new plugin section right after `[main]`, but `setSectionLines` puts a new section after the
  generated sections. The code does not say whether the order of plugin sections matters for euddraft.
- A script that fails in a mod's map: projects never use mod data (PRJ-74); the code does not say what a user sees who
  wants a project for a Cosmonarchy map.
