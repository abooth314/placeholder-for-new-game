# Eye of the Storm reconstruction

Stormglass Reach retains its provisional title, `stormglass:reach` session,
team identities and `CURVED_BUILD_STORMGLASS` integration point. Its terrain,
landmark geometry and scenery have been replaced with a reference-guided
reconstruction of **normal map 566, Retail 12.1.5.70783, 15 versus 15**.
The static pin identifies the archive snapshot, not the build of the scoring
recording. Rated map 968, Blitz and Anniversary rules are separate evidence.

## Rejected baseline and replacement

The rejected mode used broad oval north/south shelves, a dogleg flag neck,
invented offset courts, a gabled library, an arcade ruin and a flywheel deck.
Its compact field, low landmarks, bridge forms and sparse random dressing did
not reproduce the source. A source snapshot for review/rollback is retained in
`out/stormglass-rebuild-20261118/retired-source`; the earlier compact native
overview and landmark sheet remain in `out/stormglass-20261117/evidence`.
Those are comparison evidence, not the replacement's geometry template.

The accepted source has a long north/south silhouette, a nearly straight narrow
flag neck, deep side chasms, two separately tilted bridges and four distinct
landmarks. Mage Tower is a flared round human tower with a blue roof and four
corner caps. Draenei Ruins has a broken hooked tower, two separate huts and a
fragment. Blood Elf Tower has a low ring, slender waist and curved split fin.
Fel Reaver is an open machine-wreck field. The individual rock/overhang poses,
rear shelves, graveyards, debris and all eight perimeter sectors matter.

## Source and native coordinates

`D:/Battleground Research/Eye of the Storm/README.md` owns the external archive. Relevant inputs are
the normal pin's `chunks.csv`, `heights.f32.gz`, `placements.csv`, `wmo.json`,
the structure/anchor/route ledgers, original minimap, normal plan view, WMO/M2
model sheets, material previews and qualified footage. The four ordinary
material ruin envelopes exclude the PvP pieces' no-material helper extensions.

Source axes are X north, Y west, Z up in client units. No real-world metric
calibration of those units is asserted. The fit is:

```
native east   = -(source Y - 1569.054688) * 0.65
native north  =  (source X - 2174.782227) * 0.65
native height =  (source Z - 1159.508506) * 0.65
```

These values parameterize a native Fermi chart on the hyperboloid at L=256 m.
Its ground metric is `de² + cosh(e/256)² dn²`. Chart subtraction is not a native
distance. At e=±128 m the northward differential is about 1.128 times the
chart fit; the native structures retain physical, isotropic recipe dimensions.
The resulting local footprint and spacing differences are deliberate curved
geometry adaptations and must accompany visual comparisons.

| Reference point | Native east | Native north | Source normal-height fit |
| --- | ---: | ---: | ---: |
| Central flag terrain | 0.000 | 0.000 | 0.000 |
| Mage delivery reference | -105.414 | 71.304 | 19.813 |
| Draenei delivery reference | 108.352 | 72.656 | 24.441 |
| Fel Reaver delivery reference | -104.406 | -84.826 | 19.793 |
| Blood Elf delivery reference | 114.013 | -81.869 | 22.738 |
| Alliance start safe destination | -17.599 | 226.833 | 57.324 |
| Horde start safe destination | 18.907 | -241.645 | 58.292 |

WMO roots, their visible bodies, delivery references, buff locations and
graveyards remain distinct. Mage's root is near its entry; its round body is
30.494 source units farther back in its local X direction. The bridge roots
are below the decks. Each bridge uses an independent pair of measured deck
stations, with source fits `(2099,1737,1169.5)→(2228,1757.4,1151.5)` and
`(2116,1380,1163.2)→(2241,1397.6,1179.0)`.

## Editable authoring and runtime independence

`tools/stormglass/author_reference.py --archive "D:/Battleground Research/Eye of the Storm"` explicitly
regenerates numeric authoring controls. It never runs during a build or game.
`terrain_survey.inc` retains 106,453 outer/center height controls at the source
cell spacing, quantized to 0.01 native metres. The native evaluator retains
each four-triangle fan, including its center sample. `route_survey.inc` records
the eight inspection transects as research evidence. The follow-on
`road_survey.inc` supplies23 interpreted painted-road centerlines; native
navigation still validates every actual route. See `FIDELITY.md` for the
independent model-axis audit and subsequent detail passes.

`reference_placements.inc` records 1,102 visible/effect poses, including two
start-overhang poses represented by the supported rocks instead of separately
drawn proxies. Four small normal
collision helpers stay in the excluded ledger. `prop_profiles.inc` contains
scalar source envelopes for procedural families. Source envelope centers pass
through the full source rotation before the native chart fit. Recipe yaw is
converted to a native tangent bearing. Per-family normalization keeps instance
scales at or below four. Non-colliding floating rocks use five-degree pitch/roll
recipe variants. Other original irregular surfaces/tilt, particle systems and
attachment selection remain approximate.
WMO roots and bearings are fitted separately; their native recipes stand in
local tangent frames. The source WMO pitch/roll is not reproduced as complete
tilted structure topology.

`landmarks.cpp`, `reference_props.cpp`, `field_props.cpp` and
`recipe_builder.hpp` are project-authored primitive recipes. Their solids,
floors, stairs, glazing, room enclosures and routes share their physical frames.
`content/powerups.json` copies the reusable project boot, orb and fist recipes
into this independent pack. No source model vertices, faces, UVs, raster art,
texture payloads or recorded sound are included in runtime construction.
The research drive is not a build or installed-runtime dependency.

## Explicit adaptations and evidence limits

- The source ADT descends in long skirts. A presentation seam at source Z=1120
  closes the native top and procedural underside. It is not a measured live
  boundary. Rock and overhang models extend beyond it at their measured poses.
- The native map has no ordinary playable water. The archive's distant ocean
  at Z=0 does not justify a lake under the islands.
- The two elevated start destinations retain their fitted height. Archived
  gameplay shows a rounded purple preparation bubble on bare rock and players
  dropping to the field after release. The earlier invented paved stages,
  ramps and terrain seats are replaced by a procedural rock skin and native
  footing at each fitted start. Players use ordinary falling and jumping;
  bot takeoffs use the native jump command. The rock shape and compact support
  are authored approximations, not imported source geometry or a claim of
  exact source collision. The dimensions and offset of the two surveyed
  overhangs inform the supported replacements. Their separate visual-only
  proxies are suppressed at runtime so their flat caps cannot obscure players;
  the original placement records remain in the reference ledger.
  A small blended landing grade uses the nearby sampled height plus 2.5 m as
  its central anchor, tapering into the original terrain. This compensates for
  steep survey steps that produce contact without walkable footing in the
  native simulation; it is an access adaptation rather than surveyed source
  collision. Ordinary native fall damage still applies. A
  [historical battleground guide](https://www.engadget.com/2012-06-19-basic-battleground-guides-eye-of-the-storm.html)
  describes substantial damage from a direct jump, but does not establish this
  prototype's numerical damage values.
  The [2011 remote-camera recording](https://www.youtube.com/watch?v=5xzgN3npo4o&t=22)
  shows the rounded dome and rock, while the
  [Anniversary-labeled recording](https://www.youtube.com/watch?v=2P_HZyX-acM&t=6)
  shows a group leaving the rock and reaching the terrain. Recording labels do
  not independently establish the exact source build, collision or damage rule.
- Mage's lower room, intermediate wood walk and furnished upper library are
  reconstructed. Historical recordings show furniture-assisted upper access;
  current ordinary Retail access is unverified. The native three-flight stair
  route is an explicit convenience adaptation. Exterior roof access is not
  asserted. There is no invented outdoor library balcony.
- Blood Elf's upper fin and Draenei's high broken shell are scenery, with no
  invented playable upper room. The open bases and two huts have native floors
  and approaches. No source evidence establishes an underground route here;
  the bridge underside and rock ring are observation subjects, not safe paths.
  The Blood Elf ground-room inlay and relief are editable visual interpretation,
  not measured original interior decoration; they add no new support or solid.
- Small terrain caps beneath the three tower floors and two hut floors prevent
  survey relief intersecting the native paving. Their front steps have local
  approach seats. The independent bridge aprons meet the native deck planes,
  and short hidden solid treads bound each continuous native support plane.
  The Saffron capture/delivery point is placed beside its supported front tread,
  within 6 m of the source delivery reference: the direct terrain sample lies
  on an isolated facet that the native navigation graph cannot approach. The
  Shattercourt point is shifted 1 m along the terrain for the same reason;
  Copperwake's point is shifted 1 m to clear procedural wreckage.
  These local adjustments do not replace the survey.
- The four buff locations follow the 2023 spawn references. Their initial
  native kinds and cooldowns remain editable choices; current server selection
  is not proven. A conservative procedural collider may require a small
  supported clearance offset. `Battlefield::supply_adjustments` records it.
- The kill threshold at native height -125, respawn selection, timers/radii and
  simultaneous-score draw policy are prototype rules, not measured Blizzard
  enforcement. Normal observed income 2/3/4 per two seconds, three-base flag
  award 100 and the 1500 clamp retain their specific footage evidence. The
  other income/delivery entries retain qualified historical candidates.

## Comparison, validation and removal

The diagnostic uses the ordinary battlefield driver and renderer. It captures
deployment, team/class selection, countdown, north-up atlas, overview, all four
landmarks from two sides, room levels, both huts, both bridges above/below,
starts, flag neck, graveyards, eight rim sectors, flag channel/carrier and a
native score-cap result with Return to title. Source/render comparisons and
test receipts belong under `out/stormglass-rebuild-20261118`.
An elapsed test or feature count alone does not establish visual resemblance.

`provenance.json` inventories layout, scalar survey, recipe, placement, label,
UI/icon, sound and shared bindings, with replacement/removal paths and review
flags. `CURVED_BUILD_STORMGLASS=OFF` removes the mode, its test and pack in a
fresh install. Overlay installs can preserve old files. The game's overall
name stays provisional. Local changes remain unstaged and uncommitted.

`tools/stormglass/audit_reference.py` checks every numeric control/pose against
the read-only archive and compares source scalar envelopes with the actual
evaluated native meshes. The `fidelity.json` and `fidelity.csv` receipts retain
the dimensional differences and their qualifications. Native approach steps
extend some envelopes, and each bridge includes its native metric fit and pitch.
These bounds do not claim original topology or identical source collision.

The reusable `collision_only` recipe option keeps native solid/support parts
out of the rendered mesh. Curved skins and fractured lofts remain editable
project-authored triangles. Their conservative collider approximation is checked
with full-size native characters; no original collision mesh is imported.

## Historical local verification, 2026-11-18

The then-current native check covered the former start ramps, deck jumping,
both bridges in both directions and blocked rails, the full Mage route and
return, all three tower approaches, both hut entries/exits, indoor/mount
enclosures and the open void lifecycle. The rules checks cover control,
scoring/clamping, flag interruptions/drop/return/delivery, graveyards and the
three pickup kinds at four sites.

The bounded 450-point bot match ended 450–386 at tick 8790 (293 simulated
seconds): 15/15 departures, visits to every objective and both teams at the
flag, three takes/deliveries, five captures and 17 respawns. It recorded 25
rejected route attempts; this is not a zero-failure navigation or balance claim.
The source default remains 1500. The separate rendered result fixture uses a
two-point target to exercise completion and Return to title quickly.

The recipe check evaluates 71 mode meshes (173,820 vertices total), preserves
native contact/support for collision-only parts and enforces mesh/part budgets.
The renderer diagnostic exits successfully with 51 mode views and two hub
views, using the dummy audio driver. A fresh mode-disabled install excludes
its pack/docs/notices and rejects its session while opening the title normally.

Receipts, source/native comparison sheets and the remaining fidelity limits
are under `out/stormglass-rebuild-20261118`. This Windows validation uses an
isolated compatible cache with the four concurrently rebuilt modes disabled;
it is not a fresh full-suite check of all modes together. Physical controller
operation, human audio listening and other platforms remain unverified.
