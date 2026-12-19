# Starting-base repair runner

The bundled runner searches around placed start locations and reports one score row per start. For expansion inventory, placement, all-base scoring, and handoff, use the [whole-map workflow](whole-map.md).

The runner builds against StarDraft's region builder and reads the installed Remastered tileset and unit collision data. It requires CMake, a C++20 toolchain, and Git to fetch the same pinned StormLib and CascLib versions used by the StarDraft checkout. It runs without a StarCraft or editor window.

From the skill folder inside the checkout, build with PowerShell.

~~~powershell
$build = Join-Path $env:TEMP 'stardraft-pathing-repair'
cmake -S scripts -B $build
cmake --build $build --config Release
$runner = Join-Path $build 'Release/stardraft-pathing-repair.exe'
~~~

If the skill was copied outside the checkout, pass **-DSTARDRAFT_SOURCE=<checkout>** to CMake. With a single-configuration generator, the executable is directly in the build folder.

## Search from placed starts

Write a plain-text candidate file with one row per reviewed alternative. Columns are zero-based tile X and Y, expected MTXM tile value, replacement value, and **covered**, **exposed**, or **wall**. The fifth column declares the placement type. Blank lines and lines or trailing comments beginning with **#** are allowed. Multiple alternative replacements for one tile are allowed in the candidate file. A saved plan has at most one replacement per tile.

Start with a short list at each main. Use the StarDraft terrain picker and pathing overlay to find visually compatible partial tiles and inspect their walkability. Record the expected tile value and exact replacement from the map's tileset. The runner searches combinations of reviewed candidates. Identify bridges, naturals, and chokes by inspecting the map.

~~~powershell
$game = 'C:\Program Files (x86)\StarCraft'
$inputMap = 'path\to\source.scx'
& $runner search $game $inputMap candidates.txt proposed.plan 1 2
& $runner replay $game $inputMap proposed.plan proposed.scx
~~~

Use a fresh output map name. Applying a plan checks the original MTXM values, updates MTXM and TILE in the copy, and verifies the saved scenario.

The numeric arguments select the focus player and cap additional edits. Search uses a bounded beam, prioritizes paired trips and then common-region trips at that player, and keeps previously measured results at other starts. An optional final argument supplies an accepted seed plan. The solver tries fewer edits first, then uses a stable tile order to break equal scores. A bounded search cannot prove global minimality.

For the mapper-approved fallback, use **wall-search** and **wall-replay**. Review opening direction, exterior wall coverage, and local crossings manually. The runner verifies that a wall candidate opens minitiles while preserving existing walkable ones. Check the intact outer wall in the editor.

The mining model associates minerals and gas within 350 px of the start with that main. It samples legal worker-footprint placements on the walk grid near each resource and town hall, choosing the point nearest the opposite endpoint. It uses SCV and Command Center collision footprints as its representative profile. Terrain region IDs are independent of race. The scores CSV retains its race column and reports one row per start. Check tightly clustered or unusual main and natural layouts in the editor.

## Find and audit fitting tiles

Run the tile finder on the saved original map or on a copy with the target tile restored to its original walkable value. Pass zero-based build-tile coordinates and the placement type. It lists a visually ranked representative for each fitting walk mask without changing the map.

~~~powershell
& $runner tile-fit $game $inputMap 93 55 covered
& $runner tile-fit $game $inputMap 93 55 covered 0x0100
& $runner audit-tiles $game $inputMap proposed.plan
~~~

An ordinary candidate must retain at most 12 walkable minitiles, preserve the original low, middle, or high level of all 16 cells, and pass the resource-coverage or exposed-placement rule. Use the original floor around the formation when reviewing elevation. Include blocked cells in the elevation comparison to catch changes hidden by resource sprites, since elevation affects vision. An edited tile and its surrounding terrain should retain the same height relationship.

The finder derives a keep-walkable bit from the center of each mineral unit on the edited tile. Verify the marked targeting cell against the placed resource coordinates and protect any additional required cells with the optional mask. Bits are row-major from the tile’s upper-left minitile. For example, zero-based row 2, column 0 is bit 8 (`0x0100`) in the lower-left quadrant. The CSV reports both walkability and keep-walkable masks. The plan audit checks the automatically detected mineral cells and all minitile heights. Recheck any manually supplied mask against the chosen tile’s reported walk mask when saving the plan.

For Luna River tile (93, 55), Twilight value `13235` leaves the lower-left targeting cell open and blocks the upper-left 2×2 minitiles. It keeps 12 cells walkable and retains the original elevation. Confirm the whole-map scores and ground routes after choosing a mask. Two tiles with the same walkable count may change different shortest paths or worker approaches.

The starts-only runner screens candidates and seed edits for these guards. In a whole-map repair, also audit candidates and seeds against the hard seven-tile expansion buffer using every verified expansion depot center, including unplaced depots. The starts-only runner does not infer these centers. Replay supports reproducing existing plans, so audit them separately before handing off a replay. Mineral targeting and modeled pickup placement are separate checks. In live testing, use routine depot rallies or resumed mining to catch target selection failures that a direct Gather command could hide.

## Verify the candidate copy

Run the following on both versions:

~~~text
stardraft-cli check <map>
stardraft-cli get <map> distances pathing
~~~

Compare start-to-start and start-to-base distances, reachability, and the coordinates of newly reported gaps, narrow passages, or closed passages. Inspect the candidate tiles and affected regions on renders or in the editor. In-game worker trips are the final confirmation for mining behavior.
