# StarDraft specs

The specs say what StarDraft 2 does, for each area of the program, and why. They are the reference for each change:
before you add or change code, find the spec of its area and check the change against its rules. A change that breaks
a rule is drift. Either fix the change, or change the spec in the same commit and say why in the commit message.

The specs describe the program as it is (master, December 2026). They do not describe plans: plans are in
`docs/project/ROADMAP.md`.

## The documents

Product level:

| Document | What it gives |
| --- | --- |
| [STRATEGY.md](STRATEGY.md) | The product: who it is for, what it must be, what it is not, how we decide. |
| [UX.md](UX.md) | The UX principles in one place, with the rules that check them. |
| [TRADEOFFS.md](TRADEOFFS.md) | The deliberate tradeoffs: what we chose, what we gave up, and when to look again. |

Area specs (technical and behavior):

| Spec | Area |
| --- | --- |
| [terrain.md](terrain.md) | Terrain: ISOM, tiles, brushes, generation, mirror, stamps, ramps, bridges, creep, fog, symmetry |
| [map-objects.md](map-objects.md) | Units, doodads, sprites, locations, selection, layers, overlays, pathing |
| [map-view.md](map-view.md) | The map view: camera, input, tools, minimap, undo, map properties, players, resize |
| [triggers.md](triggers.md) | Classic triggers, EUD blocks, generated epScript, checks, briefing, imports |
| [data-editor.md](data-editor.md) | The .dat editor, requirements, buttons, game text, pictures, portraits, wireframes |
| [assets.md](assets.md) | Sounds, music, strings, images and the Assets workspace |
| [projects.md](projects.md) | EUD projects, Build (euddraft), debug and trace, campaigns, project import |
| [ai-scripts.md](ai-scripts.md) | AI scripts (aiscript.bin) and their block editor |
| [mods.md](mods.md) | Mod support (Cosmonarchy BW), mod detection, game data from mods |
| [game-mods.md](game-mods.md) | StarCraft: Remastered mods: the mod folder, its .dat files, export |
| [formats.md](formats.md) | File formats and game data: CHK, MPQ, CASC, tilesets, HD assets, settings |
| [shell.md](shell.md) | The program's frame: workspaces, rail, menus, tabs, start and New pages, options, themes, languages |
| [rendering.md](rendering.md) | Rendering and platforms: SDL3 GPU, shaders, scale, Windows, macOS, Linux |
| [services.md](services.md) | Updates, releases, crash reports, feedback, collaborative editing, CLI, simulation |

Older detail docs stay where they are and the specs link to them: `docs/dev/PRINCIPLES.md`, `PATTERNS.md`,
`CONTROLS.md`, `SIMULATION.md`, `CLI.md`, `DEVELOPING.md`. `docs/dev/FORMATS.md` and `docs/dev/TRIGGERS.md` are
local notes that are not in the repository; formats.md and triggers.md are the public specs of those areas. Where a
spec and an older doc do not agree, the code decides which is correct; fix the wrong document.

## How an area spec is written

Each area spec has these sections, in this order:

1. **Purpose and users.** What the area is for, and which user groups need it (STRATEGY.md, "Users").
2. **Behavior.** Numbered rules, one fact each, that a reviewer can check against code or a snapshot:
   `TER-12: A brush stroke is one undo step.` The prefix names the area (STR, UX, TRD, TER, OBJ, VIEW, TRG, DAT, AST,
   PRJ, AIS, MOD, SCR, FMT, SHL, RND, SVC). A rule keeps its number for its life; a removed rule's number is not used again.
3. **Invariants.** The rules that must never break (data that must stay valid, no desync, determinism, speed limits).
4. **Deliberate tradeoffs.** What the area does not do on purpose, and why (with a link to TRADEOFFS.md when it is a
   product decision).
5. **Non-goals.** What is out of scope.
6. **Code map.** The files that implement the area.
7. **Tests.** The tests and snapshot cases that check the rules.
8. **Open questions.** Only facts that the code does not make clear.

The text follows the project's writing rules (PRINCIPLES.md, "Text": ASD-STE100, short sentences, "default value",
not "starts as"). Paths are relative to the repository.

## Checking a change against the specs

Before a change is done:

1. Find the area specs that the change touches (the code maps tell which files belong to which area).
2. Read their Behavior, Invariants and Deliberate tradeoffs. Check that the change keeps each rule.
3. If the change adds behavior, add a rule for it. If it changes a rule on purpose, change the rule in the same
   commit.
4. The code-review step (`.claude/agents/code-reviewer.md` locally; any reviewer) reports a broken rule as a defect,
   with its rule number.
