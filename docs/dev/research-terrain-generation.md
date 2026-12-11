# Research: terrain generation templates (1.0)

Status: research, 2026-12-07; round 2 (broad corpus, rules, controls) 2026-12-08. No code changed. Plan for the 1.0 feature "Terrain generation templates": the New page's
generator makes a good starting map from a template (Melee, Campaign scenario, RPG; later Maze, Islands), with resources
at bases, ramps between levels, and a seed that gives the same map again.

## 1. Summary

- Keep the ISOM back end of `src/terrain_gen.cpp` (noise fields, legalize, settle, paint, symmetry repair). It is fast
  (about 25 ms for 128 x 128, 120 ms for 256 x 256, measured) and always gives valid ISOM.
- Replace the front end (where things go) with a **layout graph**: places (bases, towns, fields, caves) are nodes,
  connections (ramps, chokes, paths, bridges) are edges. Each template is a small program that builds this graph from
  the user's settings. Then a fixed pipeline turns the graph into a level map (low / mid / high / water / blocked) per
  ISOM corner, hands it to the existing back end, cuts ramps with the existing ramp kits, places resources by rule, and
  decorates with doodads.
- Check every result (ground paths between all base pairs, resource rules, balance numbers). On a failure, repair or
  try the next sub-seed. The seed and the sub-seed that passed are stored, so "restore seed" gives the same map.
- The numbers come from measured corpora: 51 modern ladder maps (section 3) and, in round 2, 481 maps in all
  (scmscx.com melee, campaign and RPG / UMS maps, the 79 Blizzard campaign missions; section 3b). Section 3c turns
  them into per-type data tables that the templates read.
- New controls (section 6b): 6 to 8 named steps per template (Players, Bases per player, Rush distance, Openness,
  Height, Water, Doodads), each mapped to corpus percentiles; the seed stays visible with Copy, Generate again, Back and
  Forward. Distances are in tiles; ramps are in (owner decisions, 2026-12-07).
- **Order (owner decision, 2026-12-08): Melee first.** Melee is where symmetry and balance matter, and success is
  measurable (the corpus numbers in sections 3 and 3c). Campaign scenario maps (for campaigns) come later: it is not
  clear yet what a good one looks like. RPG maps come after that; they have many kinds of traversable areas (fields,
  caves, islands, marshes, shores, canyons and more).

## 2. What exists

- `src/terrain_gen.cpp`, `include/stardraft/terrain_gen.h`: simplex noise (after PUDForge) cut at quantiles into
  terrain shares (`src/data/terrain_shares.inc`, measured on Blizzard maps); terrain roles from the ISOM tree (base
  ground, sea, high ground, patches); whole-diamond shaping; `legalize` / `settle` make every diamond valid; the result
  is painted as brush strokes through the ISOM core; mirror symmetry is repaired by store-and-mirror passes.
- Rules (R49, first version): up to 8 bases on a ring round the map middle, open ground of radius
  `generatorBaseRadius` (min(w,h)/12, 5 to 10 tiles), straight paths from base to base, bases high or low. The New
  page and the CLI (`new --generate --bases --symmetry --high-bases`) put a Start Location at each base.
- Missing today (measured on a generated 128 x 128, 4 bases, mirror both): no minerals or geysers; high-ground
  plateaus have no ramps (so they are cut off); no naturals or chokes; close-spawn start-to-start ground distance about
  74 tiles (modern ladder maps: about 140).
- Spec: `docs/spec/terrain.md` TER-49 to TER-55, TER-I5 (same seed, same map), the tradeoff "the generator uses data
  derived from Blizzard's maps and the tileset, never hand-set per-tileset rules".
- Tools to reuse:
  - Ramps: `include/stardraft/ramps.h` (`planRamps`, `reshapeForRamps`, `rampKitFits`, `rampJoins`, kits learned
    from the game's maps). Owner decision (2026-12-07): ramps are in for 1.0; plan as if the ramp tools are public
    (TER-70's hiding goes away).
  - Bridges: `src/bridges.cpp` (drag over water along a 2:1 diagonal).
  - Doodads: `Editor::decorate` (R37; the New page's Doodads slider), `Editor::sprayDoodadsAt`.
  - Pathing: `include/stardraft/pathing.h` (`buildWalkGrid`, `findRegions`, `clearance`, `analyzePathing`: bases,
    town areas, shortest ground paths between starts), `src/pathing_check.cpp` (pockets, gaps).
  - Resource distance rule: `src/units.cpp` (town halls and start locations keep 3 tiles between their box and a
    resource's box, both ways), overlay `apps/editor/core/resource_zones.inc`.
  - Simulation: Simulate mining and Simulate rush distance (`tools/map_lab/bar_sim.cpp`, `docs/dev/SIMULATION.md`).
  - Area measurement: `include/stardraft/area_measurement.h`.

## 3. Corpus study

### Method

- Corpus A (modern): the Remastered install's `Maps/ladder/<season>/` folders (ladder seasons 5 to 11, 2018 to 2024
  seasons, Frontier League). 57 distinct maps after removing version duplicates; 5 are protected and the CLI does not
  read them, so **51 maps, 173 start locations**.
- Corpus B (classic): the 1.16 install's `Maps/ladder`, `Maps/oldladder`, `Maps/BroodWar/Ladder`: 21 maps.
- Each map was read with `stardraft-cli get <map> summary units distances walk`; a Python script (kept outside the
  repo) measured the numbers below. Runtime: about 6 s for all 51 maps.
- Definitions:
  - Main base: the resources within 12 tiles of a start location. Natural: the base with the shortest ground path from
    the start, other than the main (distance to the base's resource cluster center).
  - Gap: the distance between the town hall box (4 x 3 tiles) and a resource box (mineral 2 x 1, geyser 4 x 2), the
    larger of the x and y gaps, in tiles.
  - Main area: flood fill of the walk grid (8 px cells) at the start's elevation (VF4 low / mid / high), resources
    included. Exits: clusters of cells where the fill meets walkable ground of another elevation; exit width is the
    cluster's extent. This is an approximation: where the main is at the same level as the rest of the map, the fill
    leaks (32 of 173 modern mains), and those are left out.
  - Symmetry: the share of resources and starts that have a twin within 64 px under a transform.

### Results (modern ladder, 51 maps)

| Measure | Result |
|---|---|
| Map size | 128 x 128 in 38 maps; the rest 96 to 128 on one side (128x112, 96x128, 112x128...) |
| Players | 4p: 27, 2p: 12, 3p: 11, 8p: 1 |
| Tilesets | twilight 12, platform 12, badlands 8, jungle 8, desert 6, ice 3, ashworld 2 |
| Bases per start location | median 4.5 (IQR 4.0 to 5.4; min 1.9, max 8.5); total bases median 15 (IQR 12 to 16) |
| Main mineral fields | 9 in 139 of 173 mains, 10 in 25; 1500 each (13,500 total typical) |
| Main geysers | 1 in 164 of 173 (5000 gas) |
| Natural | 7 mineral fields in 104 of 173, 8 in 35, 6 in 12; 1 geyser in 158 |
| Mineral gap to town hall | 3 tiles (1071 fields) or 4 tiles (468 fields): the 3-tile rule is the minimum, and the arc's ends sit one tile further out |
| Geyser gap to town hall | 3 tiles (all 172) |
| Mineral center distance from the start | median 7.0 tiles (IQR 6.1 to 7.2) |
| Geyser direction | about 90 degrees from the mineral line's direction (156 of 168): beside the line, not opposite |
| Start to natural (ground) | median 34.6 tiles (IQR 32.2 to 36.5) to the natural's resource center; straight line 30.5 |
| Start to third base (ground) | median 58 tiles (IQR 51 to 69) |
| Close-spawn rush (start to start, ground) | 4p: median 140 tiles (124 to 148); 3p: 151; 2p: 162 (142 to 192) |
| Cross-spawn rush | median 170 tiles (IQR 161 to 178) |
| Main area (bounded mains) | median 835 tiles (IQR 745 to 980), about 29 x 29; 4p 763, 2p 927, 3p 1060 |
| Main elevation | mid 72, low 62, high 39 (VF4 level of the start's cell) |
| Main exits | 1 exit for 103 of 141 bounded mains, 2 for 20 |
| Main exit width | median 3.2 tiles (IQR 2.6 to 5.0): one ramp of about 2 to 3 slopes |
| Symmetry | 4p: rot 180 in 18, mirror both in 8; 2p: rot 180 in 8, mirror top-bottom in 2; 3p: none exact (10 of 11) |
| 90-degree turn | no 4p map scores 0.9 (scores 0.13 to 0.80): the 2:1 isometric grid does not allow an exact quarter turn |

Example main (Fighting Spirit, all four starts the same up to a mirror): geyser at (0, -5.5) tiles from the start
center; 9 fields in a staggered column at x = +6 / +7 tiles, y = -3 to +5 (6, 7, 6, 7, 6, 7, 6, 6, 5): a near-vertical
line beside the town hall, with the geyser above.

### Classic Blizzard ladder maps (21 maps), for contrast

- Larger and less regular: sizes 64 x 192 to 256 x 256; 4 to 6 players; 8 fields in a main (7 to 10), 1 geyser.
- Naturals are often missing or far (median 51 tiles by ground); 64 start-to-base pairs are unreachable by ground
  (island bases). Only 5 of 21 are symmetric.
- Use: defaults for the Campaign scenario template (few bases, wide spaces, no naturals), not for Melee.

### Owner feedback check

- "29 to 31 s main ramp to main ramp, 4p close spawns": with the measured 140 tiles start to start, less two walks from
  start to main ramp (about 15 to 20 tiles each), that is about 100 to 110 tiles. At a worker's speed of about 3.7
  tiles a second at Fastest (**unverified estimate**: about 5 px a frame at 23.8 frames a second) that is about 27 to
  30 s, so the feedback and the corpus agree. Owner decision (2026-12-07): the generator's distances are set and
  shown in tiles (ground path length), not seconds; the simulator stays a separate tool.

### A larger corpus study

- Maps: ASL / KSL / SSL map pools and iCCup / Frontier pools (Liquipedia's map pages list the pools and link
  downloads: https://liquipedia.net/starcraft/Maps), scmscx.com (a large archive of BW maps), the Remastered client's
  ladder folder (as above), TL.net map threads. Get permission or use only local measurement; do not ship maps.
- Measure in addition: the natural choke width and its buildable tiles (a BWTA-style choke finder on the walk grid:
  narrowest clearance on the main-to-natural-to-outside path); ramp slope counts from `rampsIn`; main-ramp-to-main-ramp
  seconds by Simulate rush; mining rate per base by Simulate mining; area of each base's region; base counts by type
  (main, natural, third, island, mineral-only, gas-only); share of high / mid / low ground; water share; doodad density;
  mineral layout shapes as offset tables (for the layout library in section 7).
- Add `stardraft-cli get <map> layout` (bases with their kind, chokes, ramps, regions) so the study and the generator's
  checks use one measure.

## 3b. Broad corpus (round 2, 2026-12-08)

### Sources and method

- scmscx.com's public API (as `apps/editor/sdl_scmscx.inc` uses it): `/api/uiv2/search/{query}?sort=relevancy`,
  `/api/uiv2/map_info/{id}`, `/api/maps/{mpq_hash}`. One request at a time, 1.1 s apart, a generic User-Agent, every
  answer cached on disk (outside the repo). Maps are untrusted data: kept in their own folder and read only with
  `stardraft-cli get` (JSON). No map is in the repo or shipped.
- Three sub-corpora by search term, deduplicated by map id, file hash and a normalized name (versions folded):
  - melee (110 maps; terms ASL, KSL, Polypoid, Fighting Spirit, Circuit Breaker, Eclipse, Python, Destination,
    Heartbreak Ridge, Neo Sylphid, iCCup, Longinus, Andromeda; only files named "(N)..."). 8 protected.
  - campaign (90 maps; campaign, mission, episode, Enslavers, scenario, chapter, act). 2 protected.
  - rpg / UMS (140 maps; RPG, ORPG, town, island, cave, defense, bound, maze, dungeon, survival). 1 protected.
- Local, from the game install: the 51 modern ladder maps (section 3), the **79 Blizzard campaign missions** (the
  Remastered data's `SD\campaign\...\scenario.chk`, read with the repo's `casc_ls`), 11 Blizzard UMS scenarios.
- Total: 481 maps read, 16 protected and left out.
- Bias: search relevancy picks popular maps; the melee set has observer and variant versions of a few maps (the
  name fold does not catch all), so some layouts count twice. Search terms are a rough type label (a "maze" search
  finds trigger mazes with open terrain).
- New measures (survey script, numpy and scipy):
  - Walkable share, level shares (VF4: low, high, very high), levels used (5% or more of walkable ground).
  - Ground areas: connected walkable areas of 64 tiles or more (islands, sealed parts).
  - Clearance: distance from each walkable cell to the nearest unwalkable cell. Open share: ground in places 12 tiles
    wide or more. Corridor share: ground in places under 6 tiles wide. Ridge width: the median width along the middle
    lines of the walkable space.
  - Rooms: places 4 tiles wide or more, split where a choke is narrower (a simple BWTA-like region count); room size.
  - Level crossings: places where walking changes level (ramps and level-changing tiles).
  - Bases (resource clusters), base spacing (nearest neighbor), towns (3 or more buildings within 8 tiles), doodads
    per 100 tiles, ISOM terrain shares (water: Water, Space, Lava, Tar, Magma terrains).

### Results by type (p25 / median / p75)

| Measure | Melee (ladder 51 + scmscx 102) | Campaign (Blizzard 79) | Campaign (scmscx 88) | RPG / UMS (scmscx 139) |
|---|---|---|---|---|
| Size | 128 x 128 (74%) | 128 x 128 (30%), 96 x 96, 64 x 64, 192 x 64 | 128 x 128, 256 x 256, 192 x 192 | 128 x 128 (45%), 96 x 96, 256 x 256 |
| Walkable share | 0.72 / 0.75 / 0.79 | 0.66 / 0.76 / 0.80 | 0.61 / 0.72 / 0.78 | 0.47 / 0.68 / 0.87 |
| Water share | 0.01 / 0.05 / 0.07 | 0.02 / 0.10 / 0.22 | 0.00 / 0.10 / 0.20 | 0.00 / 0.06 / 0.18 |
| High ground (of walkable) | 0.35 / 0.42 / 0.50 | 0.24 / 0.34 / 0.41 | 0.11 / 0.20 / 0.35 | 0.00 / 0.14 / 0.33 |
| Very high ground | rare (p75 0.02) | rare | rare | rare |
| Levels used | 2 | 2 | 2 | 1 / 2 / 2 |
| Ground areas (64 tiles +) | 1 / 1 / 3 | 2 / 4 / 6.5 | 2 / 6 / 11 | 2 / 5 / 12 |
| Largest area share | 0.96 / 0.98 / 0.99 | 0.77 / 0.93 / 0.97 | 0.48 / 0.82 / 0.95 | 0.48 / 0.80 / 0.95 |
| Open share (12 t +) | 0.15 / 0.18 / 0.21 | 0.06 / 0.10 / 0.13 | 0.07 / 0.15 / 0.27 | 0.02 / 0.11 / 0.50 |
| Corridor share (< 6 t) | 0.39 / 0.42 / 0.45 | 0.50 / 0.57 / 0.61 | 0.40 / 0.50 / 0.61 | 0.26 / 0.50 / 0.66 |
| Ridge width (tiles) | 6 / 7.5 / 8 | 4 / 4.5 / 5 | 3.5 / 4.5 / 5 | 2.5 / 4 / 8 |
| Rooms per 1000 tiles | 0.42 / 0.46 / 0.61 | 0.57 / 0.79 / 1.02 | 0.36 / 0.57 / 0.82 | 0.22 / 0.49 / 0.98 |
| Room size (tiles) | 234 / 528 / 612 | 86 / 160 / 344 | 85 / 157 / 370 | 60 / 120 / 895 |
| Level crossings | 16 / 23 / 28 | 6 / 18 / 31 | 2 / 7 / 19 | 0 / 2 / 24 |
| Bases | 12 / 14 / 16 | 3 / 6 / 8 | 0 / 1 / 7 | 0 / 1 / 5 |
| Fields / geysers a base | 7.7 / 0.82 | 7.5 / 0.38 | 9.2 / 0.29 | 7 / 0 |
| Base spacing k (see 3c) | 0.87 | 0.77 | 0.82 | 0.75 |
| Towns (3 + buildings) | 0 | 3 / 5 / 7 | 4 / 6 / 12 | 2 / 4 / 7 |
| Buildings a town | - | 7 | 10 | 8 |
| Town extent (tiles) | - | 13 / 17 / 22 | 12 / 18 / 25 | 8 / 12.5 / 21 |
| Doodads per 100 tiles | 0 / 0.6 / 1.4 | 0.21 / 0.46 / 0.83 | 0 / 0.2 / 0.46 | 0 / 0 / 0.25 |
| Symmetry | rot 180 or mirror (57%) | none | none | none (83%) |

The scmscx melee set gives the same numbers as the ladder set (base spacing 28.9 tiles, 7.7 fields a base, room
size 528 tiles), so the melee rules are stable.

### RPG / UMS by kind (medians, 14 maps each)

| Kind (search) | Walkable | Water | Open | Corridor | Ridge width | Ground areas | Rooms | Room tiles | Level crossings | Towns |
|---|---|---|---|---|---|---|---|---|---|---|
| RPG | 0.74 | 0.11 | 0.09 | 0.58 | 5 | 4 | 10 | 67 | 8 | 6 |
| ORPG | 0.67 | 0.06 | 0.04 | 0.66 | 3 | 20 | 46 | 85 | 55 | 14 |
| Town | 0.70 | 0.00 | 0.16 | 0.51 | 4 | 5 | 4 | 198 | 6 | 4 |
| Island | 0.65 | 0.24 | 0.22 | 0.40 | 6 | 4 | 8 | 650 | 0 | 0 |
| Cave | 0.67 | 0.04 | 0.02 | 0.70 | 4 | 10 | 22 | 102 | 0.5 | 3 |
| Dungeon | 0.69 | 0.01 | 0.04 | 0.67 | 2.5 | 10 | 23 | 61 | 9.5 | 4.5 |
| Defense | 0.60 | 0.09 | 0.26 | 0.35 | 13 | 3.5 | 3.5 | 149 | 1 | 3 |
| Survival | 0.82 | 0.01 | 0.23 | 0.40 | 4 | 6.5 | 5 | 84 | 0 | 2.5 |
| Bound | 0.24 | 0.15 | 0.00 | 0.65 | 2 | 7.5 | 5 | 35 | 39 | 1 |
| Maze (trigger mazes) | 0.89 | 0.14 | 0.82 | 0.08 | open | 1 | 1 | whole map | 0 | 4 |

Observations: caves and dungeons are many small rooms (60 to 100 tiles) joined by 2.5 to 4 tile corridors on one
level; ORPGs are large worlds of many sealed areas (20) joined by teleport triggers; islands are few large rooms in a
quarter water; "maze" maps are mostly open ground with mazes made of units or triggers, not terrain.

### Water by tileset (all 481 maps, p25 / median / p75)

| Tileset | Water share |
|---|---|
| Ashworld (lava) | 0.07 / 0.22 / 0.27 |
| Platform (space) | 0.05 / 0.11 / 0.35 |
| Badlands | 0.00 / 0.06 / 0.17 |
| Jungle | 0.00 / 0.06 / 0.12 |
| Twilight | 0.01 / 0.06 / 0.12 |
| Desert (tar) | 0.01 / 0.02 / 0.07 |
| Ice | 0.01 / 0.02 / 0.06 |
| Installation | 0 (no water terrain) |

## 3c. Rules that generalize (data for templates)

Rules that hold across the types, as data the templates read (a generated `src/data/map_type_stats.inc` from the
survey, like `terrain_shares.inc`). Each template takes its row; a control step picks a percentile.

1. **Base spacing.** The nearest other base is k x sqrt(map area / bases) tiles away. k = 0.87 melee, 0.77 to 0.82
   campaign, 0.75 RPG. (A perfect hexagonal grid gives 1.07; random points about 0.5.) So bases are spread evenly,
   melee most evenly. Example: 128 x 128 with 16 bases gives 0.87 x 32 = 28 tiles (measured median 28.9).
2. **Walkable share** is 0.68 to 0.76 for every type (melee 0.75 with a narrow spread). Default 0.74; RPG kinds go
   from 0.24 (bound) to 0.89 (open maze maps).
3. **Two levels.** Almost every map uses low and high ground only; very high ground is rare. High ground is 42% of
   walkable ground in melee, 34% in Blizzard campaigns, 14 to 20% in UMS maps. Template default: 2 levels; the Height
   control sets the high share.
4. **Level crossings** (ramps) scale with high ground and with type. Per 1000 tiles (median): melee 1.5 (about 23 on
   128 x 128), Blizzard campaign about 1.4, scmscx campaign 0.3, RPG / UMS 0.1 (ORPG and bound maps up to 3).
5. **Rooms and corridors.** Room count per 1000 tiles: melee 0.46, campaign 0.6 to 0.8, RPG 0.5 (caves 1.1,
   dungeons 0.8, ORPG 1.0, towns 0.3). Room size
   falls from melee (528 tiles) to campaign (160) to caves and dungeons (60 to 100). Corridor width (ridge width):
   melee 7.5 tiles, campaign 4.5, caves and dungeons 2.5 to 4, defense 13.
6. **Connectedness.** Melee: one ground area (98% of the walkable ground). Campaign and RPG: 4 to 6 areas, the
   largest 80 to 93%; the rest are air-only islands or trigger-joined parts.
7. **Water share per tileset** (table above): default water for a template is the tileset's median for that type;
   Installation has none.
8. **Resources per base.** Melee 9 + 1 main, 7 + 1 others (7.7 fields, 0.82 geysers a base). Campaign: 7.5 fields,
   0.3 to 0.4 geysers a base (most campaign bases have no gas). RPG: optional.
9. **Towns.** Campaign and RPG maps have 4 to 6 building clusters, 7 to 10 buildings each, 12 to 18 tiles across. The
   generator keeps a flat, buildable lot of that size for each town (terrain only).
10. **Doodads** are sparse: melee 0.6, campaign 0.2 to 0.5, UMS 0 per 100 tiles (median).
11. **Symmetry** only in melee (57% exact rot 180 or mirrors); never in campaign; rare in UMS (defense maps).

Per-type parameters (what differs), as a template's data row:

| Parameter | Melee | Campaign | RPG fields | RPG caves | RPG islands |
|---|---|---|---|---|---|
| Base spacing k | 0.87 | 0.8 | 0.75 | 0.75 | 0.75 |
| Walkable share | 0.75 | 0.74 | 0.74 | 0.67 | 0.65 |
| High ground of walkable | 0.42 | 0.30 | 0.15 | 0.05 | 0.10 |
| Ramps per 1000 tiles | 1.5 | 0.3 to 1.4 | 0.5 | 0.1 | 0 |
| Rooms per 1000 tiles | 0.46 | 0.7 | 0.6 | 1.1 | 0.6 |
| Room size (tiles, median) | 530 | 160 | 120 | 100 | 650 |
| Corridor width (tiles) | 7.5 | 4.5 | 5 | 3.5 | 6 |
| Open share | 0.18 | 0.12 | 0.15 | 0.02 | 0.22 |
| Ground areas | 1 | 3 to 5 | 3 to 5 | 10 | 4 + |
| Water | tileset median (melee) | tileset median | tileset median | 0.04 | 0.24 |
| Fields / geysers a base | 9+1 main, 7+1 | 8 + 0.4 | off | off | off |
| Towns | 0 | 5 | 4 | 3 | 2 |
| Doodads per 100 tiles | 0.6 | 0.4 | 0.2 | 0.2 | 0.2 |
| Symmetry | by players | none | none | none | none |

## 4. Algorithms

| Method | What it does | Fit for BW (ISOM corners, levels, cliffs) |
|---|---|---|
| Graph-first layout | Places nodes (bases, regions), connects them with edges, then paints terrain round the graph. Used by AoE2 RMS (player lands, connections), 0 A.D. random maps, OpenRA's generators, Dormans' cyclic dungeons | Good: the template decides the graph; gameplay constraints (distances, chokes) are set before any terrain |
| Voronoi / region growing | Seeds grow into regions; region borders become cliffs or water (Red Blob Games' polygon maps) | Good for "areas with borders": cliff edges are region edges; choke width is a gap in the border |
| Noise heightmaps | Fractal noise cut into levels (the current generator, PUDForge, Civilization fractal maps) | Good for natural shapes and texture; bad at guarantees (cut-off plateaus, random chokes) |
| Cellular automata | Random fill, then smoothing rules; caves (Johnson, Yannakakis, Togelius 2010) | Good for RPG caves and clutter fill, on a corner grid; needs a connectivity pass |
| Drunkard walk / agents | Walkers dig tunnels or paths | Good for cave tunnels, rivers, mazes; cheap |
| Wave function collapse | Fills a grid from local adjacency rules learned from examples (Gumin 2016) | The ISOM core already enforces local validity; WFC adds little there, and global goals (distances) are hard to state. Possible later for tile-level decoration or "pattern generator" |
| Constraint / ASP solvers | Declarative rules solved exactly (Smith and Mateas 2011, answer set programming) | Exact but slow and hard to keep under 100 ms; fit for small decisions (base placement on a coarse grid), not per corner |
| Search-based PCG | Generate, score, evolve (Togelius et al. 2010 on StarCraft maps: base fairness, distance, path overlap as fitness; Lara-Cabrera et al. for RTS maps) | Good as the outer loop: a few candidates, keep the best by balance metrics. A full evolution is too slow for a live preview |
| Terrain analysis | BWTA (Perkins 2010): regions and chokes from a Voronoi diagram of the walkable space; BWTA2; contour-tracing variants | For checking and for the corpus study, not for generating |

What other RTS generators do:

- **AoE2 RMS** (scripts): player setup (circle placement with radius), land creation per player with base size,
  terrain and land percentage; elevation avoids player origins; connections between lands; objects with
  `min_distance_to_players` / `max_distance_to_players`, grouping and `find_closest`. Takeaway: per-player lands plus
  distance-ranged objects make fair starts without a solver.
- **0 A.D.** (JavaScript random map scripts): player placement on a circle or in teams, a base per player (civic
  center, resources at set distances), height map painting, paths, then constraint-checked placement of objects
  (avoid / stay classes). Very close to what is proposed here.
- **OpenRA** (playtest 2026-02): random map generators for Red Alert, Tiberian Dawn and Dune 2000; the user picks
  biome, players, symmetry and resources. Shows that a symmetry-first, few-settings generator is enough for players.
- **Civilization** (map scripts): fractal or plate height maps, then start plots chosen by a scoring of the land, then
  "normalization" of each start's resources. Takeaway: score starts and fix the resources after the terrain.
- **StarCraft II** has no random map generator in the game (unverified for custom mods); its ladder maps are made by
  hand, with rush distances published in seconds.

## 5. Recommended architecture

One pipeline for every template; the templates differ only in step 1 and their default settings.

1. **Layout graph** (template code, about 1 ms). Nodes: kind (main, natural, base, town, field, cave, island, water
   body), position, radius, level (low / mid / high), resource set. Edges: kind (ramp, choke, path, bridge, tunnel,
   none), width, level change. Symmetry is applied here: the template places one fundamental part (a half, a quarter
   or a third) and the graph is copied by the symmetry group, so balance is exact by construction.
2. **Level field** (about 5 ms). Each ISOM corner gets a wish: level (low, mid, high), water or blocked. Nodes are
   painted as blobs (radius from the template, edge shape from noise so it does not look round); edges as corridors of
   the asked width; the rest of the map from the template's filler (noise heightmap for Melee, wide noise for
   Campaign, cellular automata for caves, water for Islands). Distances use the 2:1 diamond metric, as today's paths.
3. **ISOM back end** (existing, about 20 ms at 128 x 128). The level field becomes the sea / high / base wish list;
   patches (grass, mud, structure) come from today's noise and shares, kept off the protected node areas (as R49
   does now). `legalize`, `settle`, paint, symmetry repair are unchanged.
4. **Ramps** (existing kits). For each ramp edge: the cliff edge nearest the edge's midpoint, `planRamps` with the
   asked slope count, `reshapeForRamps` where no kit fits, then the plan again. Fallback where no ramp fits: move along
   the edge; then the shoreline "no cliff" join (paint a mid strip). Bridges likewise for bridge edges over water.
5. **Resources** (section 7): town hall spot, mineral arc from the layout library, geyser beside it, all checked with
   the game's placement rules (`units.cpp`).
6. **Fill and decorate**: unreachable walkable pockets (from `findRegions`) become clutter, high doodads or
   unwalkable terrain ("fill unreachable areas"); then `Editor::decorate` away from town areas and paths.
7. **Check and repair** (about 10 ms with `analyzePathing`): every base pair joined by ground (or by the template's
   rule: islands may be air-only), each main has the asked exits, choke widths within one tile of the asked value,
   rush distances within the asked range, resource placement valid. Repair what is local (widen a choke, move a
   mineral); otherwise try sub-seed k+1 (at most 8). Report the numbers on the page.

Determinism: one 32-bit seed, split per stage (`seed * prime + stage`), no time or thread order in any choice. The
page stores the seed and the sub-seed that passed.

## 6. Templates

Each setting has a default value and a one-line explanation on the page (feedback: explanations for settings).

### Melee

| Setting | Default value | How it is made |
|---|---|---|
| Players | 2 (2, 3, 4; up to 8 later) | Number of mains in the graph |
| Symmetry | 2p: Turn 180; 4p: Turn 180 (or Mirror both); 3p: approximate 120-degree turn | Copy of the fundamental part (exact for 180 and mirrors; 3p and 90-degree turns are approximate, as in the corpus) |
| Map size | 128 x 128 | |
| Bases per player | 4 (main, natural, 2 more); 2 to 8 | Nodes placed by distance bands: natural 30 to 37 tiles, third 50 to 70 |
| Main size | about 800 tiles (slider 500 to 1200) | Main node radius |
| Main height | high | Main level; natural one level lower |
| Main ramp width | 2 slopes (1 to 4) | Ramp edge, main to natural |
| Natural choke width | 4 tiles (2 to 8), buildable on/off | Choke edge from natural to the outside |
| Close-spawn distance | about 140 tiles start to start by ground (in tiles) | Ring radius and path detours tuned to the target |
| Mineral fields / geysers | main 9 + 1, natural 7 + 1, others 7 + 1 (each a number field) | Section 7 |
| Mineral amount | 1500 a field, 5000 gas (main); others the same | |
| Start locations | at the main's town hall spot | Movable after creation (they are units) |
| Fill | none / clutter / unwalkable | Step 6 |
| Water, patches, doodads | tileset shares (as today) | Today's shares and noise |

### Campaign scenario

- Settings: bases (2 to 8, default 4), map size (default 128 x 128 or larger), room between bases (default "wide":
  about 60 tiles or more), levels (bases high, low, mixed), water share, doodads.
- Made as: bases far apart (Poisson-disk sampling with the room as the minimum distance, no symmetry by default), no
  naturals, wide paths (8 to 12 tiles) or open fields between them, ramps of 3 to 4 slopes, noise filler with more
  high ground and patches. Resources: 8 fields + 1 geyser a base (the classic corpus), amounts editable. Start
  locations only for the players asked; the other bases are computer or empty.

### RPG

- Settings: regions (default 8 to 12), mix of region kinds (field, cave, town, coast, island), corridor width
  (default 3 to 6 tiles), towns (0 to 4), islands (0 to 3), levels.
- Made as: Voronoi regions on a coarse grid; each region gets a kind. Fields: open low ground with patches. Caves:
  cellular automata in a raised or unwalkable mass, joined by drunkard-walk tunnels. Towns: built terrain blocks
  (structure, plating, temples where the tileset has them) with a town hall spot and optional resources. Coasts: a
  water region beside land. Islands: land in water, joined by bridges where kits exist, else air-only. A spanning tree
  of the region graph plus a few extra edges (loops) gives corridors, so every region is reachable.
- Resources: optional (an RPG often has none); off by default.

### Maze (later)

- Settings: cell size (corridor width), wall kind (cliff or water or unwalkable), loops (0 to 30%).
- Made as: a perfect maze on a coarse grid (recursive backtracker or Kruskal), with extra edges for loops; walls are
  high ground or water; ramps only at chosen gates.

### Islands (later)

- Settings: islands (players x bases), water share, bridges on/off.
- Made as: Melee graph with water edges; land nodes grown into islands; bridges or no ground link. The check allows
  air-only pairs.

## 6b. Controls a mapper can reason about

The owner: "seed based is the way but the sliders we have today are hard to reason about".

### The current controls and their problems

Read from `apps/editor/core/views_new_page.inc` (`kShapeDefaults`, `newLoadTileset`, `params()`).

| Control | Range (default value) | What it does | Why it is hard |
|---|---|---|---|
| Width, Height | 16 to 256 (128) | Map size | Fine |
| Symmetry | None, Mirror left and right, Mirror top and bottom, Mirror both (4 players), Turn 180 degrees (2 players) | Mirrors the noise fields | Fine, but it silently changes the Bases count (odd counts become even; 2 bases with Mirror both become 4) |
| Smallest feature | 1 or 0.5 brush | Whole diamonds or half | A technical choice; few mappers know what it changes |
| Land scale | 5 to 150 (30) | Noise frequency in thousandths of a feature per tile | No unit a mapper knows; **inverse** (a larger value gives smaller land masses) |
| Coastline | 20 to 200 (75) | Frequency of the second octave | Same unit problem; its effect depends on Roughness |
| Detail | 60 to 400 (180) | Frequency of the third octave | Same; its effect depends on Roughness |
| Roughness | 0 to 100 (35) | Weight of the Coastline and Detail octaves | Three sliders interact with it; the result of one move is hard to predict |
| One share slider per terrain except the base ground | 0 to clamp(3 x default, 20%, 80%), in half percent | Share of the map for that ISOM terrain | **Odd maximum values**: each maximum is 3 times the Blizzard average, clamped. Jungle: Water 31.5%, High Dirt 39%, High Jungle 34.5%, Jungle 80%, Mud 20%. The base ground has no slider (it is the rest). 8 to 13 sliders a tileset. Names are ISOM terrains, not gameplay (water, height, cover). Nested terrains (High Jungle on High Dirt) count inside their parent. Calibration and the Rules change the result, so 10% asked is not 10% got |
| Bases | 0 to 8 (0) | Open circles on a ring with a Start Location | Means start locations; no resources; changed by Symmetry |
| Paths | on (on) | Straight walkable lines between bases | No width; no ramps where they cross a level |
| Bases on high ground | off | Bases and paths high | High ground without ramps is cut off |
| Doodads | 0 to 10 (0) | One doodad in each square of 13 minus the value tiles | The unit (a spacing) is hidden |
| Seed, Randomize, Randomize seed | text (12345) | | No history; Randomize also changes all the sliders |

Note: GitHub issue #138 is about the brush shape, not the sliders. The slider report "#138" is probably a Discord
feedback number; it was not found in the repo. The odd maximum values above are confirmed by the code.

The measured result of today's controls (default values, 128 x 128, 4 bases, Mirror both, 6 seeds, jungle and
badlands) against modern ladder maps, with the same survey (section 3b):

| Measure | Today's generator | Modern ladder (median) |
|---|---|---|
| Separate ground areas (64 tiles or more) | 10 | 1 |
| Open ground (places 12 tiles wide or more) | 4% | 17% |
| Narrow ground (places under 6 tiles wide) | 62% | 41% |
| Rooms (places 4 tiles wide or more, split by narrower chokes) | 20, median 48 tiles | 7, median 529 tiles |
| Level crossings (ramps) | 0 to 1 | 24 |
| Start to start (ground, close) | 72 tiles | 145 tiles |

So the problem is not only the controls: the noise makes many small, cut-off pockets. The layout graph fixes the
structure; the controls then choose the graph, not the noise.

### Principles for the new controls

- Few controls (6 to 8 a template), each in the mapper's words, each with 3 to 5 named steps (a segmented button),
  not a free number. A step stands for a corpus percentile (p25, median, p75 and the ends), so "normal" always means
  "like most real maps of this type".
- Each control changes one thing a mapper can see. Controls do not change each other's values.
- Units in the mapper's terms: players, bases, tiles (distances are in tiles, owner decision 2026-12-07). A small read-out under the preview shows the measured
  result (rush distance, bases, water %, ramps), so the mapper sees what the step did.
- The seed is always visible: a number field with Copy, Generate again (a new seed, settings stay), and Back / Forward
  through the last 20 seeds of this session (restore previous seed). Same seed and settings, same map.
- Advanced (collapsed, closed by default): the tileset's terrain mix in percent with one fixed range of 0 to 100% and
  a "Rest" line for the base ground; Smallest feature. The old noise sliders go away (their values come from the
  Openness and Height steps).

### Control set per template

Melee:

| Control | Steps (default in bold) | Generator parameters (from the corpus tables, section 3c) |
|---|---|---|
| Players | 2, 3, **4**, 5 to 8 | Main count; symmetry: 2p Turn 180, 4p Turn 180 (Mirror both as an option), 3p approximate turn |
| Map size | Small 96, **Normal 128**, Large 160, Huge 192 (by players) | Width and height |
| Bases per player | 2, 3, **4**, 5, 6, 8 | Base nodes; spacing = k x sqrt(map area / bases), k = 0.88 |
| Rush distance | Short, **Medium**, Long | Start to start by ground (close spawns), in tiles (corpus p10 / median / p90 by player count): 4p 130 / 140 / 146, 3p 124 / 151 / 160, 2p 144 / 162 / 179; natural by ground from the start 29 / 35 / 38 tiles (all player counts) |
| Openness | Tight, **Normal**, Open | Open share 13 / 18 / 23%; corridor width 6 / 7.5 / 9 tiles; rooms per 1000 tiles 0.6 / 0.46 / 0.4 (corpus p25 / median / p75, a little beyond) |
| Height | Flat, **Some**, Lots | High ground 20 / 42 / 55% of walkable ground; ramps 0.6 / 1.5 / 2.2 per 1000 tiles (about 10 / 24 / 36 on 128 x 128); main on high ground in Some and Lots |
| Water | **None**, Lakes, Coast, Islands | Water 0-1% / 5% / 12% at one edge / 25% with island bases |
| Doodads | None, Few, **Normal**, Many | 0 / 0.5 / 1.2 / 2 doodads per 100 tiles |
| Resources (advanced) | Main 9 + 1, natural 7 + 1, others 7 + 1 | Fields and geysers per base kind |

Campaign scenario:

| Control | Steps (default in bold) | Generator parameters |
|---|---|---|
| Bases | 2, 4, **6**, 8, 12 | Base nodes, no naturals; Poisson-disk spacing k = 0.77 |
| Players | **1 human**, computers 1 to 7 | Start locations; the rest of the bases are empty expansions |
| Map size | 64, 96, **128**, 192 x 128 | |
| Openness | **Tight**, Normal, Open | Campaign maps are narrow: open share 6 / 10 / 13%, corridor width 4 / 4.5 / 5 tiles, rooms 0.6 / 0.8 / 1.0 per 1000 tiles |
| Height | Flat, **Some**, Lots | High ground 25 / 34 / 41% of walkable ground |
| Water | None, **Lakes**, Coast | 2 / 10 / 22% |
| Towns | None, **Some**, Many | Building-sized flat lots for 3 / 5 / 7 towns of about 17 x 17 tiles (the corpus' building clusters), terrain only |
| Doodads | Few, **Normal**, Many | 0.2 / 0.5 / 0.8 per 100 tiles |

RPG:

| Control | Steps (default in bold) | Generator parameters |
|---|---|---|
| World | **Fields**, Caves, Islands, Mixed | Region kinds: fields (open low ground), caves (cellular automata), islands (land in water) |
| Regions | Few, **Normal**, Many | Rooms per 1000 tiles 0.3 / 0.6 / 1.1 (towns / RPG fields / caves, section 3c); room size 200 / 120 / 80 tiles |
| Corridors | Narrow, **Normal**, Wide | 3 / 4 / 6.5 tiles (UMS ridge widths) |
| Towns | 0, **1**, 2, 4 | Town lots of about 12 to 24 tiles across |
| Water | None, Lakes, **Coast**, Islands | As Melee; Islands joins islands with bridges or leaves them air-only |
| Height | **Flat**, Some, Lots | RPG maps use fewer ramps |
| Resources | **None**, Some | Optional bases |

### Presets

| Control | Melee 4p normal | Campaign scenario | RPG island |
|---|---|---|---|
| Players | 4 (Turn 180) | 1 human, 3 computers | 1 to 8 humans, no melee start layout |
| Map size | 128 x 128 | 128 x 128 | 192 x 192 |
| Bases | 4 per player (16) | 6 | 3 (towns with resources off) |
| Rush distance | Medium (140 tiles) | (not used) | (not used) |
| Openness / Regions | Normal | Tight | Normal regions |
| Corridors | (from Openness) | (from Openness) | Normal (4 tiles) |
| Height | Some (main high) | Some | Flat |
| Water | None | Lakes | Islands (25 to 40%), bridges on |
| Towns | (none) | Some (5) | 2 |
| Doodads | Normal | Normal | Normal |
| Seed | 12345 | 12345 | 12345 |

### Panel mock-up

- Top row: Template as tabs (Melee, Campaign scenario, RPG; later Maze, Islands). A change keeps the seed.
- Under it, one row per control: the label at the left, a segmented button with the named steps at the right. A hover
  on a step shows its numbers ("Open: about 25% of the ground is wide open; corridors about 10 tiles wide").
- The preview to the left, as today. Under it the read-out: "Rush 31 s (142 tiles) - 16 bases - water 0% - ramps 22",
  and a warning line when the check failed and a sub-seed was used ("Seed 12345, try 2"). The read-out is in tiles:
  "Rush 142 tiles - natural 35 tiles - 16 bases - water 0% - ramps 22" (owner decision: tiles, not seconds; no
  simulator in the controls).
- Seed row: the seed field, Copy, Generate again, Back, Forward.
- "Advanced" (closed): the terrain mix (0 to 100% each, a Rest line), Smallest feature, the resource counts.
- Create at the bottom, as today.

## 6c. The generator page and its feature widgets (owner decision, 2026-12-08)

The generator gets a full page of its own, not a part of the New map dialog. With the room of a page it shows more
controls than the 6 to 8 of section 6b: the named controls stay first, and the Advanced controls are on the same page
(in a closed section), not in a second window.

The preview is not only a picture: it has interactive widgets for the large terrain features. Each widget is a node or
an edge of the layout graph (section 5), so the mapper edits the graph in broad strokes and the generator fills in the
rest around it.

- Melee: a start location / main base (drag it; its size handle), the natural and other bases (drag, add, remove),
  chokes and ramps on the links between bases (drag along the link; width handle), the symmetry axes or center (the
  widgets of one base are mirrored or turned to the other players at once), the water and high-ground areas as
  shapes to paint or drag.
- RPG (later): area widgets of a kind (cave area, field, town, coast, island, marsh, shore, canyon) with a size and a
  shape handle, and the links between them (paths, bridges, cave mouths).
- Campaign scenario (later): bases with plenty of room between them, the player's start and the enemy towns.

Rules for the widgets:
- A widget that the mapper moved or set is pinned: Generate again and a new seed keep it and change only the rest.
  A pinned widget shows a pin; Unpin gives it back to the seed.
- A control change (for example Bases per player) adds or removes unpinned widgets only.
- The widgets keep the rules of the template: symmetry, base spacing, the resource rule; a drag to a place that
  breaks a rule shows why and snaps to the nearest valid place.
- The pinned widgets are stored with the seed, so the same seed and pins give the same map again.
- The preview with its widgets updates live (section 8, speed targets); the numbers (rush distance, natural distance)
  follow the widgets.

## 7. Resources

### Rules in Brood War

- Resource distance: a town hall (or start location) box must keep 3 tiles from every resource box, both ways (in
  StarDraft: `units.cpp`, the NearResources issue; the game's rule as StarEdit checks it). The corpus confirms 3 tiles
  is the minimum gap used (1071 fields at 3, 468 at 4).
- Fields and geysers are buildings: their tiles must be buildable / placeable ground (the placement rule of
  `units.cpp`); a geyser needs its 4 x 2 tiles free.
- Workers gather from fields within 12 tiles of the town hall (as the mining simulator does); the game's computer
  players use resource areas (the town areas in `pathing.cpp`, `townRadius` 12).
- Units: Mineral Field types 176, 177, 178 (same, different art); Vespene Geyser 188; start location 214.

### Standard layouts (measured)

- Main: 9 fields (10 in some), 1500 each; 1 geyser of 5000; fields at 3 to 4 tiles from the town hall box, center
  distance 6 to 7.5 tiles; the geyser on one side of the line, about 90 degrees round from the line's direction, at a
  3-tile gap.
- Natural: 7 fields (6 to 8), 1 geyser. Other bases: 7 to 8 fields, 0 or 1 geyser.
- Shapes: a straight or staggered column (Fighting Spirit: x = +6 / +7 alternate) beside the hall; an L round a corner;
  an arc. Avoid a line below the town hall in mains (SEN guide; workers on screen).
- Mining efficiency: fields that touch the 3-tile gap are mined fastest; the far ends of an arc are slower. The
  "ASL-style efficient layout" request needs measured trip times: use Simulate mining to rank the layouts.

### How the generator places them

1. The node's town hall spot: the 4 x 3 tile box nearest the node center that is buildable, with 9 tiles of buildable
   ground on the side away from the node's exit (the resource side).
2. A layout from a small library of offset tables (measured from the corpus: column, staggered column, L, arc) for
   the asked count, turned and mirrored to face away from the exit (8 directions; on the 2:1 grid a turn is done on
   the offset table, not by rotation of pixels).
3. Variation: per seed, small shifts of the far fields (0 or 1 tile), kept only when the gap stays 3 or 4 tiles.
4. The geyser at the free side of the line, 3-tile gap.
5. Check with the placement rule; on failure try the next layout or direction; then move the hall spot.
6. Score by Simulate mining (optional, slower; off for the live preview, on for Create). This is also the "mineral
   layout helper" tool (N fields round a town hall in an arc, with variation) as a separate brush later.

## 8. Fit with the codebase

### Keep

- `SimplexNoise`, `LayeredNoise`, `generatorTerrains` (terrain roles from data), the whole wish-list to ISOM back end
  (`fitInner`, `legalize`, `settle`, block snapping, stroke order, engine repair loop, symmetry repair).
- The share sliders, the seed field and the Randomize buttons of the New page.

### Replace or change

- `BaseRing` and the `rule` flags in `sample()`: replaced by the level field from the layout graph (a per-corner
  "locked level" plus "no patches" mask). The existing mechanism (forcing `land` / `massif` and the patch fields)
  already does this for bases and paths; it generalizes to node and edge masks.
- `TerrainGenParams`: add `GenTemplate template`, a template settings struct (per template), and the sub-seed.
  `bases`, `paths`, `basesHigh` become Melee settings.
- `generateTerrain` stays a pure Chk function (terrain only). A new `Editor::generateMap` step (or
  `generateLayout(...)` in a new `src/map_gen.cpp`) adds ramps, resources, start locations, fill and doodads, because
  ramps and units need the Editor.
- New files: `src/map_gen_layout.cpp` (graph and templates), `src/map_gen_resources.cpp` (layout library and
  placement), `src/data/mineral_layouts.inc` (generated from the corpus by a tool in `tools/`).

### Ramps and doodads

- Ramps: today they are a brush (`planRamps` on a stroke). The generator makes a two-point stroke across the cliff
  edge of each ramp edge. Owner decision: ramps are in for 1.0, and the generator adds them (TER-70's hiding in public
  builds goes away; a spec change in `docs/spec/terrain.md`). Where no kit fits after `reshapeForRamps`, the layout
  step moves the ramp edge along the cliff or picks another facing; only as a last try the sub-seed changes.
- Not every tileset has kits for every facing (`rampsAvailable`, `rampKit(era, facing)`): the layout step should pick
  ramp edges whose facing has a kit in that tileset.
- Doodads: `Editor::decorate` with an `avoid` list of town areas, mineral lines, ramps and choke corridors.

### Speed targets

- Live preview at 128 x 128: under 100 ms per candidate, under 300 ms with up to 3 retries; 256 x 256: under 500 ms.
  Today's terrain part: 25 ms and 120 ms (measured, STARDRAFT_GEN_TIME=1). `analyzePathing` on a 128 x 128 ladder map
  took well under 200 ms through the CLI (including file load).
- The preview may skip doodads and the mining simulation; Create runs all steps.
- Run the preview on a worker thread with cancel on change (the page already debounces slider drags).

### Tests

- Determinism: same seed and settings, same bytes (ISOM, MTXM, UNIT) for each template and tileset (extends TER-I5).
- Pathing: every pair of bases joined by ground (by the template's rule), for 50 seeds x 8 tilesets x each template.
- Resources: no NearResources or Unbuildable placement issue; counts as asked.
- Balance (Melee): per player, distances to natural, third and rush within 5% of each other (exact with exact
  symmetry; checked for 3p).
- Corpus regression: the generated Melee maps' measured numbers fall inside the corpus IQR (same script as section 3,
  as a test tool).
- Speed: `gen_test` time limits per size.
- Specs: new TER rules for templates, ramps in generation, resources; `tools/spec_check.py` keeps the code map.

## 9. Plan in phases

1. **Phase 1 (first version for 1.0): Melee only** (owner decision, 2026-12-08). Layout graph, level field, ramps by kits,
   resources with 2 or 3 layouts, start locations, the pathing check with sub-seed retry, preview numbers (rush tiles,
   natural distance). The new control set of section 6b with the seed row (Copy, Generate again, Back, Forward);
   the per-type data table of section 3c as generated data. Advanced: main size, ramp width, natural choke width,
   fields and geysers per base.
2. **Phase 2: Campaign scenario, then RPG.** Campaign scenario first needs a definition of success (what a good
   scenario map is). RPG: Voronoi regions with area kinds (fields, caves by cellular automata, islands, marshes, shores,
   canyons), towns, coasts, bridges; fill unreachable areas.
3. **Phase 3: balance tools.** Mining efficiency from Simulate mining (outside the controls); mineral layout helper
   as an editor brush. (The seed history is in phase 1, with the new controls.)
4. **Later:** Maze, Islands, pattern generator, image-to-map (an image's colors as the level field: it plugs in at
   step 2), more than 8 bases (with a Hyperion plugin, as asked), WFC for decoration.

## 10. Main risks

- Ramps: kits do not exist for every tileset and facing (`rampKit(era, facing)`), so some cliff directions cannot
  take a ramp; the layout must choose ramp edges by the kits it has. Making the ramp tools public for 1.0 means their
  review is now on the 1.0 path.
- The ISOM engine's repairs can narrow a choke or close a corridor that the level field asked for. The check catches
  it; the repair loop must widen the mask and repaint (cost: more retries).
- Exact symmetry: only mirrors and the 180-degree turn are exact on the 2:1 grid; 4p maps with a 90-degree look and
  3p maps are approximate, so balance must be measured, not assumed.
- Speed: retries, pathing checks and ramp planning together may exceed the preview budget at 256 x 256.
- Taste: generated melee maps will look generic. The aim is a good start that mappers then edit, not a tournament map.
- Corpus: 481 maps, but chosen by search relevancy (popular maps, some variants counted twice); 16 protected maps
  could not be read. The main-area, exit and room numbers are approximate (flood fills and a clearance threshold, not
  a full BWTA analysis). UMS maps often make their walls with units or triggers, which the terrain numbers miss.

## 11. Open questions for the owner

1. (Answered 2026-12-07: ramps are in for 1.0; distances in tiles; campaign maps need no Cosmonarchy handling yet.)
2. Which symmetries for 4p: Turn 180 only (as most ladder maps), Mirror both, or an approximate quarter turn?
3. Campaign scenario: are start locations and computer players part of the template, or terrain and resources only?
4. RPG: which region kinds matter most (caves, towns, coasts, islands), and are resources wanted there?
5. Mineral layouts: is a library of corpus-derived shapes enough, or should the generator search layouts with the
   mining simulation (slow) for "efficient mining"?
6. Default map size for Melee 3p and 2p: 128 x 128 (as most ladder maps) or smaller for 2p?
7. May the corpus script and a `get <map> layout` CLI command be added to the repo (`tools/`), and a summary of the
   corpus numbers as generated data (like `terrain_shares.inc`)?
8. The old shape sliders (Land scale, Coastline, Detail, Roughness) and the per-terrain share sliders: remove them,
   or keep them under Advanced (with a fixed 0 to 100% range)?
9. Maze: the corpus' "maze" maps make their walls with units and triggers on open ground. Should the Maze template
   make terrain walls (cliffs, water) as proposed, or open ground for a trigger maze?
10. The 79 Blizzard campaign missions are read from the game's data for the study only. May their measured numbers
    (not the maps) go into the generated data file?

## Sources

- scmscx.com map archive and its public API (used read-only, cached): https://scmscx.com (API as in
  `apps/editor/sdl_scmscx.inc`)

- Togelius, Preuss, Beume, Wessing, Hagelbäck, Yannakakis, "Multiobjective exploration of the StarCraft map space",
  IEEE CIG 2010: https://www.um.edu.mt/library/oar/handle/123456789/29280
- Togelius et al., "Controllable procedural map generation via multiobjective evolution" (2013):
  https://um.edu.mt/library/oar/bitstream/123456789/22906/3/ControllableProceduralMapGeneration.pdf
- Perkins, "Terrain Analysis in Real-Time Strategy Games: An Integrated Approach to Choke Point Detection and Region
  Decomposition", AIIDE 2010: https://ojs.aaai.org/index.php/AIIDE/article/view/12405
- "Improving Terrain Analysis and Applications to RTS Game AI", AIIDE: https://ojs.aaai.org/index.php/AIIDE/article/view/12889
- Richoux, "Terrain Analysis in StarCraft 1 and 2 as Combinatorial Optimization" (2022): https://arxiv.org/abs/2205.08683
- AoE2 random map scripting: https://forums.ageofempires.com/t/definitive-random-map-scripting-guide/104902 and
  https://docs.racket-lang.org/aoe2-rms/sections.html
- 0 A.D. random map generator: https://trac.wildfiregames.com/wiki/Random_Map_Generator
- OpenRA random map generators (playtest 2026-02-22): https://playingtux.com/articles/openra-playtest-20260222-available?lang=en
  and https://forum.openra.net/viewtopic.php?p=295108
- Wave function collapse (Gumin): https://github.com/mxgmn/WaveFunctionCollapse (not fetched for this report)
- Johnson, Yannakakis, Togelius, "Cellular automata for real-time generation of infinite cave levels", PCG workshop
  2010 (not fetched; citation from memory, unverified)
- Smith and Mateas, "Answer Set Programming for Procedural Content Generation", IEEE TCIAIG 2011 (not fetched; unverified)
- Red Blob Games, polygon map generation: http://www-cs-students.stanford.edu/~amitp/game-programming/polygon-map-generation/
  (not fetched)
- Melee mapping guides: https://staredit.net/6199/ and https://tl.net/forum/brood-war/95409-guide-map-making
- Liquipedia map list (pools and downloads): https://liquipedia.net/starcraft/Maps (not fetched)
- Worker speed in seconds: not verified (only used to compare with the feedback; the controls use tiles).
