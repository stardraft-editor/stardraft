# In-game checks for 1.0

The checks that the 1.0 work needs in StarCraft itself (or on a system that this computer cannot build for). They are
collected from the research documents; each row says where its steps are. None of them is run yet: each is **open**.
A run starts StarCraft and drives it with AutoHotkey, so it moves the mouse: the owner is told first (project rule).
Write each result here (date, game version, result) and in the research document, then fix the spec rule if needed.

## Campaign projects

Steps: `docs/dev/research-campaign-projects.md`, "Risks and in-game tests". The first four decide where the build
puts the maps.

| Check | What it answers | Status |
| --- | --- | --- |
| T1 | 1.16.1: Set next scenario finds a map in the same folder | open |
| T2 | Remastered: the same, in `Documents\StarCraft\Maps\...` | open |
| T3 | Remastered: the install's `Maps\Campaign` folder (and a subfolder of it) | open |
| T4 | Does the game also look in the root `Maps` folder | open |
| T5 | A subfolder in the Set next scenario text | open |
| T6 | A long file name (the 31-byte limit, PRJ-108) | open |
| T7 | Spaces, an apostrophe, letter case | open |
| T8 | The Defeat path | open |
| T9 | Classic target maps (VER 205) in both games | open |
| T10 | The outcome counter's value in the next map | open |
| T11 | Remastered: Multiplayer > Local PC with one player | open |
| T12 | An EUD map (expected: the next map does not load) | open |
| T13, T14 | Cosmonarchy BW campaign and its variables | later (no Cosmonarchy target in 1.0) |
| T15 | A cheat victory | open |

## Dynamic triggers

Steps: `docs/dev/research-dynamic-triggers.md`, section 6.2. These replace the in-game list of
`research-batch-triggers.md` (its carrier-trigger design was not built).

| Check | What it answers | Status |
| --- | --- | --- |
| G1 | A direct-mode repeat for 8 players makes 8 triggers; each player gets the right count once (again only with Preserve trigger) | open |
| G2 | A program-runner program (`while`, `sleep`) runs to the end with a Computer owner | open |
| G3 | The timing change from the 5 hyper triggers on a classic map | open |
| G4 | A split direct trigger (over 64 actions) owned by a force, with a Wait in part 2: no leak between players | open |
| G5 | A 2-player LAN game with `random()` and a runner loop: no desync for 10 minutes | open |
| G6 | The owner player leaves: the program stops | open |
| D1-D4 | ScmDraft 2, StarEdit, Chkdraft and EUD Editor 3 keep the `stardraft\dynamic-triggers.*` files when they save | open |
| Flag 0x08 | Does the game clear a trigger's "disabled" flag on load (then Turn off trigger does nothing; forum report "Turn Off Trigger Doesn't Work")? `research-batch-triggers.md` 11.8, G4 there | open |

## Pathing problems overlay

Steps: `docs/dev/research-pathing-overlay.md`, Phase 0.

| Check | What it answers | Status |
| --- | --- | --- |
| P1 | The node pixel that StarDraft uses is the game's region center | open |
| P2 | A vortex happens on the test map `vortex-test.scx` where the overlay marks High | open |

## .dat edit preview

Steps: `docs/dev/research-dat-preview.md`, open questions.

| Check | What it answers | Status |
| --- | --- | --- |
| R1 | Remastered takes images.dat Remapping from an EUD write (a source says no; the view shows it now) | open |
| R2 | A preplaced unit with the remake option off keeps the old graphics in the game (the "old graphics" marker) | open |

## Data pictures

The rules of the Data workspace's pictures that are not compared with the game (or OpenBW) yet. Until 2026-12-08 a
"Needs verification" label on each picture said so (`docs/dev/ui-smells-audit.md`, fix 3).

| Check | What it answers | Status |
| --- | --- | --- |
| V1 | Unit direction: 0 is up and the values go clockwise | open |
| V2 | Unit size: a unit needs a gap as wide as its size, rounded up to walk tiles (pathing can be stricter) | open |
| V3 | Attack angle and launch spin go to each side of the front | open |
| V4 | How the game uses a weapon's forward and upward offsets | open |
| V5 | Sprite selection circle: the image (the value plus 561), its offset, and the health bar boxes of 3 pixels | open |
| V6 | Image player: images and overlays, shadows, glows, cloaks, flips, turning to the target, move steps and weapon cooldowns (other parts of the orders do not run) | open |
| V7 | Image timeline: the waits and the order of the script | open |

## Collaborative editing (not in the game: other systems and the deployed relay)

Steps: `docs/dev/research-collaborative-editing.md` and the merge notes of `dev/collab-1-0`.

| Check | What it answers | Status |
| --- | --- | --- |
| C1 | CI's Linux job compiles the new WebSocket client and passes both WebSocket steps | open |
| C2 | On a Linux desktop: host and join through collab.stardraft.app | open |
| C3 | After the relay deploy (`npx wrangler deploy` in `tools/collab-relay/worker/`): a quiet session stays open past 100 s; an idle room ends after 30 minutes | open (needs the owner's deploy) |

## Keyboard shortcuts (macOS, not in the game)

| Check | What it answers | Status |
| --- | --- | --- |
| K1 | macOS: while a key records, Cmd+H, Cmd+M and Cmd+` reach the recorder and are refused; menu keys come back after another app has the keyboard | open |
| K2 | A Polish keyboard layout on Windows: AltGr letters type in a text field and run no shortcut | open |
