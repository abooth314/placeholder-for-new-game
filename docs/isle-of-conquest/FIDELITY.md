# Source fidelity review, 2026-11-18

Absolute-scale correction, 2026-11-24: the playable battlefield now converts the
retained .22 authoring basis to .9144 m per source unit, at L4256.11636. The
historical ratio and detail receipts below remain evidence of that earlier
layout; they were not proof of full-size dimensions. See [SCALE-20261124.md](SCALE-20261124.md).

This continuation prioritizes layout, proportions, visible detail and interiors.
The owning source pin is Retail 12.1.5.70783, map 628, UI map 169, queue 30.
The optional research archive is `D:/Battleground Research/Isle of Conquest`; build and runtime inputs
remain in this repository. Original client geometry, textures and recordings are
reference evidence only. Runtime models are editable native procedural recipes.

## Placement, orientation and distance

The keeps must **not** be flipped. Pinned AreaTable 4752 and headquarters model
307449 identify the northern Horde keep; AreaTable 4753 and model 307597 identify
the southern Alliance keep. UiMapAssignment 40413 independently establishes east
to the right and north upward. The actual native faction IDs, keep owners,
commanders, all 80 roster spawns and opening AI home-exit orders agree.

Source X is north, Y is west and Z is up. A uniform scale of .22 maps the plan
to native Fermi parameters E=(-Y-800)*.22 and N=(X-800)*.22 at L=1024 m.
The native distance report measures actual hyperboloid ground geodesics rather
than subtracting those chart parameters. All 378 pairs among 28 independently
checked anchors are within 1% of the scaled source plan; the largest discrepancy
is 0.6856%. The original eight-landmark/28-pair audit remains reproducible.
These are ground-spacing comparisons. Hills, stair flights, doorway clearances
and routed walking distance have their own native geometry and do not establish
original live-server travel times.

The previous Alliance banner was 21.6 native metres from its qualified source
anchor; the Horde graveyard was 28.7 m away. Banner, graveyard, headquarters and
commander anchors now remain distinct. The corrected native report has zero
ground-position mismatches. WorldSafeLocs was unavailable through the pinned
endpoint; banner and graveyard controls retain their historical TrinityCore
source qualification rather than becoming claimed current Blizzard spawns.

## Source-supported corrections

- The goblin bridge uses its measured local X span in native art, source yaw
  20.5 degrees, broad deck near local source Z0 and deep triangulated supports.
  The prior 5 by 27 m proxy had the wrong span axis and envelope.
- Alliance gunship art follows the tapered hull, working deck, aft castle,
  projecting stern platform, prow fins, side equipment and propellers. The real
  cockpit has its own supported floor, door, windows and enclosure. Inscribed
  deck supports and decorative hull membranes remain separately authored.
- Horde gunship art has two laterally separated balloons, outward suspension,
  radial hull fins and pointed envelope ends. The later detail pass corrects
  the aft crew area to the measured lower floor at native Y6.6209, below the
  Y7.55 main deck, with a roof near Y9.25. The former inference that no source
  visibility portals meant an open high bridge was wrong. Nearby furnishings
  and vertical source intersections establish the covered lower area; native
  enclosure remains separate from unobserved live server indoor policy.
- Glaive blades are curved, cupped crescent bands over a narrow wheeled frame.
  Demolisher, Siege Engine and Catapult have distinct chassis, ram, stack and
  launch silhouettes. Existing validated vehicle abilities remain the owners of
  outcomes; no new mechanics were introduced for this pass.
- Silvermyst tree 193479 is a tall narrow conifer. It has its own procedural
  family and source-derived height, separate from the Aspen family. Palm height
  normalization now matches the authoring recipe.
- Nine derricks, six tanks and a broken industrial stack use specific source
  anchors and model envelopes. Huge bomb supplies use the retained historical
  positions; nearby storage racks are explicitly native dressing, not a claim
  about the exact original rack design.
- LiquidType 1 is named Water. The unsupported blanket black oil overlay was
  removed; freshwater and ocean faces use the same native liquid levels and
  beds as the simulation.

## Research and qualification

The archive gained 186 searchable fidelity controls and 24 newly inspected,
timestamped observations across four independently dated videos. Controls retain
model/group IDs, numerical bounds and floor candidates, source IDs, build and
confidence. Untextured model sheets establish shape, not original color.
Recordings with an unresolved build remain labeled accordingly.

Both keeps' commander-room routes, lower rooms, stairs, the Workshop, Refinery
hut, ship holds, prison rooms and covered drain are inspected through actual
native frames and supported-body checks. Small source openings receive explicit
native headroom adaptations for the 1.9 m actor. Furniture and procedural surface
materials remain approximate. The later detail pass extends the background with
18,876 coarse source height controls, retaining the original fine main-island
survey and gameplay boundary. The former rectangular background cutoffs are
resolved; distant vegetation coverage remains qualified separately.

## Further detail pass

`furnishing-survey.json` retains 39 model envelopes and 375 selected source
attachment controls. Independent procedural recipes preserve their uniform .22
scale, individual scales, yaw and plan positions. Source-scale bunk frames,
hammock cloth, shelves/books, chairs, map table, throne, weapon racks, banners,
lamps, fuel cells and barrel stacks replace generic furniture boxes. The large
rug uses a compensating recipe basis and instance scale, preserving its actual
dimensions within native placement limits. Seats have no inferred solid/seat
proxy; this also preserves the historical commander anchor beside the throne.
Unsupported source tilts and unsupported floor placements remain recorded.

The Docks captain's cabin now occupies measured local Z[-10.46,-8.17], behind
the stair space and hold at Z[-6.14,-1.70]. Its door remains centered on the
measured X.629 opening. A raised ceiling, wider doorway and side access ramp
are explicit native full-size-body adaptations. The Refinery now has separate
lower work decks, upper walks, source-positioned cargo and an open eastern
well, replacing the former single filled rectangle and generic large tanks.

The island map raster observes the same native terrain and fixed map projection
as its markers. Extending distant terrain therefore does not shrink the island
or lower its map resolution. Duplicate keep labels are removed. Source layout,
physical geodesic distances, presentation pixels and routed walking lengths
remain separately reported.

Reproduction uses `curved_saltwake_tests` with `--placement-report`,
`--layout-report`, `--detail-report`, and `--export-recipes`. `tools/isle/expand_fidelity.py` is an
optional offline authoring command; `refresh_inventory.py` refreshes source and
removal metadata after recipe changes. The final task receipts live under
`out/saltwake-fidelity-20261118`; the later detail pass uses
`out/saltwake-detail-20261118b`.

## Keep gates and detail continuation, 2026-11-20

The 28 surveyed anchors, .22 scale and north-up faction/objective convention
are unchanged. A current native audit again measures 378 ground-geodesic pairs
within 1% of the scaled source plan; its maximum difference is 0.6856%. This
does not establish exact live-server walking distances or travel times.

The Alliance gate now uses a barred portcullis with timber-framed side piers.
Its breach replaces the complete intact frame with side ruins and removes the
center walkway support, following the broad difference between reference models
306964 and 308313. The Horde gate has a boarded, iron-bound door and a pointed,
spiked frame; its ruined state retains that frame, as in models 318302 and
318304. The native damageable body remains authoritative, and changing state
also replaces the corresponding collision and walkable geometry. The unused
intermediate damaged art remains a visual recipe, not an active health stage.

Alliance lower rooms and headquarters gain timber framing and banners. The
Horde barracks and great hall gain wall straps, rivets and additional torch
light. The Workshop, Refinery hut, Docks hold, Horde ship crew room and prison
interiors gain procedural framing or equipment details. These are interpretations
of retained client geometry and historical footage, not exact texture or
furniture reproductions. Three new
rock facets and exposed conifer branches add scenery detail without changing
source placements, the terrain survey, or their physical colliders.

The seven vehicle/weapon attack definitions now select seven individual
synthetic launch sounds. Glaive, catapult barrel, cannon rocket and Demolisher
shots also use separate procedural visuals. They retain existing native damage,
collision and movement; impact, flight and rolling sounds still use the shared
siege system. The Siege Engine's existing ranged ram proxy remains a projectile,
not a verified contact ram. Model geometry, projectile motion, materials,
terrain dressing, room furnishing and original audio all remain approximations.

Additional timestamped interior and gate stills from already-retained public
footage are indexed in `D:/Battleground Research/Isle of Conquest/docs/FINE-DETAIL-2026-11-20.md`.
Visual review also corrected earlier Docks/Refinery labels that disagreed with
the on-screen area labels; legacy record IDs remain stable for existing links.
The installed JSON recipes are the current art source: the older optional C++
`--export-recipes` authoring path predates this pass and would overwrite these
edits if used as a full replacement.

## Interior circulation and outlying terrain, 2026-11-20

Both Alliance headquarters wall stairs now have landing and upper-floor edges
that a full-radius player can approach, plus enough room to turn at the
switchback. The prison headquarters upper floor no longer hangs into the lower
flight and now overlaps the stair at the upper room. The Horde headquarters and
Docks ship stairs retain their walking geometry and have additional procedural
iron and timber trim. The Docks cabin and hold and the remote prison buildings
also have additional shelves, frames and small furnishings. Their precise
placement and colors are interpretations of the retained reference inventory.

Four longhouses and the prison headquarters keep their surveyed anchors. A
small, smoothly blended native tangent-plane foundation is applied around each
building: the coarse fitted ground had left one entrance significantly below
its steps and had risen through another building's floor. Grass is suppressed
within those interior footprints. These are local accessibility and visual
adaptations, not claims about the original ground mesh. Three other source
placements are restored as non-solid procedural stones; their transforms,
terrain offsets and nearby overlaps are recorded in `SCATTER-ROCKS.md`.

`curved_saltwake_circulation_tests` drives a possessed native actor through the
stairs and selected interiors, checking actual support as well as arrival. It
covers both Alliance switchbacks, the Horde hall, the Docks ship stair and aft
cabin, each side of all four longhouses from the surrounding ground, the prison
headquarters entrance and upper stair, four outlying bridge decks and the length
of the covered drain.
That earlier drain check started inside the corridor; the continuation below
also checks entry from the surface. Local foundation changes do not change the
measured plan coordinates; geodesic and routed walking distances remain
separate quantities.

The ordinary shared 3D camera previously mirrored its horizontal axis even
though fixed survey cameras and the paper map were correctly oriented. Its
view basis, camera-relative strafe, pan, look and picking-ray calculations now
use the same handedness as the survey view. Normal north-facing diagnostics on
both Saltwake and Stormglass place an east probe to the right of a west probe.
The check is mathematical and rendered; physical keyboard, mouse and controller
behavior still needs a player session. A two-sided translucent test panel and
the first-person sword and shield were also inspected in native frames.

## Source comparison continuation, 2026-11-20

The Alliance portcullis and damaged piers gain the flared lower bars, rivets,
stepped bases and surviving upper rails visible in the retained Alliance gate
footage and model-state sheets. The added pieces are presentation only. The
Horde lower hall has pointed metal studs, while the Docks hold/cabin and Workshop
gain small procedural fittings informed by the pinned attachment inventory;
their colors and precise arrangement are interpreted, not extracted textures.

The Horde entrance footage at 34–44 seconds and the pinned 307449 barracks
mesh both show two parallel lower stair approaches joining a landing before a
single central return to the commander hall. The earlier reconstruction had
only one lower approach. At the source's first identified treads, scaled lateral
extents are about -2.37 to -.59 m and .35 to 2.02 m; higher treads narrow to
about 1.34 m. The original landing is farther back and slightly higher than the
existing accessible native route. The added second 1.35 m flight mirrors the
first around the central return, and a widened shared landing preserves the
earlier clearance adaptation. Possessed movement traverses both branches in
both directions; the new branch also has a native routed-movement check.

Both keep courtyards use the established level foundation and source-inspired
procedural stone setts, with grass suppressed only within the existing paving
footprints. This changes appearance, not terrain support, source anchors or
collision. Near the prison drain, the static pinned terrain has a hole at the
shaft but none at the exterior-looking far end; terrain there is higher than
the portal. That does not establish designer intent or live-server rules. A
native body can deliberately jump into the shaft and walk into the corridor;
the normal ledge policy prevents simply walking over this type of hole. The
drain's far end remains buried rather than gaining an unsupported invented exit.

## Quarry and Refinery continuation, 2026-11-20

The southeastern Quarry and northwestern Refinery retain their measured source
anchors. Video evidence shows a dark Quarry waterfront, blue mineral faces and a
flag on the stationary ship, while the Refinery has timber decks, red oil drums
and an open well. The Quarry now uses a locally blended procedural palette,
finer observer tessellation, brighter veins and subtle blue ore lights. The
approximate color boundaries do not claim original texture masks. Its ship has
additional mast and rigging detail; the original mast and transverse pier are
still approximate and the source pier's connection remains unverified.

The Refinery gains visual deck, well-pipe and support detail. A formerly
overlapping floor slab is split around the well, and the hut floor is aligned
with its ramp to remove an early body collision. Full native mode, landscape and
circulation tests passed, including the Quarry deck, Refinery hut round trip and
well support checks. The 28-control placement audit remains within 0.6856% for
all 378 scaled plan-distance comparisons. [Quarry details](QUARRY-DETAIL-20261120.md)
and [Refinery details](REFINERY-DETAIL-20261120.md) retain source qualifications.

## Docks, Quarry and keep continuation, 2026-11-20

The western Docks now uses a branching, source-rooted timber pier complex, a
supported shore connection and a separate ship gangway. The old approximate
ground-vehicle row overlapped that pier and was moved onto the shore. A
source-positioned oil tank remains on the outer landing; the landing was
locally widened to permit access around its native collision. All five Docks
vehicles were boarded and exited in the native mode test. The southeastern
Quarry has a tapered stationary ship, a fitted shore gangway, and two lower
pier wings joined by explicitly interpreted ramps. Its route graph now follows
the clear bow aisle around the flag and rail.

Both keep interiors have additional procedural stone, timber, and iron details,
and the existing smooth stair supports now display individual treads. Thirty-nine
offshore source-positioned iceberg instances and additional Quarry minerals and
island trees restore previously omitted scenery; icebergs and mineral fragments
are presentation-only approximations. The inland Docks terrain uses a locally
finer source-fitted height grid, with existing road, flag and vehicle clearances
protected. [Docks details](DOCKS-MAJOR-20261120.md),
[terrain and gameplay references](DOCKS-TERRAIN-20261120.md),
[Quarry details](QUARRY-MAJOR-20261120.md),
[keep interiors](KEEP-INTERIORS-20261120.md) and
[coastal detail](COAST-MAJOR-20261120.md) retain the qualifications.

The final `landscape`, `isle_of_conquest` and `saltwake_circulation` tests
passed, as did a fresh native diagnostic capture. The placement report measured
29 controls and 406 non-coincident ground-distance pairs, with no anchor
mismatches, correct north-up/faction bindings and a maximum scaled-plan ratio
error of 0.771%. The report itself returned failure because its older native
opening-order assertion was false for all 80 scripted-control fighters. The
shared bot-control integration owns those fighters instead of the previous
native tactical-order path, so the report does not establish their new opening
behavior. Its geometry and faction fields remain useful separate evidence.
