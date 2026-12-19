---
name: stardraft-pathing-repair
description: Diagnose and repair Brood War mining pathfinding regions across an entire map with StarDraft, including starting locations, naturals, and other expansions. Use for placed resource formations when improving worker region alignment while preserving depot placements, mining lanes, crossings, and ground routes.
---

# Repair Brood War mining regions

Treat a map-wide request as covering every resource base, including mains, naturals, mineral-only bases, and outlying expansions. Keep the saved source as the baseline and work on a separate copy. Read [Whole-map workflow](references/whole-map.md) for base inventory, legal depot placement, worker approach tracing, and search.

## Choose a workflow

- Inspect the source render, group its resources into actual mining formations, and mark bridges, ramps, narrow crossings, and their approaches as protected. Use each placed start for its main. At an expansion choose the legal, grid-aligned 4×3 depot footprint on the resource level that minimizes the summed distances from the depot center to the resources. Check the Hatchery, Command Center, Nexus, and start marker at that center.
- The current StarDraft MCP `map_repair_pathing` tool works from placed starts. Use it for a starts-only request or as one source of candidate tiles for the whole-map search. Pass a saved map, a new output folder, and reviewed protection rectangles. Use inclusive zero-based tile coordinates for `protected_areas` and optional `exposed_areas`. Omit exposed areas to search under resources only. Check the entire base inventory before accepting its patch.
- Use StarDraft’s terrain-region builder to evaluate all legal depot centers and their resource formations on each candidate. The [bundled probe and replay workflow](references/workflow.md) provides the SCV and Command Center model and terrain plan format. Its search and score output currently cover placed starts. Extend or drive the region analysis for expansions explicitly.

## Search and verify

- Record the original all-base scores first. Pair each modeled pickup approach with its return approach. Track both the number of paired trips and the largest group of paired trips in one region at each base. Aim for every trip paired and every base in one common region. Read the pickup and return points and region boundaries when the totals stall.
- Try single resource-covered edits first, then combinations and reviewed quiet ground. An ordinary edit crosses from at least 13 walkable minitiles to at most 12 of 16. Use real, visually compatible tiles at the same elevation and minimize newly blocked cells. Keep exposed edits at least 15 build tiles (480 px) from every actual spawn, measured to the tile’s nearest pixel. The exception applies when every newly blocked 8×8 minitile is covered by a mineral or geyser collision footprint.
- Resource collision coverage alone is insufficient. Keep the mineral targeting minitile walkable and preserve elevation at every minitile of the edited build tile, including the newly blocked cells. Use [the `tile-fit` search and `audit-tiles` check](references/workflow.md#find-and-audit-fitting-tiles) to screen masks. Validate autonomous mineral assignment separately from a worker’s ability to gather from an explicitly commanded patch.
- Use the hardest deficient bases to guide candidate selection. Rebuild regions and score the entire map after each candidate. Try the original and the best verified repair as seeds. Keep distinct alternatives and allow temporary mining-score regressions inside the search so an early edit can be replaced. Preserve worker clearance, legal depot positions, protected terrain, and routes in the accepted map. Use the reviewed inner-wall fallback only with the mapper’s permission.
- Prefer fewer edits among equally good verified results. Prune redundant tiles and reopen the saved map to check its depot placements, per-resource scores, reachability, ground distances, and new pathing problems. Deliver the separate map, tile plan, and before-and-after evidence covering all bases. Name any remaining split and distinguish modeled results, simulator observations, and live Brood War tests.
