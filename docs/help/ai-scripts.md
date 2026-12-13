# AI scripts

An EUD project can have its own AI scripts: the scripts that tell a computer player what to build, train and attack.
Make them in the AI Scripts workspace (the AI Scripts item on the left side bar of a project). Run them with the trigger block "Run AI
script" (or "Run AI script at location"): your scripts are in its list under "This project's AI scripts".

## How it works

The game keeps its AI scripts in one file, aiscript.bin. A map cannot carry that file, but an EUD map can copy a file
of its own over the game's copy in memory when the map starts. Build does this for you:

1. It makes generated/aiscript.bin in the project folder: the game's scripts and your scripts.
2. It adds the line `generated/aiscript.bin : 0x68C104, copy` to the project's dataDumper plugin. euddraft then copies
   the file over the game's when the map starts.

When the project has no AI scripts, Build makes no file and no line.

## Scripts

- New script makes a script that starts a town. Copy a game script makes a copy of one of the game's scripts as
  blocks, so that you can change it. Import from a file makes a copy of a script from an aiscript.bin file, for example
  of a mod.
- Each script has an ID of 4 letters or digits. "Run AI script" runs the script by its ID. A script with the ID of a
  game script replaces the game's script in your map. A copy of a game script gets a new ID.
- Needs a location: Yes for a script that you run with "Run AI script at location". The blocks "at the location" use
  that location.
- Game scripts: which of the game's scripts go in the file with yours.
  - All (the default): "Run AI script" with any game script still works.
  - Trigger actions and melee AI: the scripts that classic triggers use (Turn ON Shared Vision, Set Player to Enemy,
    ...) and the computer players of melee games. About 35 KB more room.
  - Trigger actions only: about 57 KB more room.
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

The file can have at most 65,536 bytes of code (the game's jumps are 16-bit). With all the game's scripts, about 8,000
bytes are left for your scripts. A copy of a melee AI uses 3,000 to 5,000 bytes, so set Game scripts to keep fewer of
the game's scripts when you need more room. The workspace shows the room that is left. The game's copy of the file has about
24,000 bytes more room in memory, so a file in this limit always fits.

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
