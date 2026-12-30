# Product strategy

What StarDraft 2 is, who it is for, and how we decide what goes in. The rules have the prefix STR. The details of the
product principles are in `docs/dev/PRINCIPLES.md`; this document gives the strategy that they come from.

## What StarDraft 2 is

**The map editor that StarCraft never had.** One program for classic maps and EUD maps. A user makes the terrain,
the units, the game data and the triggers in one workflow: Map, Data and Triggers are workspaces of one program, not
separate tools.

StarDraft 2 replaces a set of tools that mappers use today: a classic editor (SCMDraft, StarEdit), an EUD editor
(EUD Editor 2 and 3), euddraft and text editors for epScript, data editors (DatEdit, PyMS) and mod tools.

## Users

Six user groups. Each group is a full user of the program, not a step to another group.

| Group | Needs | Keeps (a change must not take these) |
| --- | --- | --- |
| Melee mappers | Fast terrain tools, balance aids (pathing, town areas, resource areas), valid maps. | Classic maps with no EUDs: up to 3,400 units, save and load, replays. No EUD controls on a melee map. |
| UMS scenario mappers | Classic triggers that are fast to edit, also hundreds of them; locations; strings and sounds. | Classic triggers with no EUD work. |
| Campaign makers | All maps of a campaign together, with the same settings and story. | The same settings and story across the maps of a campaign. |
| New EUD mappers | Changes to game data and new triggers without code. | Typed blocks in plain sentences, help on each block, clear errors. No raw numbers where a name or a picker can be. |
| Experienced EUD mappers | Their own epScript (.eps) files, fast builds, debug tools. | Their own .eps files, used as written. Clean, readable, deterministic code from the blocks. Raw values one step away. |
| Modders | Their own MPQs and data files, for StarCraft 1.16.1 and Remastered. | Rules that come from the game's data, thus they also work with a mod's data. |

- STR-1: Classic maps are a full product, not a legacy path. The program never pushes a classic user to an EUD
  project, and a classic map never gets EUD controls or EUD output.
- STR-2: An EUD feature shows only in an EUD project (or where the map already uses it). A user who does not need
  EUDs does not see them.
- STR-3: Modders come after 1.0 as a full group. Mod support that exists now (Cosmonarchy BW) is built into the
  program and uses the same rules as the vanilla game (see mods.md). StarCraft: Remastered mods have a first,
  experimental version: their .dat files (see game-mods.md).

## What the product must be

These are the pillars. A change that weakens one of them is drift.

- STR-10: **A control agrees with its value.** The type of a value selects its control, its checks and its help. A
  value that is not clear shows purple, so that the user can correct it.
- STR-11: **Rules come from the game's data.** Placement, terrain transitions, names, ranges and animations come
  from the game's files (units.dat, CV5, iscript.bin, ...) or are learned from Blizzard maps and eudplib. No
  hand-written table for a case that the data can decide: mods replace those files.
- STR-12: **Each thing on the screen has a place in a file.** The program does not show what it cannot store.
- STR-13: **Clean output.** Generated epScript is easy to read and deterministic: the same project gives the same
  code each time.
- STR-14: **No desync.** A local block changes only what the player's own computer shows or plays. The checker
  refuses the rest.
- STR-15: **Speed.** One edit on a 256 x 256 map takes less than 50 ms; a frame takes less than 16 ms. StarDraft 2
  is one of the fastest map editors, and a change that makes it slower needs a measurement and a reason.
- STR-16: **Undo and valid maps.** Each edit is one undo step. A saved map is always a valid map that the game opens.
- STR-17: **HD and SD.** The map shows Remastered HD graphics and classic SD graphics.
- STR-18: **Easy to find, simple for the rest.** A new feature is easy to find for the users who need it, and the
  program stays as simple as it was for all other users (UX.md).

## What the product is not

- STR-20: Not a game engine and not a replay of the game's internals. The simulation (services.md) matches the
  game's rules and timings only.
- STR-21: Not a plugin platform. Mod support is source code in this repository, built into the program. There are
  no plugin binaries or downloads (TRADEOFFS.md, TRD-8).
- STR-22: Not a general text editor or IDE. Experienced EUD mappers edit .eps files in their own editor; the program
  uses them as written.
- STR-23: Not a web app. The program is native (Windows, macOS, Linux). A web version is out of scope, with no date
  (TRADEOFFS.md, TRD-1).
- STR-24: Not a reverse-engineering project. The program reads and writes the game's documented and community-known
  formats. It does not copy the reference engine's code or internal order.

## Platforms and distribution

- STR-30: Windows is the first platform; macOS and Linux get the same program from the same code.
- STR-31: Releases are on GitHub (stardraft-editor/stardraft). The program checks for updates and installs them
  (services.md). A daily alpha build is an opt-in track for testers.
- STR-32: The website is https://stardraft.app (website/ in this repository, with the help at /help/). The community is on
  Discord; the start page shows Join Discord, the website and Report feedback.
- STR-33: The program is free and its source is open (LICENSE, NOTICE.md).

## How we decide

- STR-40: The roadmap (`docs/project/ROADMAP.md`) leads. Feedback changes the order of the work and adds defects;
  it does not start large work that is not in the roadmap (`docs/project/FEEDBACK.md`).
- STR-41: Defects come before features, in the order of FEEDBACK.md: crashes and lost work, a core task that fails,
  wrong values, slow edits, then text and layout.
- STR-42: A feature request needs a case (need, who, better, cost, smallest change: PRINCIPLES.md). Only the owner
  puts an item on the roadmap or changes its order.
- STR-43: Make an existing feature better before you add a new one. A new value of an existing control is better
  than a new control; a new control is better than a new window.
- STR-44: Near a release date, fix defects and do not start new work.
- STR-45: Quality is measured: performance, UI consistency, text, code and docs have KPI targets
  (`docs/dev/KPI.md`, `tools/kpi.py`). A release meets the targets or names the accepted miss and its reason.
- STR-46: These specs (`docs/spec/`) describe what the program does. A change that breaks a rule changes the spec in
  the same commit, with the reason (README.md, "Checking a change against the specs").
