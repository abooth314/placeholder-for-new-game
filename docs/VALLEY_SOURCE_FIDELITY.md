# Valley source-fidelity notes

The native `valley` mode remains an adapted, procedural battlefield. This pass
uses the offline `D:/Battleground Research/Alterac Valley` research archive as evidence, with its
Anniversary TBC 2.5.6.69546 map 30 survey and separately identified Retail
12.1.5.70783 AreaPOI markers. The archive's marker positions are not surveyed
doorways, flags, collision surfaces or resurrection locations. Reconstructed
general positions are from the TrinityCore Wrath recreation, not authenticated
original-server measurements. The archive's `docs/coordinates.md`,
`docs/atlas.md`, `docs/structure-interiors-detail.md` and reviewed section sheets
record the evidence and its limitations.

The requested target is one native metre per source coordinate unit. The
current playable layout has not yet been rebuilt to that target: the 0.91 fit
described below is an interim improvement to the existing map. It must not be
mistaken for a 1:1 reconstruction.

For the next layout, `assets/valley/source-anchors.json` retains 17 marker
positions separately from general spawns and cave pivots.
`tools/valley/check-source-fit.py` evaluates the proposed 1:1 Fermi embedding
at curvature radius 1,024 m and source origin X=-324.235, Y=-250, Z=0. Across
136 marker pairs, the analytic horizontal native distances average 0.380%
above the source-plan distances, with a 1.587% maximum. The reconstructed
generals are 2,103.717 source units apart in plan and 2,120.526 m apart in that
embedding. Finite negative curvature cannot preserve all distances of a flat
two-dimensional source survey exactly. Including marker elevations, the same
analytic fit averages 0.561% above source XYZ separation and reaches a 1.746%
maximum; the lifted general anchors are 2,125.452 m apart versus 2,104.258
source XYZ units. Neither comparison measures a terrain-surface route or an
actual runtime placement.

`tools/valley/export-expanded-triangle-grid.py` derives editable numeric corners, cell
centers and hole states at the original 25/6-unit source cell spacing. Its
expanded crop compares 1,994 off-grid ground points with the retained source
lookup; maximum absolute height error was 0.0000024 source units. The 230 by
698 source-corner grid covers source north -1750 through 1154.167 and source
east -150 through 804.167, including both cave-model pivots. Its 392 recorded
hole cells remain observations, not reconstructed cave floors. The earlier
8 m bilinear survey had a 2.89-unit 95th-percentile error and a 62-unit maximum
in its 1,985-point comparison. Navigation remains a separate, bounded 121 by
365 lattice at approximately 8 m spacing; its reachable routes and rendered mesh do not inherit the height
comparison's accuracy automatically. The diagnostic evaluator in
`source_survey.cpp` is not the active battlefield. Source hole cells are
recorded but not yet cut in that ground-only preview: caves, mines, buildings,
bridges and their supports need coordinated reconstruction. A first road
trace is retained under the task output as a rejected candidate because its
sampled grades and possible bridge crossings need further investigation. It is
not used for placement.

## Orientation and adaptation

The source axes are X north, Y west and Z up, hence east = -Y. Alliance/Dun
Baldar is north; Horde/Frostwolf is south. The North Dun Baldar bunker is north
of the South bunker. The East Frostwolf tower is east and slightly south of the
West tower. The native Iron and Ashen sides keep those respective relationships.

The existing general positions remain fixed at roughly 1,914 m apart in the
native ambient metric. The reconstructed source generals are (X,Y) =
(722.430,-10.998) and (-1370.900,-219.793), about 2,104 source units apart in
plan. A 0.91 adaptation factor relates that separation to the existing native
scale. A source plan distance is not a curved-world geodesic, and matching a few
relative distances is not a global, uniform survey fit.

| Source reference | Source (X north, Y west) | Native adaptation |
| --- | --- | --- |
| Dun Baldar south / north bunker markers | (571.535,-80.543) / (668.040,-128.176) | Slatewall / Northwatch Redoubt are ordered south to north and retain an approximately 100 m separation. |
| East / West Frostwolf tower markers | (-1312.650,-315.886) / (-1288.900,-256.613) | Coalwall / Cinderhold Redoubt are ordered east to west; Coalwall is farther south. |
| Irondeep mine marker | (793.751,-330.197) | Coppervein flag is at Fermi east 278, north 1016, northeast of the Iron general. |
| Coldtooth mine marker | (-946.912,-195.454) | Emberdeep flag is at Fermi east -30, north -565, northwest of the Ashen general. |

The new mine locations and their trails are playable interpretations around
the marker relationships, not traced source entries. The northern approach
crosses a widened eastern ridge; the southern approach joins the existing
Emberpine passage. Both use an editable short bent gallery. The archive's mine
visibility graph has more branches and two cycles; it is not evidence of legal
movement through those portals and this implementation does not reproduce its
complete network.

The active Emberwatch upper stair was obstructed by a previously placed
`Lantern at the lower shelf`. Moving the southern lantern from road station
-188 to -235 removed that overlap; a full-field infantry test subsequently
walked the authored stair route in both directions. This is a local repair to
the interim map, not a source-surveyed lantern location.

## Structures and remaining gaps

`assets/valley/southern.json` adds a rounded, tiered Ashen hall and open stacked
towers with native stair ramps, landings and archer posts. The hall is a compact
adaptation, about 16 m across, of a source floor-candidate envelope around 47 by
48 source units. Its visible polygonal roof uses a conservative pitched
collision cover. `assets/valley/structures.json` adds a covered upper firing
room to the existing Iron bunker, retaining the native stair and roof route;
it is not a full reconstruction of the source's two internal flights.
`assets/valley/mines.json` owns the walkable slabs, walls, roof and route points
of the interpreted gallery. Its mineral finish and timber bracing are
procedural; its compact, orthogonal tunnel is not the source's larger branching
mine. All parts are editable procedural recipes.

The source-scale work is staged separately from the playable field. The two
hall fixtures use selected source floor-component centroids, while the northern
bridge and southern towers use their distinct WMO pivots. Their locally graded
approaches are adaptations. Native local movement and frame checks do not
establish that these fixtures can be included in a connected match. Both halls
passed isolated native floor, cover and two-way entrance tests. A test found that the northern hall's
locally clear, walkable approach belonged to a different terrain component from
the survey's default deployment. The isolated hall and bridge fixtures now
select a local approach component for their diagnostic homes. This permits a
local traversal test; it does not solve or assert cross-valley connectivity.
The separate cave modules provide supported
spans, turns and a removable gate but do not yet define either starting cave.
Retained source visibility interfaces and a floor-like component establish
three ordered cave anchors; they do not establish the intervening full route,
terminal endpoint, player spawn or collision. The expanded source terrain
crop includes the southern terminal anchor, but does not reconstruct its tunnel.

`source-structures.json` now records all four northern bunker WMO pivots and
all four southern tower pivots from the 2.5.6 build. Source-based isolated
fixtures retain those eight positions; their entrance headings and local terrain
pads remain approximations. The corresponding Retail map markers and Wrath
reconstructed banner positions are separate evidence. In particular, the
Horde tower banners lie near their WMO pivots at about 21.8 m above them, and
the northern bunker's reconstructed banners are around 12.6 m above their
pivots and offset horizontally. They cannot safely be snapped to terrain.

The candidate southern footbridge uses the measured 586276 pivot and a
piecewise crowned deck inferred from shallow upper faces in WMO 108125. Its
native yaw-only placement approximates the source tilt and cross-roll; the
selected faces are not proof of live collision. Infantry crossed that isolated
bridge in both directions in the native fixture; it is registered as a recipe
but not placed in the playable match. The northern bridge's central solid
underlay was divided into short sections below its sloped support plane after a
flat collider was found protruding through the deck. Infantry and a catapult
crossed that isolated bridge in both directions. Its outer 12 m deck sections
are flattened approximations imposed by the recipe's part-center bounds.

The faceted northern bunker recipe is registered but not yet placed in the
match. In four separate local fixtures, infantry traversed its supported stair
route and reached the corresponding reconstructed banner, then returned; roof
cover was also checked. Its wall panels and conservative stepped collision are
adaptations. The separate Horde tower recipe now has a supported center floor
at the reconstructed banner height, revised landing edges, and a wider first
stair flight. In four locally graded source-pivot fixtures, infantry moved
from the approach to the lookout, to the reconstructed banner, back to the
lookout and down to the approach. The first flight was widened after a single
long return command stalled at Iceblood; waypoint-by-waypoint movement alone
had not exposed that issue. These floors and the stair route are adaptations,
not evidence of the original collision. The tower recipe is registered but is
not placed at these source pivots in the playable match. The upper enclosure
uses three faceted wall panels and a six-sided roof informed by the 2.5.6 tower
section. Its open front and right side are wider than the source section so the
interpreted stair and banner landing remain usable. Conservative short box
colliders follow the visible panels; checks sample those walls and the overhead
roof. The lower and middle tower silhouette, openings, posts and circulation
remain simplified and are not a source-exact reconstruction.

For the starting caves, the retained source evidence describes a shared bent
hall and a longer southern terminal; their total model extents differ by about
97 source units. Sparse point intersections and selected face IDs are retained
in `out/valley-source-fidelity-20261120/caves/cross-sections.json`; those points
do not establish a connected walkable route or a gate or spawn position.

The existing road bends, most terrain relief, cave deployment positions,
outlying objectives, fort compounds and bridges are still the earlier native
interpretation. The starting caves do not reproduce the archive's distinct
edition-specific source locations. The two sources' positions above do not
constitute a complete source-to-native fit, and source-model openings, hidden
helper faces and visibility apertures do not establish live collision or
traversability. No live game, physical controller or audio listening was used
as evidence for this pass.

The broad `valley` test still fails in the shared checkout during the opening
countdown. In the focused diagnostic, all four sampled ground guards had four
valid patrol points but moved 0 m, and their scripted control reports said
`Waiting for match`; the sampled tower lookout remained at its post. The match
currently marks scripted actors inactive during preparation, and its native
patrol code defers to those scripted actors. The later gate-mustering and
post-opening assertions in that test therefore did not run. The preceding
bridge, ford, entrance, roof and retreat checks did run. Both the scripted and
native siege-retreat fixtures used supported deck goals and moved away from a
visible enemy inside minimum range. This diagnosis describes the tested shared
checkout, not a source-world behavior or proof about later changes by other work.
