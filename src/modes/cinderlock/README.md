# Cinderlock Works — Silvershard Mines reconstruction

Open **Battlefields → Cinderlock Works**, select a class and join Verdigris
Union or Ochre Foundry. Watch starts both native ten-soldier teams. The mode's
names and `cinderlock:works` session identity remain provisional. The scene is
an intentional reconstruction of **Silvershard Mines**, pinned to the archived
Retail **12.1.5.70961** cavern and **normal 10v10** rules evidence.

The rejected original compact mine is retired. Its condenser, press, kiln,
invented adit and rectangular perimeter do not define the rebuilt map. A hashed
source snapshot and retirement manifest are retained under
`out/cinderlock-rebuild-20261118/retired-mode` for review and rollback.

Three carts leave the octagonal shaft's teal grate apron. The northern points
select Troll or Crystal depot. The eastern points select Lava or Crystal depot.
The southern cart follows its unswitched rising route to Waterfall depot. Both
long routes share one physical Crystal depot. Cart ownership, switching,
delivery, resources, death, resurrection and pickups belong to the native
match simulation; presentation observes those outcomes.

**E** operates nearby points through the shared Activate binding. **Tab** opens
the survey map; **F2** shows results; **Esc** opens the session menu. The ordinary
shared class abilities, mounts, swimming, breath, combat, AI and character HUD
remain available. The lower-right map shows carts, switches, pickups and both
starts. Paired resource bars and three cart indicators sit at the top center.

## Source registration

`survey.json` records the selected source, original numeric controls, input
hashes and limitations. `author_survey.py` emits portable numeric controls in
`survey.inc`. No original model vertices, topology, texture pixels or recordings
are imported into a runtime recipe.

The source axes are X north, Y west and Z up. The registration is:

```text
east          = (195.439240 - source Y) * 0.9144
chart v       = (747.776062 - source X) * 0.9144
source north  = -chart v
normal height = (source Z - 319.543980) * 0.9144
curvature radius L = 1024 metres, K = -1/L²
```

The 0.9144 m conversion treats source world units nominally as yards. The
origin is the archive's central NPC anchor and cart-floor datum, not a claim
of a precisely surveyed shaft centerline. A Fermi registration preserves
authoring coordinates and normal-height relationships. It is not an isometry:
the ground metric is `de² + cosh²(e/L) dn²`. Native walking and cart curves
measure physical lengths on lifted hyperboloid points. Chart differences,
reference control polylines, ambient geodesics and supported surface routes
are reported separately.

The four depot trigger centers are reference anchors. The original extracted
WMO is a cavern, not outdoor ADT terrain. Its floor and roof samples must be
selected at the correct storey; the highest vertical ray hit is not a floor.
The regular control field samples upward rendered and collision surfaces near
qualified route/site elevations at four-source-unit intervals, suppresses tiny
treads, and adds explicit continuous route grades and local interaction pads.
Rendered floor faces can lack the extractor's collision flag; omitting them
would lose whole visible chamber shelves. Rock-material downward faces supply
the ceiling controls. The mineral presentation hint keeps meadow pigments out
of the cavern without changing support or navigation.

The water masks retain their source elevations and qualified cell footprints.
Cells extending beyond every measured floor and rock-ceiling footprint are
excluded from native water admission. Sampled dry shelves keep their heights.
Deep-water
beds without a sampled bottom use an explicitly inferred depth. Magma masks
can extend under a dry shelf; the high depot apron stays dry. The water-side
crossings have separate physical deck supports above water. The four start
approaches have lower native paving through covered excavations, real rock
above their cavities, and surface cuts at their mouths. Upper scenic rails
are observer scenery; they are not established reference player routes.

## Editable scene

`author_scenery.py` writes `content/visuals.json`, `content/details.json`,
`content/rock_*.json`, `detail_placements.inc`, `rock_placements.inc` and
`placement-ledger.json`. The recipes construct the
shaft cage and tall frame, grates, rails and spoked ore cars, rounded twin-pipe
depots, lit points, cavern slabs, crystals, troll facades/stairs, bridges,
waterfall sheets, lava and small props from project-authored primitives.

All 527 static prop origins have stable source-linked replacement records;
18 separately qualified public-recreation chair placements furnish the starts.
The owning SQL distinguishes 18 chairs
from four pickups and four depots. Those eight objective objects use the native
match bindings instead of extra furniture.
Repeated lamps, light strings, road supports, pipes, cans, food, tables, beds,
shelves, clothes, pictures, fans, awnings, parasols, litter, moss, ruins and
small ornaments receive procedural family replacements. Family fitting uses
measured bounds and horizontal bearings. Arbitrary original pitch/roll,
skeletal deformation, animated prop poses and exact carved detail remain
qualified approximations. Integral WMO landmarks and crystals have a separate
placement pass; they are not counted as attached props.
The lower central rock extension follows twenty-four radial measurements at each
of nineteen source height bands, measured from actual material-1 rock
triangle-plane intersections. Its native silhouette uses a closed procedural
loft with shared native corner points, including a lower cap. This preserves
its surveyed vertical organization without copying the original mesh or asserting
an accessible underworld route. Eighteen separately fitted material-7 timber
assemblies project out of the rock; the older thirty-six material-5 shaft
bracket fits remain separate.

`content/audio` contains synthesized machinery, water, lava, rail, point,
delivery, ownership and result cues. The two powerup shapes share the project's
editable authoring recipe with Coppermere and Gulch, with independent copies
inside this pack. No other battleground pack is a runtime dependency.

The game builds and runs without Python or the research drive. Optional
authoring refreshes are:

```powershell
python src/modes/cinderlock/author_scenery.py
python src/modes/cinderlock/author_provenance.py
python src/modes/cinderlock/author_start_drops.py
python src/modes/cinderlock/author_bridge_water_beds.py
python src/modes/cinderlock/audit_authoring.py
# Analysis Python with NumPy is needed only to refresh the numeric survey:
python src/modes/cinderlock/author_survey.py --archive 'D:\Battleground Research\Silvershard Mines'
```

World of Warcraft and its launcher must remain closed during this work.

## Rules and qualifications

| Area | Native behavior | Evidence and remaining uncertainty |
| --- | --- | --- |
| Teams/topology | Ten slots per side, three carts, two switches, five routings, four depots | Current normal footage, client anchors and pinned public recreation paths. Waypoints are not claimed as Blizzard server splines. |
| Score | 1,500 wins; one resource per owned cart every two seconds; 150 per owned delivery; final award is clipped at cap | Direct current score traces. MoP's 1,600 cap is a different source edition. |
| Control | Living, visible, grounded/wading roster actors within 9.8 native metres and 2.2 m height; equal counts retain pressure; fixed majority rates and a local death swing | Timing/range/eligibility remain provisional native choices where current server evidence is absent. Mounted actors qualify; swimming/stealthed actors do not. |
| Points | Either team can channel at 2.9 m; 2.5 s cast; damage, movement and incapacity interrupt; 8 s success cooldown | Current exact cast/cooldown and same-tick decisions remain unverified. A completed throw precedes branch latching that tick. |
| Routes | North-west 181 s; north-east 234 s; east-south 97 s; east-north 153 s; south 129 s | Qualified guide/recreation estimates. The later lava UI-event interval is about 97.25–98 s. Physical spawn/arrival latency is not calibrated. Native approach speed is 2.1 m/s and branch speed blends over two seconds. |
| Opening | 10 s preparation, opening offsets 0/5/2 s; replacement 8 s after delivery | Provisional. Source preparation and delayed eastern opening behavior are not fully calibrated. |
| Supply | Two Berserking and two Restoration pickups at current client anchor roles; native modifiers, contact, cooldown and refill | Functional native implementations. Trigger center versus precise source feet height and current durations/refill remain qualified. |
| Death | Automatic return after 38 ticks, following the brief corpse camera hold; replacement bodies in 24 s global waves at the team's raised start | One graveyard per source faction is established; exact wave and enemy room-access rules remain provisional. |
| Hazards | Measured lava footprint, 12% max health every 0.5 s on contact; underfloor/exterior recovery through death and a wave | Native safety and damage policy, not verified current-server timing/OOB enforcement. |
| Finish | Batch tick awards; simultaneous quota is a draw; New Match resets native world/roster epoch | Tie and hidden-timeout behavior remain provisional. No arbitrary match timeout is applied. |

## Validation and removal

Use `tools/build.ps1`, the `cinderlock` CTest and the bounded
`--cinderlock-diagnostic` with task-local `--user` and `--output`. It enters
through the real Battlefields buttons and captures the actual native renderer.
Set `CURVED_CINDERLOCK_VIEW_ONLY=1` only for a short paused reference-view pass.
Omit it for the bounded bot/match exercise. Agent audio uses SDL's dummy device;
buffer capture is separate from human listening or controller verification.

The task's baseline, source-height comparison, camera receipts, native tests,
renderer comparisons and coverage/fidelity report live under
`out/cinderlock-rebuild-20261118`. Passing rules or feature counts alone do not
establish visual fidelity; compare the source/render pairs and remaining gaps.
`audit_authoring.py --archive 'D:\Battleground Research\Silvershard Mines' --output <receipt.json>`
also checks the hashes of the pinned measurement inputs; without `--archive`
the inventory and package checks remain portable.

`provenance.json` inventories every recipe, numeric layout group, static
placement, UI binding and sound, including loose shared authoring dependencies,
source IDs, consumers and replacement/removal paths. Reference-sensitive
content has `copyright_sensitive=true` and `distribution_review_required=true`.
These are owner-requested publication-review flags. No public source-code
license or rights clearance is assigned here.

Configure **`-DCURVED_BUILD_CINDERLOCK=OFF`** and install to a fresh runtime to
exclude the native domain/client/test links, pack, entry and notices. Overlaying
an old runtime can retain stale assets. Removing `assets/cinderlock` from an
enabled installation hides its menu entry. Use the provenance inventory for
complete source removal and retain shared services and other mode registrations.


## Measured fidelity continuation, 2026-11-18

The three-part audit retained the faction starts, neutral depot order and route
bindings. Source X points north and decreasing Y points east. Mirrored/rotated
alternatives miss the measured sites by hundreds of metres. Successful safe
coordinates/facings are BFA 8.1.5.29683 rows; current Retail safe-table fetches
failed. Current geometry, AreaTrigger sites and later footage corroborate the
arrangement. Deployment facing is independent from each room's gate axis.
Every fitted source bearing is projected into its native local tangent frame.

L=1024 m reduces all-landmark ambient distance deviation from 4.22% mean /
34.86% maximum at L=256 m to 0.274% / 2.23%. The native hyperboloid remains
authoritative; cart curves, terrain routes and chart spans are distinct. The
atlas uses current UiMapAssignment 42359 and companion rows; this UI rectangle
does not limit the northern structural/water extension.

`fidelity.json` and `author_fidelity.py` contain numeric bounds and regular
samples. They emit `fidelity_placements.inc`, `fidelity_bridges.inc`, `fidelity_ore.inc` and the
source-linked `fidelity-ledger.json`: 417 grate cells, 79 ore-ground patches,
150 integral crystal fits, 18 closed lower panels with upper wall continuations,
71 small masonry fragments, 25 patterned-floor cells and 36 underfloor timbers.
Three large masonry envelopes do not become chamber-filling boxes. A qualified
broad-stair fit supplies its rise and direction. The two water decks use
independently measured axes, widths and rises: approximately 43.01 / 58.45 m
source-scaled horizontal spans and 7.49 / 8.21 m widths. Native ambient lengths
and possessed walking have separate test receipts.

The shaft outer lower collar follows its approximately 34.1 m envelope; the
narrower upright frame follows separate material/height sections. Start grates
use measured footprints instead of 22.8 m squares. The optional native ground
rim leaves genuine voids between cavern wings. Roof normals, closed rock skins,
ceiling joins, material contrast and deck transitions received rendered passes.
Recipe silhouettes, carved detail, lighting and high-frequency geology remain
procedural approximations.

The external archive expansion adds three recordings, 41 reviewed frames and
434 numeric measurement records. Exact build/queue limits remain per source;
Blitz footage contributes geography only. Stable reference IDs and replaceable
source-sensitive groups remain in the reference/removal inventory. No original
model, texture, recording or topology enters the pack; runtime never reads D:.

The full XYZ audit found that the earlier positive chart-v registration reversed
3D chirality even though the two-dimensional site/atlas check matched. Source
north now points toward negative native chart-v. The source XYZ to native
spatial east/up/chart-v determinant is positive, +0.9144^3. The signed chart
XY determinant is negative; it must not be mistaken for the 3D result.

The atlas, numeric surveys, liquids, instance headings, physical structures,
spawn facings and north-up observer camera use this same registration. Source
and native figures retain the original source image handedness. The diagnostic
camera uses the ordinary native camera handedness, verifies a determinant of
-1 for its right/up/forward frame, and verifies that source-right projects
right. It uses the reference viewer's exact preset parameters and 60-degree
lens. The shared interactive camera/input owner is unchanged. Curvature,
lighting and object-based cutaway clipping remain qualified differences.

Measured material-12 cells drive the native regional purple ore-ground palette.
The separate white mineral fragments remain procedural geometry; the color
callback changes presentation only and introduces no floating floor supports.

## Additional detail continuation, 2026-11-18

The corrected full XYZ registration, source faction/site identities, route
bindings, L=1024 m and historical BFA-facing qualification are retained.
`detail.json` pins the additional numeric research controls and their original
input hashes. `author_detail.py` generates five independently fitted masonry
plane recipes, narrow carved piers, upper coping, hanging-crystal variants and
external rock-anchor timbers. The two lower side-wall bands use visible source
continuity between measured faces; the front rail entrance remains open.
These wall bands do not establish rear rooms or current server admission.

`detail_floor.inc` supplies regular material-0 Troll floor samples. Interpolation
requires all four surrounding samples and does not extend into unmeasured voids.
The patterned upper tiles retain their measured elevations and native supports;
the broad stair and supported landing turn have separate possessed-movement
checks. Carved motifs are independently authored stepped relief and remain a
fine-detail approximation. Small-prop rotation-axis evidence was reviewed;
the measured upright families retain their poses.

The lower rock control fit improves on 1,008 independent height/azimuth checks:
mean absolute nominal discrepancy 4.30 to 1.83 m, p95 16.51 to 6.20 m. These are
scaled source-chart loft-control discrepancies, not native ambient distances,
render pixel errors, or collision proof. Far-side local error still reaches
15.15 nominal metres. Lava now uses predominantly dark crust and connected
procedural fissures; the invented large vertical red effect panel is removed.
Roof seams, exact geology, crack scale, carved anatomy and lighting remain
qualified approximations.

The owning archive adds 53 measurement/validation records and 13 reviewed
reference images using the already retained Retail 12.1.5.70961 pin. No additional
external recording/download or different queue is introduced. Native renders,
test receipts, input/runtime freezes, before/after comparisons and retention
details are under `out/cinderlock-detail-20261118`.

## Terrain and flora continuation, 2026-11-18

`terrain.json`, `author_terrain.py` and `terrain_survey.cpp` replace the repeated
visible wall/vault blocks with regular native directional depth fields for the
natural rock, roof, floor, ore and lava regions. The final recipe has 15,126
charts, 1,742,023 stored surface samples and 207 sparse primary-floor tiles with
110,263 qualified one-source-unit height samples. The original collider backing
is retained without its old visible skins. Native physical route, start, bridge,
switch, central and covered-passage guards remain authoritative. A visible primary
floor sample follows that same native field, rather than drawing an independent
walkable-looking surface at a conflicting height.

The regular lattice and cell patterns are independently authored. Continuous
directional sheets, overlapping depth bands and bounded border overlap avoid
renumbering deeper layers or tearing the enclosing rock into isolated strips.
Adaptive half-step charts address reviewed ambiguous regions. Source vertices,
triangle indices, UV maps and image pixels are absent from these controls and
the runtime. Builds and the native game never read the external research archive.

At 251,916 non-lattice source comparisons, 251,914 have covering charts. The
covered source-axis depth differences average 0.0222 nominal metres, with p95
0.1281 m and maximum 0.4999 m. Outliers informed adaptive authoring, so this is a
sampled fit check, not a statistical holdout or complete surface proof. It is
also separate from ambient native distance, screenshot error and the protected
physical walking floor. In the first independent native-floor receipt, 881
qualified source-ground rays give median 0.0021 m and p95 2.0505 m. Multi-level
selection and guarded/covered terrain retain larger local differences, up to
24.1858 m; these are an explicit remaining physical-floor qualification.

The retained static flora inventory contains nine `mz_spanishmoss01` and seven
`mz_spanishmoss03` placements in waterfall3. The two procedural recipes use
measured height/width envelopes, dense upper drapes, irregular lower ribbons,
and the generic analytic `filaments` finish. Their canonical 16 m height removes
the previous 11.4 m total-height clamp; native placement envelopes now reach
about 43.4 m. No meadow plants are inferred from this source pin. The private
reference viewer can render the original static moss skins and alpha texture;
those original resources remain outside every native pack.

The corrected 3D registration, L=1024 m, source identities, routes and historical
BFA-facing qualification are retained. Diagnostic source cameras include three
flora views and native-height terrain cutaways. Fine source geology, exact moss
alpha silhouettes/animation, integral timber detail, lighting and curvature
remain qualified visual differences. Evidence, full-map comparisons, native
receipts and output retention are under `out/cinderlock-terrain-flora-20261118`.

## Starting drops and liquid-depth continuation, 2026-11-20

Independent source vertical rays through all four gates show the upper shelf
at approximately source Z 328–329 and lower corridor ground near Z 319–321.
`start_drops.json` records the portable lower-passage controls; the original
triangles remain in the research archive. The lip location between ray samples
is an interpolation, and the retained opening footage does not establish every
current-server collision detail. Both start rooms use separate upper lip and
lower gallery supports. Moving off the lip or jumping enters normal native
flight and landing, including after a resurrection wave. Native squad orders
target the lip and use the world's validated jump command. Script-controlled
pilots instead observe their own supported ledge and run-up point and choose
their own commands. A 65-second probe saw nine and five bots leave the two
rooms, respectively; some still hesitate or become unsupported at the lip.
After exiting, the current shared Lua policy can fail on an unseen switch whose
state is intentionally concealed, so a complete bot match is not yet verified.
The starting barriers use rough timber rather than an opaque metal shutter; their full
preparation collision and match-owned open/close state remain independent from
the visible gaps.

The two opposite-facing cuts of a covered through-passage retain their roof
lining without painting an end wall through the air inside. The mode also
suppresses rendered survey-grid triangles crossing the lower passages' air band;
editable mineral panels approximate the enclosed side walls and far-end roof.
The upper shelf and drop lane remain separate. The panels and clipped edges are
an approximation of the source rock, and some surrounding seams remain rough.

At the water-side crossings, `bridge_water_beds.json` records 148 source
geometric bed samples around the two bridges. Interpolation fills the deep
water beneath the decks and fades where samples end; the bed returns to the
bank at each deck end so the track approaches remain supported. At sampled
northern sites the source water surface is near Z 335.06 and the rock bed near
Z 314; samples in the southwest waterfall recess are less than a metre deep.
These are local measurements, not a claim that either basin is uniformly deep.
The northern and southern water groups have distinct native region identities.
Where no source floor is resolved, the existing bounded bed estimate remains
qualified.

The source lava mask is SlowMagma at approximately Z 290.112, with sampled
submerged geometric floors. Those observations and general WoW-like liquid
behavior do not prove that this particular live battleground pool can be swum.
The native mode therefore retains its existing damaging magma hazard; it does
not assign unverified swimming, breath or fall-cancellation rules to lava.
