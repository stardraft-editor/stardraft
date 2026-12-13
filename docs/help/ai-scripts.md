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
  blocks, so that you can change it.
- Each script has an ID of 4 letters or digits. "Run AI script" runs the script by its ID. A script with the ID of a
  game script replaces the game's script in your map. A copy of a game script gets a new ID.
- Needs a location: Yes for a script that you run with "Run AI script at location". The blocks "at the location" use
  that location.
- Game scripts: kept (the default) puts the game's scripts in the file too, so "Run AI script" with a game script
  still works. Left out gives your scripts more room.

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
- Attack: clears the attack group, adds the units in it, gathers them and attacks.
- Start town: the usual start of a town script (wait, start the town, no default build, wait).
- Label: a name for a place in the script. The jump commands (Go to, Run and come back, Also run, ...) go to it.

Click a value to change it. Drag a block by its grip to move it, also into or out of a block that holds blocks.

## Room

The file can have at most 65,536 bytes of code (the game's jumps are 16-bit). With the game's scripts kept, about 8,000
bytes are left for your scripts. The workspace shows the room that is left. The game's copy of the file has about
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
