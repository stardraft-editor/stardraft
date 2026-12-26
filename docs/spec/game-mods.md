# Game mods

Status: current (master, December 2026). Experimental: no mod made here was run in the game yet.

## Purpose and users

A game mod is a folder of files that take the place of the files of StarCraft: Remastered. A mod loader starts the game
with the folder. This area covers how StarDraft makes, opens, edits and exports such a folder. Version 1 edits the `.dat`
files. Cosmonarchy BW, a mod of the 1.16.1 game, is another area (mods.md).

Users: modders (STRATEGY.md, STR-3).

## Behavior

### The folder

- SCR-1: A mod is the folder that the mod loader Samase takes (`samase.exe <folder>`). Its files are at the game's own paths
  (`arr\units.dat`, `rez\stat_txt.json`, `scripts\iscript.bin`, ...). What is known of the loader, and from where, is in
  `docs/dev/research-game-mods.md`.
- SCR-2: StarDraft puts no file of its own in the folder, and writes no file that the user did not change.
- SCR-3: A folder is a mod when it has one of the folders at the top of the game's paths, or `samase` or `firegraft`, in any case of
  letters (`GameMod::isMod`). A folder with a `project.stardraft` or a `.eds` file is a project and not a mod.
- SCR-4: A new mod needs an empty folder or a folder that is not there yet. It gets an empty `arr` folder.

### The .dat files

- SCR-5: A table of a mod has the game's values, and then the values of the mod's `arr\<name>.dat` when the mod has that file. The file is
  found in any case of letters, and a save keeps its name.
- SCR-6: A file in the game's own format has the size of the game's file. A save writes the whole file in that format. All bytes
  that no edit changed stay.
- SCR-7: A file in Samase's extended format (it starts with `Dat+`) or with another size does not open: its tab says why. Nothing
  writes that file.
- SCR-8: A file with no changed bytes is not written. A table with the game's values gets no file, and a file that an edit made goes when
  its last edit goes. A file that the mod had stays, also with the game's values.
- SCR-9: When another program changed the file after StarDraft read it, the save writes nothing and a box says why, as
  for each save that fails.

### Export

- SCR-10: Export mod writes a copy in a new folder with the mod's name, in the folder that the user selects. Each file is the same, byte for byte, at the same
  path. Files and folders whose name starts with a dot (`.git`) and links are left out.
- SCR-11: The export's folder must be empty or not there yet, and outside the mod's own folder. A mod with no files has no export.
- SCR-12: The export warns of a `.dat` file that is not extended and has a wrong size.

### In the program

- SCR-13: File > Mod has New mod, Open mod, Export mod and Open mod folder. The last two are gray in another tab. New and Open need the
  game's files. A mod's folder also opens from the command line, from a drop on the window, and from Recent projects, where mods are listed too.
- SCR-14: A mod opens in a tab of its own, "<folder> (mod)". A mod that is open already shows its tab.
- SCR-15: A mod's tab has the Data workspace and Help only. It has no map: the commands of maps and projects are gray and do nothing.
- SCR-16: The Data workspace of a mod has the ten .dat tabs. It has no Strings and Buttons tabs, no Rename, no Display, Requirements and Players
  sections, and no "Not shown on the map" chip.
- SCR-17: In a mod no field is read-only: the reasons of DAT-36 are of EUD maps. The values that crash the game (DAT-113) are refused as in a project.
- SCR-18: Each change is written to the mod's file at once and is one undo step (DAT-40). A value being typed goes into its own mod before a tab switch, a
  close and the end of the program.

## Invariants

- SCR-I1: No file of a mod loses data: a file that StarDraft cannot read in full is never written (SCR-7, SCR-9).
- SCR-I2: The core (`game_mod.cpp`) has no platform calls.

## Deliberate tradeoffs

- The folder is the mod, with no StarDraft project around it, so that other modding tools and version control work on the same files.
- StarDraft does not include Samase or its plugins: Samase is closed source and gives no license to share it. The user gets it.

## Non-goals

- The extended `.dat` format, game text (`rez\stat_txt.json`), buttons and requirements (`.fgp`), graphics, and AI and iscripts of a
  mod. Such files stay as they are and go into the export.
- Starting the game with the mod, and packing the mod into one program: the loader does both (`--pack`).

## Code map

- Library: `include/stardraft/game_mod.h`, `src/game_mod.cpp` (`GameMod`), on `DatTable` (data-editor.md).
- Core: `apps/editor/core/documents.inc` (`openGameMod`, `activeGameMod`, `gameModCommand`), `data_model.inc` (`loadModTables`,
  `dataSaveTable`), `menu_model.inc`.
- SDL program: `apps/editor/sdl_project.inc` (the commands), `sdl_data.inc` (the form in a mod), `sdl_pending.inc` (`setWorkspace`).

## Tests

- `tools/tests/game_mod_test.cpp`: each value of each `.dat` changed, saved and read back; the files that stay; the extended format; another
  program's change; the export's files. With an install folder it also uses the game's own files.
- Snapshot cases in `tools/sdl_snapshots.py`: `mod-data`, `mod-data-edit`, `mod-data-typing`.

## Open questions

- Whether the loader reads a `.dat` of the classic size as StarDraft writes it was not tried in the game.
