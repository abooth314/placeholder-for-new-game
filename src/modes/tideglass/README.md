# Tideglass Reach

Open **Battlefields → Tideglass Reach**. Choose Keelward or Kilnward and one of the
project's six classes, or watch the native bots. **Activate** claims a nearby flag;
**Tab** opens the tactical map. The provisional title, faction identities and
`tideglass:reach` session remain stable.

This is a reference-guided reconstruction of **Battle for Gilneas**, replacing
the rejected original diagonal-channel map. Lighthouse is the western coastal
capture yard, distinct from the tall offshore lighthouse and the broken cliff
tower. Waterworks is the southern district of three houses, a waterwheel and
channels with two modern stone crossings. Mines is the northeastern yard below
the cliff-cut shelter and elevated graveyard. The central Overlook, southwestern
Stronghold, northeastern staging ship, coastline, outer ruins, wrecks, northern
fleet, landward wall and southeastern rainbow corner follow the same source fit.

## Selected reference and geometry

The geometry baseline is published map **761 / Gilneas_BG_2**, pinned client
**12.1.5.70783**. The four archived terrain/placement snapshots were compared;
70783 supplies the current Waterworks crossing revision. Forever map 3005 and
the abandoned city concept 736 are not reconstruction input. The reference
archive is `D:\Battleground Research\Battle for Gilneas`; it is an authoring input, not an installed
runtime dependency.

`reconstruction.json` records the selected queue, anchors, route traces,
perimeter sectors and transform. Source X increases north and source Y west.
The human-readable authoring chart is:

```text
east  = (1100 - source_Y) * 0.72
north = (source_X - 1120) * 0.72
height = source_Z * 0.72
native Fermi (u,v,h) = (-east,north,height), curvature radius L = 256 m
```

The 0.72 m/source-unit factor is an explicit fit, not a claim about WoW's metre
conversion. Native points are lifted onto H3; the ground metric is
`du² + cosh²(u/L) dv²`. Chart differences, ambient geodesics and traversed surface
routes are separate measurements. The signed transverse convention matches
the earlier authored convention. The tactical atlas and the shared camera's
reflected-chart view show north up and the western coast left.

`survey.inc` retains the outer and center samples of the source terrain cells
over the selected extent, quantized to 0.05 m. A continuous four-triangle fan
uses each cell's measured center. `routes.inc` contains surveyed height stations
on curated road traces. Local native foundations, stair aprons, spawn benches,
bridge landings and covered mine roofs adjust this surface explicitly.
Road-only grading stays within 2 m of the measured relief; sparse trace stations
cannot carve away an intervening source hill.
The native admission outline follows the eight-sector survey's inner landward
faces and includes the authored mine loop. It is not asserted as Blizzard's
server enforcement boundary. The offshore island, wreck field and fleet are
scenery beyond the ordinary admission outline.

Tideglass's procedural ground palette uses damp, desaturated olive turf,
cooler worn-earth paths and gray slate on ground already classified as blocked
by the native terrain sampler. Low-frequency mottling blends the dark and
light colors. The regional palette is blended at 48% with the shared detailed
ground shader, retaining its rock seams, grain and trail wear in the 3D view;
the atlas uses the same authored colors. The palette follows the requested
Gilneas reference atmosphere without loading original terrain pixels. It is
presentation only: the surveyed heights, water, supports and movement admission
continue to use their existing owners.

The 20 November 2026 placement recheck compared the pinned source coordinates,
the client UI-map assignment, an in-game map visible in archived footage, the
actual native camera projection and ground views. The source and tactical map
agree on the blue/Alliance Stronghold in the southwest and the red/Horde ship
Landing in the northeast; no faction swap is supported. The native 3D camera
uses the reflected-chart basis to agree with the tactical atlas without moving
the surveyed sites.
The source view of the
Alliance gate is `media.video.midnight-blitz` at 0 s; the Horde dock and its
red standards appear in `media.video.midnight-warrior` at 0 s. Both recordings
are dated but their exact client builds are unverified. The pinned numeric
survey, rather than an unlabeled image, owns the objective coordinates.

The following distances use the gate/flag anchors, not screen pixels. Source
plan length is the Euclidean source-XY separation multiplied by the explicit
0.72 fit; ground geodesic is measured on the native H² ground slice, and ambient
geodesic joins the lifted H³ endpoints. None is a walked road length.

| Anchor pair | Source plan fit | Native ground geodesic | Native ambient geodesic |
| --- | ---: | ---: | ---: |
| Stronghold gate–Lighthouse | 109.0 m | 125.2 m | 126.5 m |
| Landing gate–Mines | 105.4 m | 112.5 m | 112.6 m |
| Lighthouse–Waterworks | 243.8 m | 244.3 m | 244.4 m |
| Lighthouse–Mines | 269.2 m | 271.6 m | 271.6 m |
| Waterworks–Mines | 195.2 m | 211.1 m | 211.3 m |

Curvature therefore stretches some separations noticeably: the first pair is
about 15% longer on the ground than the fitted flat source plan. This is a
known adaptation, not an assertion about source-game metres. In separate
native movement runs, a supported position inside the Stronghold gate to a
point 3 m from Lighthouse took about 134 m of accumulated walking; a supported
position on the Landing dock to a point 3 m from Mines took about 123 m. Both
were walked back as well. These are actual selected routes with slightly
different endpoints from the anchor table, not shortest-path measurements.

`hydrology.cpp` reconstructs active liquid cells from the pinned MH2O masks and
their actual height vertices. Explicit clipped faces preserve small shore
fragments and sloping freshwater. Simulation depth and swimming use the same
bed, membership and surface fields. Ocean datum is native height zero.
The prototype does not infer a universal fatigue distance from an atlas edge.

The 20 November underwater recheck compared the playable interior's 3 m sample
grid directly with the archived 70783 terrain vertices and active liquid cells.
Among 1,699 source-wet samples, the largest bed-height difference after the
0.72 fit was 0.025 m and the largest liquid-level difference was 0.005 m;
the liquid-region classifications agreed across the grid. One shoreline sample
with only 0.017 m of source water became dry after quantization. This is a grid
comparison, not a claim of exact source collision or every shoreline contour.
For example, one sampled column under the Landing ship is about 11.9 m deep,
and one at the west Waterworks bridge is about 5.6 m deep. Terrain relief, liquid
height and these depths use fitted native metres, not independently established
WoW metres. Server fatigue, offshore limits and underwater collision are not
established by the archived terrain data.
Native shore support extends to 1.4 m depth so the standard humanoid can reach
the swimming threshold instead of stopping at the old 0.72 m navigation edge.
Actors have walked from dry land into wading and swimming and back at both the
western coast and Landing coast; separate native swims cross the west bridge
channel and the water beneath the Landing ship in both directions. The western
coast test also dives, consumes breath and resurfaces. In the deeper native
check the swimmer descended 11.85 m and reached within 0.035 m of the fitted
seabed without passing through it, then returned to the surface. These exercise
the prototype's simulation and do not establish the source game's swimming rules.

## Structures and scenery

All models, materials and cues are project-authored editable procedural recipes.
No client mesh, raster material, finished game model or recording is packaged.
`author_rebuild.py` writes `content/scenery.json`, `content/details.json` and
`content/interiors.json`, split by encoded byte size as well as recipe count;
`author_scenery.py` remains a compatible authoring entry point.
The current pack contains 129 editable visual recipes and five synthesized cues.
`author_buildings.py`, `author_interiors.py`, `author_mine.py` and
`author_ship_detail.py` supply the editable building, room, mine and ship
refinements consumed by `author_rebuild.py`.

`buildings.hpp` owns fitted origins, bearings, major footprints, floor heights
and doorway offsets for the six separate source houses and the two Stronghold
buildings. The recipes provide real door and window cuts, collision-backed
glass panes, recessed frames, plaster and timber panels, steep layered slate
roofs, chimneys, hearths, counters, bottles, benches and native entry stairs.
House C separates its 13.4 by 13.5 m low room from the projecting upper roof
envelope. The gallery, supported rear bay, posts, side eaves and two continuous
stairs retain an explicit native circulation adaptation. Source liquid cells
keep their riverbed; the overhanging roof no longer expands the terrain pad.
Precise source upper-floor and rear-bay access remains qualified.

The staging ship has a ribbed tapered hull, dock and graded shore gangway,
main deck, lower hold, aft cabin volumes, quarterdeck stairs, small wheelhouse,
masts, rigging and procedural torn sail sheets. Those interiors and supports
are fitted recreations of the archived group/portal topology, not exact client
collision. The ship's upper deck and its covered lower supports remain separate.
The Landing crew now musters inside the supported lower hold, among the fitted
cannons and cargo, with timber ribs and stringers along the hull. A 2012
pregame recording (`media.video.out-of-bounds`, around 0 s) shows players
assembled in that hold. The later Midnight clips show players on the dock
shortly before release, after they could have moved; the exact current-client
spawn positions are not established by those views. The open stair hatch and
the navigable side-pier connection remain native circulation adaptations.

`mine.hpp` and `mine_layout.inc` fit the source's five-portal loop through its
exterior, hallway, LargeRoom and SmallRoom. Native lower paving, rails, timber
braces, rock shells, chambers and a supported entry ramp occupy covered terrain
cuts. Ground and solid earth remain above the cavities. The source establishes
an authored interior; ordinary current battleground entry is unproved. The
native entrance and flat lower-floor datum are deliberate playable adaptations,
not evidence that the current WoW queue admits the same route.
Outer rock sections close the native chamber envelopes while leaving the fitted
portal routes open. The large and small rooms use tiled native shells, rather
than the source's exact irregular wall meshes.

`wall_layout.inc` retains measured curtain-crest stations and two tower tops for
the landward WMO. Its long bent footprint replaces the rejected row of short
background blocks. Continuous procedural foundations, Gothic buttresses,
parapets and steep tower crowns approximate the visible source silhouette.

`reference_placements.inc` retains individual source XY, yaw and scale for the
recreated M2 families: pines, oaks, stumps, bushes, marsh grass, reeds, fences,
walls, lamps, grave markers, mounds, wagons, carts, tracks, coal, boats, work
shelters, windpumps, small furniture, bottles, paper and debris. Grounded props
settle locally; floating and elevated origins remain distinct. Native route,
doorway, objective and graveyard clearances omit conflicting vegetation rather
than moving its origin. The diagnostic exports each accepted/omitted source ID
and reason. Source collision helpers and unimplemented critter/effect assets
remain separately inventoried.
The measured pine, waterwheel and waterfall/rainbow effect extents use
compensated recipe normalization. Tall pines use separate lower/crown props,
irregular drooping boughs and a clear lower trunk. The opaque gatewall family
is a measured single masonry block. Furniture dimensions use the pinned client
chair, table, bench, wall shelf, crate, barrel, bed and cannon bounds; other
family shapes remain approximations. The two stable variants are measured
open plank lean-tos, rather than generic gabled sheds.
The 1,828 global-plus-selected WMO attachments have stable inventory IDs in
`survey.json`. `furnishings.json` records 142 per-room numeric fits and all
unrecreated, floor-envelope and aisle omissions among the 961 examined house
attachments. Room positions preserve source physical proportions in the rigid
native building frame. Source culling/current visibility and exact meshes are
not reproduced. Repeated placeholder beds/counters were removed. Structural
hearths and the supported gallery stair are native adaptations. Unsupported
small dressing is omitted with its source ID when its carrier is absent, as
are wall planks whose partition is absent or conflicts with a native aperture.
`structure_fit.hpp` owns measured main-floor offsets and the House C gallery
rise (6.58899m); both native data and authoring scripts consume it. House C has
a tall hollow roof in the same native placement, with thin shell colliders and
source-fit maximum height, preserving actual upper-floor headroom. Exact source rooms and access
remain qualified.
The Stronghold turret now fits source local center (3.68,11.47) and height
53.18619*.72 above the WMO root, with a tiered conical silhouette. The ship
fits the roughly 25-source-unit hull beam and 3.75048m main/raised-deck delta;
its hatch, stair and side-pier connections remain native approximations.
Its source-fit centerline is X1430.9; the pier connects on the matching dock
side through real rail/hull apertures. `ship_furnishings.json` records 18 fits
among 32 cannon/torch/crate/barrel candidates, including six cannons arranged
in two rows, with source XY and native floor settlement.
Ornamental detail, wreck fragments and exterior ruin damage remain simplified.
The second structure pass separates the 7.622 m measured aft cabin from the
whole stern deck, shortens the bow hull while retaining its connected deck,
and gives the nearly horizontal forward spar its own transported frame.
Source-positioned cargo remains visible; the usable route goes around it.
Stronghold enclosure clearances follow the actual building rectangles and
entry strips, preserving more of the source polygon around the rear and sides.
The Stronghold entrance has paired flame-topped stone posts. The Landing has
a timber gate and paired faction-colored standards, guided by the two dated
start views. Full-height invisible closed barriers still own preparation
collision; the gate leaves and the native shore gangway are playable adaptations.

Both Waterworks bridges now fit the source upper-stonework width of about
10.7 m and the 29 m fitted length. Editable ribs describe the pointed masonry
arch on either side, with continuous independent walk planes above the
preserved riverbed. The source-placed Worgen barricade by the west crossing
has its own broken-board recipe, based on pinned model 308640; its exact
source collision remains unknown and the native central collider is an
approximation. It narrows one extreme edge of the approach. Actual actors have
walked both bridges in both directions at three lanes, including the banks,
without swimming or dropping below the deck.

The Waterworks-side waterfall cut retains all three source waterfall origins,
the lower deep channel and the higher, separate liquid levels. Its animated
procedural sheet narrows toward the upper fall, and the two rainbow instances
use broad partial-arc ribbons rather than thin complete arcs. Source models
313756, 313759 and 313764 establish separate low boulder, pointed pillar and
rock-wall envelopes; the corresponding native primitive recipes use fitted
root positions and approximate collision cores. Some original rock placements
have pitch or roll that these upright recipes do not reproduce. The flat
standing patch on the lower boulder is a native circulation approximation.
Its faceted procedural skin covers a smaller matching flat support, and the
pointed rock has a closed underside for underwater views. From a staged start
on the supported patch, a native actor can jump through the narrow opening,
swim down the channel, exit onto the dry bank and walk to Waterworks without
another placement. The tested route is about 134 m of accumulated native
motion; it is not an original-game distance. Climbing onto that patch from the
water has not been verified.

The nearby wooden bridge follows the measured 304843 model's long local axis,
about 18.8 source units of deck length and open railings. Its native recipe has
a real walkable deck and individual rail posts; the two in-bounds instances
have been walked both ways, including transitions to both banks. Native actor
tests separately walk from near the
Waterworks objective to the dry bank and back, enter and leave the bank to the
main channel, and dive under the bridge to follow that channel around the
pointed rock toward the fall and return. These are selected physical routes,
not claims of shortest source-game paths. The source water bed and
liquid masks are unchanged; current-client access and exact source collision
are not established by these tests. Reference-only measurements and untextured
source-model review views are retained in
`D:\Battleground Research\Battle for Gilneas\evidence\additions\tideglass-20261120-waterfall`.

The three destroyed House C ruins now use the source model's transformed long
axis in their transported native frames and have exposed broken gables. Their
source roots are retained: the two northeastern roots lie substantially below
the sampled cliff surface, so portions remain buried. The surviving fragments
and collision are procedural approximations, not exact model geometry.
Rain, cold daylight and local lighting are native observer choices guided by
the presentation archive. The camera suppresses airborne rain while its lens is
inside a native water column; rain remains visible above the surface. These are
presentation choices, independent of the swimming simulation.

## 22 November 2026 structure and dressing polish

The small-house low rooms now use 10.4 by 10.1 m (House A) and 10.2 by
12.2 m (House E) footprints, with roughly 4.2 m ground-floor eaves. The former
15 by 18 m rooms and 8 m walls conflated the projecting roof envelope with the
occupied body. Swept hipped roof tiers, narrow upper bodies, recessed dormers,
chimneys and finials approximate the visible 70783 silhouettes. Textureless
material-255 collision helpers, including House A's 128-source-unit height,
are excluded from the visible-height interpretation. These are independently
authored shapes, not a client mesh conversion. Main floors and door bearings
retain their existing surveyed roots; House C keeps its gallery and rear route.

Measured town-fence and rural-fence spans are distinct. Town fencing uses
pointed ironwork; rural fences use timber rails and diagonal bracing. Long
spans are subdivided along their original source chart endpoints, then fitted
to physical native length and locally seated. The eight straight track placements
use eight graded sections each; the two curved placements use five sections
around an authored quarter ellipse. Measured straight-rail length is 11.295457
source units, including its offset root; the rejected generic eight-unit rail
left repeated gaps. Timber sleeper width and the curve's end envelopes have
their own numeric fit. The slope is selected from bounded authored recipes using
the native terrain. `track_fit.json` records the pinned measurements and hashes.

`dressing.cpp` seats loose cargo using the same prepared walk surfaces as actors.
Terrain, house floors, ship decks and supported crate stacks are distinct
carriers. The source XY and inventory IDs are retained. Unsupported elevated
room dressing is omitted by the furnishing author instead of left in the air.
Three source cargo placements that overlap the native bridge's validated lanes
are retained as disabled inventory entries with explicit clearance reasons.
`DressingSupport` records each carrier and vertical adjustment in native metres.

The ship has a deeper curved green hull, upward-swept bow and stern, broad pale
green ribs and brass strakes, a horned bone skull figurehead, an arched transom
gallery, ratlines and large purple square sails with curved bellies and torn
hems. The owner's supplied ship image supersedes the earlier inference that
the untextured sheets called for mostly bare spars. `ship_reference_fit.json`
records that reference and its intended visual features.
Its measured deck levels, hatch, cabin stairs and side boarding opening remain
native circulation adaptations. Precise source hull collision, room partitions
and every decorative contour remain approximations.

Task evidence is under `out/gilneas-polish-20261122`. The `--dressing <output>`
fixture measures cargo contacts and railroad sleeper support against actual
native terrain/structure queries. `--infrastructure` walks all bridge lanes;
`--player` also walks house entries, House C stairs, ship circulation and the
mine loop, then checks the approaches, ship start and swimming routes.

The follow-up room pass is documented by `room_reference_fit.json`, including
hashes of the pinned geometry measurements and the dated Lighthouse cottage
footage at https://www.youtube.com/watch?v=x78pg2sQ6cA (3–73 seconds). Interiors
now have pointed tracery, heavy timber skirting and knee braces, stone floors,
recessed hearths and continuous flues. House C's roof and low room share one
transported placement, with continuous soffits and fascia. Native rendered-mesh
tests probe upward and horizontally through the wall/roof joins and verify
negative controls with a soffit or fascia deliberately omitted. The opaque
membrane evaluator avoids coincident reverse faces that caused roof-lining
depth artifacts; transparent membranes retain both culled orientations.

The mine entrance is the raised **House** group of WMO 313786, with a broad
curled gable roof, plaster/timber storey, open supporting undercroft and a front
stair. Its editable recipe is `author_mine_entrance.py`. The source's dominant
upper floor at Z≈6.5 gives the 4.68 m local upper landing, and the original
31.846-source-unit top bounds its roughly 22.9 m silhouette. Its bearing follows
the source model axes in the physical frame, replacing the old reversed shed.
The lowered native passage still leads into the existing portal loop; that
playable access and the mine's flat chamber floors remain explicit adaptations.
`--mine-entry` walks the raised stair and room and the lower passage in both
directions. Chamber/corridor recipes add faceted bedrock, coal seams, work lights
and timber braces; rail ties bear on the native floor.

Follow-up captures, render-enclosure checks and physical tests are under
`out/gilneas-fidelity-20261122`. Scripted policy decisions and qualification
coverage are described in `docs/BOT_POLICIES.md`; its final refinement evidence
is under `out/gilneas-scripted-ai-refinement-20261122`.

## Queue and native rules

The chosen queue is **Battleground Blitz: eight actors per crew**, with a
four-second interaction, thirty-second contention, one-second discrete awards
of **0 / 2 / 5 / 30** for zero through three fully held bases, and a **1,500**
resource cap. The numeric evidence is the archived September 2026 Midnight
Blitz recording and Blizzard's 2023 Blitz description; the recording's exact
build is unknown. Ordinary 10v10 footage has a separate 1 / 3 / 30 scoring trace
and is not silently mixed into these rules.

An assault immediately suspends the previous owner's income. Completing a
defense during contention restores ownership. Due captures resolve before that
tick's income; each award is clamped at the cap. The focused rule fixture retains
the observed **1448 → 1478 → 1500** trace and final **+22** award. Ownership has
no automatic protected expiry/reset cycle. HUD colors, resource counters,
objective pictograms, contested rings and synthesized cues observe native state.

The ten-second prototype muster, fifteen-minute fallback timer, higher-score
timeout/draw policy, 25-second resurrection waves and pickup cooldown/effect
recipes are native policies where the archive does not establish an exact
same-queue result. Resurrection selects the closest currently held objective
yard, then the faction fallback. Swiftness, Renewal and Fury occupy the three
source cottage trigger districts and use the shared project powerup recipes.
Modern Blitz's other possible powerups are not asserted as implemented.
Classes, combat, riding, swimming, breath, AI commands and capabilities use the
shared simulation owners.
Bots wait during muster. Released gate leaves sit outside the opening, and
authored dock/gangway turns connect the raised ship support to the shore graph.
The mode publishes its flags and the Landing's physical exit landmarks to the
shared controller interface. Tideglass's replaceable Lua policy uses those
landmarks to stagger Landing bots through the hold stair, deck aperture and side
pier before they choose objectives; each movement and channel request uses the
same validated simulation commands as other controllers. The prototype's
two-second spacing per muster rank is an AI traffic adaptation: the initial
delay can reach 14 seconds, with bounded yielding to moving traffic ahead.
A player may move as soon as the normal gate rules permit. Legacy non-script controllers
retain the mode's native tactical sequence.
For route requests, the policy asks the native support query for a clear floor
at the requested destination and, if needed, tries bounded approach-side
alternatives. This avoids asking a walker to route to a jumping contact's
airborne feet; the ordinary route search and movement still decide whether the
chosen destination is reachable. It does not turn the policy into a swimming
route planner.
Enabling an object with new authored route points refreshes the shared native
navigation graph, just as enabling a previously absent walk floor does.

## Original battleground music

The Tideglass pack opens with *Rain in the Bell Ropes* from `content/audio/field-score.json`.
It continues into the three-piece gothic suite in `content/audio/music.json`.
The pack routes all phases of the native `tideglass:reach` map to this program. The full playlist repeats in this order during
the battleground, including deployment and the results screen. Match notices
do not restart the music. The ordinary Music, Master and Mute settings apply;
playback uses the output sample clock, independent of simulation speed.

| Piece | Length | Character |
| --- | --- | --- |
| Rain in the Bell Ropes | 1:12 | D harmonic minor, rain and bell pulse under a reed melody answered by bowed strings |
| Bells over Blackwater | 1:51 | D minor, lilting 6/8; tolling bells, low strings, harp and a reed lament |
| The Iron Procession | 1:44 | G minor, 4/4; measured drum tread, restless plucked strings and an answering violin line |
| Lanterns for the Fallen | 1:49 | E minor, 3/4; sparse organ and cello, a mournful reed theme and a rising string response |

Each piece has a written introduction, contrasting phrases, a reprise and a
quiet ending. The complete rotation is about 6:36. The palette takes its broad
gothic orchestral direction from the requested Gilneas atmosphere; melodies,
harmonies, arrangements and note recipes were authored for this project.
There are no imported recordings, samples or transcribed Warcraft melodies.
Instrument names describe the roles of the native synthetic waveforms, rather
than sampled orchestral instruments. Only the editable JSON score ships.

Regenerate the three-piece suite with `python -B src/modes/tideglass/author_music.py`, or use
`--check` to verify the recipe without writing. Native score preparation
enforces the existing four-minute, 4,096-note and 24-voice limits per piece.
Content edits load on the next launch through the normal playtest workflow.

## Authoring and validation

```powershell
python src/modes/tideglass/author_reference.py --archive 'D:\Battleground Research\Battle for Gilneas'
python src/modes/tideglass/author_furnishings.py
python src/modes/tideglass/author_scenery.py
python src/modes/tideglass/author_provenance.py
& tools/build.ps1 -Target curved_tideglass_tests -NoInstall -Jobs 4
& tools/build.ps1 -Target curved_world -NoInstall -Jobs 4
```

The installed executable accepts `--tideglass-diagnostic --hidden` with isolated
`--user` and `--output` directories. It enters through the title's registered
session, captures deployment, map, native overview, districts, structures,
interiors, crossings, all eight perimeter sectors and resource-state/result
transitions. The test executable accepts `--player`, `--bots`, or
`--survey <output-under-out>` for targeted native checks and measurement exports.
The default runs the full focused fixture. Use the repository build wrapper and
shared writer lock, with at most four compiler jobs.
`--launch` isolates initial bot departure when diagnosing navigation changes.
`--launch-handoff` also returns a possessed hold soldier to AI before departure.
`--infrastructure` walks the bridge lanes and checks both release barriers;
`--approaches` walks the two faction-to-nearest-objective routes and returns.
`--ship-start` walks from the Landing hold to shore and back.
`--water` exercises both coastal transitions, a dive and underwater crossings.
`--waterfall` swims the lower channel and walks its two in-bounds footbridges.
`--waterfall-rock-exit` stages on the boulder and physically jumps and swims
to the Waterworks bank and objective. `CURVED_TIDEGLASS_TRACE_FAILURES` adds
bounded route-failure context during `--bots`.
`CURVED_TIDEGLASS_CAPTURE_FILTER` optionally limits diagnostic output to exact
comma-separated capture names; omitting it captures the complete survey.

Rebuild evidence and the rejected implementation's rollback snapshot are under
`out/tideglass-rebuild-20261118`. The fidelity report distinguishes source
evidence, actual native renders, numerical fit, inferred details and remaining
inaccuracies. Controller hardware, other platforms and human audio listening
need separate evidence.

## Publication review and removal

`provenance.json` is the machine-readable source/runtime removal inventory.
Reference-derived terrain, placements, architecture, props, labels, icons and
audio bindings have stable IDs and reference links with
`copyright_sensitive=true` and `distribution_review_required=true`.
External-reference-only, project-authored-recreation and reusable-project-content
remain separate classes. This inventory assigns no public license.

Configure **CURVED_BUILD_TIDEGLASS=OFF** and install into a fresh directory to
omit its native driver/client/tests, menu pack, documentation and provenance
notice. Overlay installs can retain stale files. The inventory also tracks
guarded registrations in shared files, shared powerup authoring and the generic
per-vertex liquid-face support. Remove only this mode's bindings; preserve other
modes, core content, player profiles, model files and shared caches.
