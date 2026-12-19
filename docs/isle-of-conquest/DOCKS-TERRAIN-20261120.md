# Inland Docks relief, 2026-11-20

The marked view faces inland from the western Docks. In the retained gameplay
reference [Manny V, Isle of Conquest new-player guide, 0:50–1:05](https://www.youtube.com/watch?v=QB8amQQQzmE&t=50s),
the Alliance leaves its southern keep, travels past rocky shoulders, crosses
the bridge and approaches the Docks. [Around 3:00](https://www.youtube.com/watch?v=QB8amQQQzmE&t=180s),
the view across the Docks banner shows rounded gray rocky shoulders, conifers
and an open gap for the path. Later views show the work area and rock edge.
Freeze-frame edits mean video timestamps are not route-duration measurements.
The reference stills and their hashes are indexed in the separate local research
archive at `D:/Battleground Research/Isle of Conquest/docs/DOCKS-TERRAIN-ROUTE-2026-11-20.md` and
`D:/Battleground Research/Isle of Conquest/evidence/frames/docks-terrain-route-20261120/frames.json`.
They are references only; no screenshots or source models are runtime art.

The screenshot annotation was approximately projected into the native review
camera, with no occlusion filtering. It covers a broad inland strip rather than
an exactly registered source polygon. Comparison of the retained terrain data
showed that the former 20-source-unit (4.4 m native) bilinear controls flattened
some local peaks. In the more narrowly sampled inland area, the source heights
have a median near 4.5 m and a 95th percentile near 6.0 m, with isolated higher
peaks; this is not evidence for a continuous uniform ridge. Some separate
placed rock models line the basin edge. The footage alone does not establish
whether every visible shoulder is terrain or a separate object.

`tools/isle/fit_docks_relief.py` samples 2,856 numeric controls from the pinned
source height evidence on an 8-source-unit (1.76 m native) grid. At runtime the
independently interpolated control surface is smoothly blended into the existing
native terrain across the Docks hinterland, with reduced influence at the
boundary and protected existing road, Docks flag and five shore-side vehicle
pads. Existing building pads continue to take precedence. Locally steeper
slopes receive the same procedural rock coloring used elsewhere, and the
rendered terrain is refined in that region. The lake/ocean level, objective
coordinates, keep assignments and basic map orientation are unchanged.

The finer controls restore real local variation without claiming a full
resolution source mesh or exact capture of the video scene. After the change,
the landscape, full Isle mode and circulation tests passed, including both
Docks approaches and all five vehicle boarding and exit checks. Fresh native
frames were inspected. These checks do not replace a physical player or
controller playtest.
