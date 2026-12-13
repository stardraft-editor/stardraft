# AI scripts

An EUD project can have its own AI scripts: the scripts that tell a computer player what to build, train and attack.
Make them in the AI Scripts workspace (the AI Scripts item on the left side bar of a project). Run them with the trigger block "Run AI
script" (or "Run AI script at location"): your scripts are in its list under "This project's AI scripts".

## How it works

The game keeps its AI scripts in one file, aiscript.bin. A map cannot carry that file, but an EUD map can copy a file
of its own over the game's copy in memory when the map starts. Build does this for you:

1. It makes generated/aiscript.bin in the project folder: your scripts and the game's scripts that you keep (see Game
   scripts below). This file is for this map only: other maps and the game's files do not change.
2. It adds the line `generated/aiscript.bin : 0x68C104, copy` to the project's dataDumper plugin. euddraft then copies
   the file over the game's when the map starts.

When the project has no AI scripts, Build makes no file and no line.

## What you can do

- Give a computer player a build order: New script, then Add a block > Ready-made > "Terran opening" (or Zerg or
  Protoss). Change the counts and the units. Then run the script with a trigger.
- Send attack waves: Add a block > Ready-made > "Attack every 90 seconds". Change the units in Units and the time of Repeat every.
- Change how the game's computer plays: Copy a game script, for example "Terran Expansion Custom Level", and change its
  build order, its attacks or its defense. Set its ID to the game's ID (TMCx) to replace the game's script in this map.
- Play differently by difficulty or by the enemy's race: If (with "the difficulty is") or By enemy race.
- Give the computer units: "Make a unit at" puts a unit on the map at once, as campaign scripts do.
- Guard or attack a place: set Needs a location to Yes, and run the script with "Run AI script at location". The
  blocks "at the location" use that location. New script… starts a script from the same list: Empty, or a ready-made group with its blocks, its name and, for the groups at the location, Needs a location. Add a block > Ready-made has Nuke here, Recall here (an Arbiter brings
  the AI's units at the location to itself), Recall then nuke here, Nuke here every 3 minutes, Harass here, Defend here and
  Disruption Web here: they set Needs a location to Yes.
- A spell that the AI has no block for (Dark Swarm, Psionic Storm, Plague, ...): use the trigger block "Order one unit
  to a location" in the Triggers workspace.
- Use the AI of a mod or of another map: Import from a file, and pick its aiscript.bin.

Each block shows what it does when you select it. Type in the search box of Add a block to find a block or a
command.

## Scripts

- New script makes a script that starts a town. Copy a game script makes a copy of one of the game's scripts as
  blocks, so that you can change it. Import from a file makes a copy of a script from an aiscript.bin file, for example
  of a mod.
- Each script has an ID of 4 letters or digits. "Run AI script" runs the script by its ID. A script with the ID of a
  game script replaces the game's script in your map. A copy of a game script gets a new ID.
- Needs a location: Yes for a script that you run with "Run AI script at location". The blocks "at the location" use
  that location.
- Game scripts: which of the game's scripts go in the file with yours.
  - Automatic (the default): the game scripts that the map's triggers run, then as many of the others as there is room
    for (the trigger action scripts and the melee AI first). Your scripts always get the room they need; when even
    they and the triggers' game scripts do not fit, the script shows how many bytes are too many.
  - Run by triggers: the game scripts that the classic triggers, the project's triggers and the project's code run.
  - Trigger actions and melee AI: the scripts that classic triggers use (Turn ON Shared Vision, Set Player to Enemy,
    ...) and the computer players of melee games.
  - Trigger actions: only the scripts that classic triggers use.
  - None: only your scripts.

  A trigger that runs a game script that the file leaves out is an error in the Triggers workspace.

## Blocks

A script runs its blocks from the top. Each block is one of the game's commands (Build, Train, Wait, ...) or a block
that holds blocks:

- If: runs Then when its condition is true, else Else. The conditions are the game's checks: the AI has a unit, the
  enemy has a unit, resources, game time, a random chance, the difficulty, and more.
- Repeat: runs its blocks again and again. Put a Wait in it (in each list of an If or By enemy race in it): an AI
  script that never waits stops the game. Build stops when a Repeat has no Wait.
- Repeat every: runs its blocks, waits, and runs them again. Times are in seconds at Fastest speed (the game keeps
  them in frames: 24 frames are about 1 second).
- In parallel: runs its blocks as a new thread of the script, at the same time as the blocks after it.
- By enemy race: runs the blocks of the enemy's race.
- Attack: clears the attack group, adds the units in Units, gathers them, runs Before the attack (for example a Wait)
  and attacks.
- Build step: builds until the town has the count in all (not that many more), then waits until the last one starts.
- Build order: a group of Build steps and the build and research blocks between them, in order.
- Start town: the usual start of a town script (wait, start the town, no default build, wait).
- Label: a name for a place in the script. The jump commands (Go to, Run and come back, Also run, ...) go to it.

A copy of a game script shows these blocks where the game's commands have their shapes, so a game script reads as its
build order, its attacks and its defense.

Add a block also has ready-made groups: attack waves every 90 seconds, and for each race the opening, an attack wave,
the defense and the army limits of the game's melee AI.

Click a value to change it. Drag a block by its grip to move it, also into or out of a block that holds blocks.

## Loops

A loop that never waits stops the game. Build stops when a script can run in a circle with no Wait in it (for example a
Label and a Go to it with no Wait between them).

## Room

The map copies its file into the game's own buffer for AI scripts, which is as large as the game's file (about 62,000
bytes). So the map's file can be no larger: about 57,000 bytes are left for your scripts with only the game scripts
that the triggers run. A copy of a melee AI uses 3,000 to 5,000 bytes. The workspace shows the room that is left.

## Limits

- The copy works with the EUD emulator of StarCraft: Remastered. All players run the same scripts: AI scripts do not
  desync.
- In a map, all AI scripts run as campaign scripts.
- The copy is made when the map starts. Run your scripts after the start (for example, in a trigger of "On every
  trigger cycle" after a short wait), not in the same moment.
- The game may keep the copied file for the next game in the same session. This is not tested yet.

## Sources and credits

The StarDraft 2 developers wrote this page from the game's own scripts (aiscript.bin and bwscript.bin, read by
StarDraft 2), PyMS (PyAI), euddraft's dataDumper plugin, and the community's AI command reference (by Nekron, Neiv and
Heinermann).
