# Source placement and reconstruction audit, 18 November 2026

The external research archive is `D:\Battleground Research\Warsong Gulch`. Its `search.py` indexes
777 additional claims in `data/reconstruction-audit.json` and `data/native-followup.json`: eight independent
axis/sign/swap fits, named site ownership, 41 fitted WMO placements, 35 original
visibility connections, render-marked envelopes, 16 scenery families and all
16 perimeter sectors. The new dated footage source is
[MrGM's 15 February 2019 remaster exploration](https://www.youtube.com/watch?v=h5hx30j18Wo),
with 18 hashed stills. Its exact PTR build and queue are not established.

The retained terrain and placements are Retail 12.1.5.70783. Named WorldSafeLocs
come from the separately retained original 8.1.5 table. Legacy 2.5.6.69546 is a
comparison pin. These editions do not become interchangeable live-game claims.

## Placement findings

Coordinates below are authoring W west, N flag axis and native normal height in
metres. Paper east/right is minus W. The flag axis differs from geographic north
by approximately 4.3 degrees. Physical paths, collision and support use native
hyperboloid points, never these coordinate differences as physical distances.

| Site | Source fit / finding | Native correction |
| --- | --- | --- |
| Alliance / Moonwood | North owner, blue | Correct already; preserved |
| Horde / Ember | South owner, red | Correct already; preserved |
| Alliance graveyard | W81.951, N168.662, H25.924 | Replaced former W75.6/N174.6/H39.46 and regraded both branches |
| Horde graveyard | W-63.126, N-158.879, H26.149 | Replaced former W-50.5/N-183.6/H37.34 and regraded both branches |
| Four field powerups | Best axis fit approximately .29m RMS | Existing positions and team/type ordering preserved |
| Woodland gazebo 22310475 | W-55.7813, N271.0176, original visible envelope about 15.39 x14.93 x17.42m | Added separate open gazebo on the eastern high shelf |
| Western graveyard gateway | Two posts, thin curved lintel, crescent and blue light | Refined existing gateway; it is distinct from the gazebo |
| Hollow trunks 23531879 / 23556982 | W132.035/N19.446 and W-167.402/N167.512 | Replaced living-tree proxies with broad open hollow stumps; retained original buried-root deltas |
| Camp tents | Four night-elf and two Orc origins | Replaced three estimated rear-hall tents; retain exact origins and explicitly omit a tent that obstructs the adapted ramp |
| Workyards | Four storehouse cranes, four logging machines | Replaced estimated hoists, fitted the mill to its logging-machine origin and dressed separate machine sites |
| Broken wagon 23606567 | W91.454665, N-19.324379 | Replaced an estimated cart pocket that overlapped a surveyed tree's root flare; source instance scale retained |

The graveyard return slice also included two downhill points after the
resurrection site. It now starts at the graveyard and follows only the homeward
branch. Native wave and guard traffic verify the corrected ordering.

## Runtime reconstruction

`relief-fit.json` records 2,340 sampled numeric terrain controls. The higher
resolution relief supplies the enclosing hills; the former estimated stacked
cliff decorations are no longer placed. Native hall foundations, playable
grades, tunnel paving, excavation apertures, upper crossings and separate roof
supports remain independently authored. Supported turn samples describe the
physical narrow roof bend to the ordinary bot navigation graph.

`tree-layout.json` retains all 224 tree/stump origins, 182 within the retained
rectangle and 42 outside. Accepted origins and source scales are not jittered.
Native route, structure, resurrection and steep-footing exclusions are explicit.
Family crown shapes and M2 heights remain footage estimates. The retained hollow
trunk WMO envelope is available and is treated separately from living trees.

`scenery-layout.json` fits the source camps, workyards, crates, vessels, benches,
weapon racks, timber and wisps. Original interior stores are not blindly moved
into the prototype's independently adapted rooms. Runtime clearance and footing
decisions are captured in `scenery.json`. Cliff-mounted hoists retain buried
source origins and receive native posts under exposed feet.

`liquid-fit.json` retains 153 liquid declaration cells in the prototype rectangle
out of 2,200 active cells across the full retained source. Their normal heights
are kept separate from a decorative waterwheel M2. Only exposed shallow
intersections with native ground are enabled, at a maximum .65m depth. This is
not evidence for a broad river or a new swimming route. The decorative wheel's
original M2 faces remain unavailable; its name does not establish the structure
or access below the Horde tunnel.

Gulch and Coppermere continue to share procedural boots, restoration orbs and
Fury fists through independent packs. Native simulation owns contact, effects,
availability and cooldowns; the renderer observes a bounded bob and rotation.

## Qualification and removal

All 91 Gulch visual IDs are tracked as copyright-sensitive project-authored
recreations in `src/modes/gulch/provenance.json`. This records resemblance and
removal dependencies; it grants no license or distribution clearance. No
original game mesh, texture, raster art or recording is a runtime asset.
Numeric source placement and relief recipes are also in the inventory.

Exact original Retail M2 faces remain unavailable in the approved archive.
Generic procedural silhouettes, adapted base interiors, some local headings
and route-driven placement omissions remain differences. Source geometry,
visibility portals and server traversal rights remain separate evidence.
Controller hardware, other platforms and physical audio listening need their
own checks. The task's native/render receipts and comparisons are retained in
`out/gulch-reference-audit-20261118`.
