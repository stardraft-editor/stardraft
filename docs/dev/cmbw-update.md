# Cosmonarchy BW (CMBW)

`<P>` = install's `Prerelease`; `<maps>` = `CMBW-maps`. Probes: `-Dcmbw_probes=ON`, `tools/plugins/cmbw/probes/`
(usage in each header).

## ISOM terrain rules

Cosmonarchy BW maps use the mod author's terrain rules: `mapper_cm.isom` (the Mod terrain mapper's), on Google Drive
(file `1dJeF4NT5SieYNO_re3OtwWhtLA9Mr9Nj`). The program has it as `src/mods/cmbw_mapper_rules.inc`; the author updates
the file, so each release gets the newest: `tools/release.py check` runs
`python -I tools/plugins/cmbw/fetch_mapper_rules.py` (it writes the `.inc` when the file is newer; publish commits it
with the changelog). Run it by hand to take a new file between releases (`--check`: only tell). Program options >
Plugins > Terrain rules override replaces these rules with a file of the user's.

A newer rules file changes the mod terrains' pieces: run `cmbw_neighbors` after it (below) and commit both. With an old table
the brush does not know which new pieces fit together, and `cmbw_test` fails ("the neighbor table is the maps'").

## Generated tables (`src/mods/`)

| File | Command |
|---|---|
| `cmbw_unit_tiers.inc` (id → tier only), `cmbw_crigs.inc` | `python -I tools/plugins/cmbw/cmbw_update.py` |
| `cmbw_crigs.inc`, `cmbw_crig_words.inc` only (each release: `tools/release.py check` runs it; publish commits it) | `python -I tools/plugins/cmbw/cmbw_update.py --crigs` (pulls Cosmonarchy-GPTP's development branch) |
| `cmbw_rules.inc` (colors, ready sounds, units with no range from height) | the same command (`cmbw_rules.py`) |
| `cmbw_isom.inc`, `cmbw_isom_pieces.inc` | `cmbw_isom_learn <maps> <tileset dir> <out> <pieces out> <votes.txt>` |
| `cmbw_neighbors.inc` | `cmbw_neighbors <maps> --inc src/mods/cmbw_neighbors.inc <P>` |

Hand-written: `cmbw_crig_docs.inc`.

## Code that StarDraft follows by hand

`cmbw_rules.py` keeps a hash of the plugin's code behind our hand-written rules (`WATCHED`: tile height, range from height, how a
comment and its values are read, format, table_edit, recolor) and of each command, in `gptp_watch.json`. The release check
warns about each one that changed. Then: `git diff <commit> origin/development` in a full clone, change StarDraft if
necessary, and `python -I tools/plugins/cmbw/cmbw_rules.py build/cmbw/Cosmonarchy-GPTP --accept`. A new hand-written rule
gets a row in `WATCHED`.

## Engine

Each mod terrain: 15 ISOM values past the game's and a template game terrain (`IsomTerrainTable::withExtras`). Tiles =
template's, then `IsomGrid::putPieces`; `pickPiece` filters by `cmbw_neighbors.inc`. Rects with no piece stay the null
tile: no approximate fills.

## Mod update

1. `cmbw_update.py`
2. The mod's maps changed: `cmbw_isom_learn`, then `cmbw_neighbors` (the table above).
3. `cmbw_test <P> <map> <new dir>` per tileset (~1 GB).
