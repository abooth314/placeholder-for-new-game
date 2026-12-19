# Kilnwater Narrows reconstruction

`kilnwater:narrows` is the optional native reconstruction of **Tarren Mill versus
Southshore**. Its menu title remains **Kilnwater Narrows**, with stable faction
IDs/names Glaziers and Sounders and the six project classes. This does not name
the unnamed game. The rejected six-building, west/east channel layout was retired
in full. Its rollback and hashes are in
`out/kilnwater-rebuild-20261118/rejected-mode.zip` and
`out/kilnwater-rebuild-20261118/retirement-manifest.json`.

The geometry reference is the actual battleground **map 1280, TrollRaid2**, client
build **12.1.5.70783**. The rule baseline is the **post-2017 Brawl**, queue 789,
40 fighters per team, one point per enemy player or NPC kill, target 150 and a
thirty-minute clock. BFA 8.1.5.29683 safe locations supply staging and graveyard
anchors. Old Hillsbrad, the overworld and the 2014 anniversary are comparisons;
none replaces the chosen instance terrain or its Brawl score rules.

The offline archive is `D:/Battleground Research/Tarren Mill vs Southshore`. Original client meshes,
textures, images and recordings remain there as reference only. No WoW app or
launcher is needed or opened. Runtime assets are editable project-authored
primitive recipes and synthesized audio, loaded entirely from the installed
package. The archive is not a CMake, runtime or normal recipe-generation
dependency. This intentional reconstruction remains marked
`copyright_sensitive` and `distribution_review_required`; no public license is
assigned by this work.

## Layout and native geometry

Southshore is the coastal settlement at the south, with its inn, hall, houses,
stable and docks in their measured relative positions. Tarren Mill is north and
east of it, with its southern barn, houses, two-storey inn, chapel and cemetery.
The river is east of the main fight corridor and the measured bridge crosses it.
Hillsbrad farms, western woods, Darrow Hill, Dalaran, Durnholde and northern snow
remain surrounding geography rather than invented central bases.

Source axes are **X north, Y west, Z up**. The native authoring fit is:

```text
linear_west  = 0.55 * (source_Y - 1000)
linear_north = 0.55 * (source_X - 2250)
fit(v) = v                                      when abs(v) <= 350
       = sign(v) * (350 + 180*tanh((abs(v)-350)/180)) otherwise
Fermi X = fit(linear_west), Fermi Y = fit(linear_north)
normal height = 0.55 * source_Z; curvature radius L = 256 m
```

Both towns lie in the uncompressed central fit. The authored source rectangle
is about 3200 by 3200 units; the far backdrop is compressed into the native strip.
Recipes use physical tangent dimensions and transported headings. Native
distances use `Space::dist`. Source-coordinate subtraction and the north-up HUD
projection do not own simulation distance. Ambient geodesics, walking on the
induced terrain and the atlas projection remain distinct.

`survey_terrain.inc` retains a 533 by 533 continuous height survey at two native
chart metres, quantized to centimetres, resampled from original MCNK
centre-triangle controls. The render/navigation lattice remains 267 by 267 at
four chart metres (71,289 nodes), within the 80,000-node authored-grid budget.
Separate source liquid regions and elevations retain sea and river.
Small native foundation planes, approach grading, the inn cellar excavation,
open graves and authored cave cuts adapt that ground to the new recipes. The
regional colors observe 282 simplified road, crop, snow, rock and shore outline
rings (13,133 points), derived from measured terrain-layer coverage. Native
scanline preparation produces a bounded one-metre lookup cache; no original
alpha arrays or texture pixels are installed. Traced dirt-road centre lines
supplement the named road materials where the source uses dirt/grass blends.

The rounded native admission boundary (`inside_reach`, exponent 8, half-size
519 chart metres) is an **authored closure**, not an extracted server boundary.
Terrain continues outside it. Twelve diagnostic rays cover its sectors. The
archive's twelve angular research partitions do not establish original player
access to the edge of the authored rectangle. Exact source water cutoffs,
invisible walls, kill planes and server enforcement remain unresolved.

## Reconstruction coverage and limits

| Retained evidence | Native implementation and remaining approximation |
| --- | --- |
| All 286 WMO placements, 100 source models | All IDs retained. 38 editable architecture families plus two tower helpers. Secondary models share an approximate family silhouette/envelope; this is not 100 individually reproduced meshes. |
| 17 primary placements | Measured town, dock, bridge, tower and grave positions, yaw, envelopes, important floors, portals and stair paths. New timber, plaster, stone, roof and furnishing primitives approximate the source appearance. |
| Southshore inn 9860326 / model 108031 | Recessed entry, long common room, return stair, upper rooms/gallery, broad exterior chimney, crossing roof, three inset rear gabled windows and a genuinely excavated cellar. Main long ridge about 18.05, localized west upturn 19.68 source units; floors: cellar -6.37, main 0.423, upper 7.294. |
| Southshore hall 9861239 / model 108063 | Asymmetric long hall, vestibules, tower-base turn and bell tower. Upper tower rooms are silhouette rather than complete room-by-room reproduction. |
| Houses 9861235/236, 10268969/970 | Raised stone foundations, front stairs, real doorways, room floors and windows; approximate roofs and timber framing. |
| Two-storey houses 9861238 / 10268971 | Measured principal Y ridge and low western wing, thick irregular thatch, separate jettied upper timber walls, battered stonebase, real living-room portal, internal stair and upper rooms. Upper wall/floor bounds enclose the source furnishings rather than leaving them on a false open gallery. Floors -0.50 and 4.26 source-local units. |
| Chapel 10268972 / model 106695 | Low nave roof (eaves 7.48, ridge 15.24), three narrow window bays per nave side with pointed frames, narrow belfry and spire (42.72); floor 1.94. Window material panels do not prove source-server openings. |
| North tower 9871686 / model 106869 | Tapered trunk, pale flared crown, terrace wall near 5.46 and piers near 7.29, stone causeway, shrinking-radius spiral and central final flight. Crown floor 34.31. Overlapping collision-only columns close the upper shell without blocking the spiral. |
| Secondary smithy, lumbermill, greenhouse, longhouse | Smithy gains an attached kiln/flue; lumbermill an open bay/side roof/cupola; greenhouse becomes a damaged open timber frame. Six prison longhouses use their own shorter raised-floor family. Far lumbermill remains outside native admission: support queries are not normal-map traversal evidence. |
| 17,918 source terrain M2 origins | 17,590 static origins use measured plant variants and shared procedural prop recipes; 328 dynamic fish/birds and collision helpers excluded. Thirty-three native clearance omissions leave 17,557 placed scenery props. Three unconsumed base-tree definitions are omitted while their actually used measured variants remain. |
| 6,430 active source attached furnishings | Full quaternion/posed-envelope archive audit; 1,048 geometric fixtures from 17 primary selected sets retained with parent IDs, transforms and bounds. Three source smoke emitters remain explicit exclusions. Beds, racks, cargo, church pews, rugs, paintings, chandeliers, candelabras and cloth rolls have distinct recipes. Secondary attached sets are not all recreated. |
| Original map and historical HUD | New north-up atlas, reference town labels/footprints, blue/red project crests and three gold score/clock rows. Shared native character HUD and classes remain. Original map illustration, faction crests and full rewards UI are not copied. |
| Audio records and footage | Original synthesis evokes forest daytime, coast, horn launch and quiet-separated music. It does not reproduce recordings/orchestration or prove exact original cue timing. |

The native swordsman has radius 0.58 m and standing height 1.9 m. At this fit it
is larger relative to a source doorway than a source character. Door heights are
at least 4.25 source units; selected approaches and flights are lengthened to
roughly 1:2 rise/run, foundation notches widened, and doorway timber posts omitted
where they obstruct an aperture. Stairs retain continuous simulation-owned
inclined supports. Visible treads observe those supports, with recessed solid
understructure. These are explicit native traversal adaptations, not measured
source collision values. Source tilt and some prop size extremes are also
approximated. All selected furnishing envelopes use the full source quaternion,
including inverted items; their independently authored families remain upright
with projected yaw. This does not reproduce every tilted silhouette. See
`survey/runtime-placements.json`, `survey/prop-scale-adaptations.json`,
`survey/fixture-fits.json` and `survey/fixture-pose-adaptations.json`.
Four tipped candelabras use a horizontal procedural family aligned to the
measured projected source-up axis. Flat rugs retain their measured thickness
instead of the generic 0.1 m furnishing-height clamp. Roof-strip collision is
an explicit native shell approximation. Inset roof-window panels retain native
blocking behavior; neither their visuals nor source material names establish
Blizzard server line of sight. Rear upper-wall clearance and the largest far
backdrop compression/height fits remain qualified adaptations.
The cellar timber lining sits below the native soil underside and leaves about
2.7 m of standing headroom; the source-local ceiling height is not reproduced
exactly there. Its measured lower floor and continuous stair path are retained.

## Rules and project choices

The retained archive's `docs/rules.md`, `data/rules.json` and consecutive footage
traces keep the Brawl apart from anniversary target 300 and stale rank-bounty
text. The [2017 official hotfix](https://worldofwarcraft.blizzard.com/en-us/news/20653889)
establishes one-point deaths, target 150, stronger/returning guards and the dock
graveyard. Retained rank descriptions and the 2018 guide support ten honorable
participations per rank and reset to Recruit on death. Temporary ranks 1–14 each
add 1% damage, healing and maximum health through typed native modifiers.

| Behavior | Native rule and evidence boundary |
| --- | --- |
| Credit | Simulation publishes damage/lethality once per life. One enemy fighter or guard death awards one point. Falls, drowning and uncredited administrative deaths award none. |
| Participation | A living fighter that damaged the victim within 12 seconds earns rank credit. The window, life admission and assist policy are native choices. Guard kills confer no rank credit. |
| Result | First team reaching 150 wins; a completed match cannot rescore. Cap takes precedence on the expiry tick. Higher score at timeout wins, equal score draws. Brawl timeout policy is provisional. |
| Staging | A 10-second native countdown disables the physical dome barrier and starts the clock. Source footage supports a dome/countdown, not this exact volume, duration or reset. |
| Resurrection | Native 24-second fighter waves; possession follows the same roster slot to a new body at its team graveyard. Original cadence and protection remain unresolved. |
| Guards | Four per side, shared swordsman/archer abilities, local patrols, 1.42× health, 1.14× damage, 20-second return. The source establishes stronger/returning guards, not these numbers or exact posts. |
| Supplies | Project variant off by default. +40% movement for 10 seconds or 35% health/mana, returning after 55 seconds. No original map-specific pickup cycle established. |
| Navigation | Validated native movement/combat follows a measured town-to-town corridor. Terrain, structures, water, abilities and mounting remain domain-owned. Other modes and model/training state stay independent. |

*The Long Road to the Ferry* opens with 59 seconds of plucked strings and a reed answer, followed by three minutes of field sound. The next piece, *Forest Watch*, has about 54 seconds of phrase and 183 seconds
of quiet at its configured rate. Sound records suggest forest daytime, coast and
quiet gaps; this does not establish identical playback or a listening comparison.
Routine kill-score chimes are disabled.

## Authoring, packaging and removal

`python src/modes/kilnwater/author_recipes.py` regenerates 128 visual recipes and
placement controls from retained numeric `survey/` inputs, preserving unchanged
timestamps. `author_survey.py "D:/Battleground Research/Tarren Mill vs Southshore"` is an explicit
offline research refresh only. `survey/receipt.json` pins its SHA-256 inputs and
transform. `author_provenance.py` regenerates and audits the removal inventory.
The current inventory contains 138 assets, twelve numeric record collections and
five binding groups. Visual definitions are split across six files to respect
the per-file 64-record and 2 MiB content limits.
`survey/detail-controls.json` pins the additional roof/panel measurement source;
`survey/emitter-exclusions.json` records the three non-geometric particle cases.
`author_roof_detail.py` and `author_outbuildings.py` own the editable detail
recipes. Normal recipe generation reads repository controls only.

`provenance.json` gives stable IDs, source/reference relationships, review flags,
dependencies, runtime consumers and replacement/removal notes for visuals,
audio, record collections and binding groups. It lists registrations and generic
infrastructure outside this directory. The optional
`TerrainLayout::surface_color` callback is reusable; excluding this mode removes
its palette binding without changing other maps.

`CURVED_BUILD_KILNWATER=OFF` excludes the native driver, mode test and installed
assets/provenance. Use a fresh install destination to check exclusion: CMake does
not erase stale assets. Preserve unrelated modes, generic classes/capabilities,
player profiles, shared caches and the player's `out/playtest` tree.

## Verification

Use `tools/build.ps1`, one coordinated writer and at most four compiler jobs.
Install under a task-owned output directory and use isolated profiles.
`curved_kilnwater_tests ROOT` checks real walking through entries, rooms, stairs,
cellar, tower, bridge and dock; water, mounting, class selection and scoring.
`--exercise` runs a bounded unassisted 150-second match-clock with 88 actors,
checking engagement and resurrection. `--probe` prints support/collision samples
for diagnosis; it is not a substitute for walking.
`--placement-audit` exports actual constructed anchors, local bases, initial and
released rosters, tactical orders and returns. Independent archive math checks
source ownership, the eight mirror/rotation candidates and local handedness.
Source-facing headings are projected into the transported physical native
frame. Town labels use the muster anchors; all forty returns per team have
dry supported positions, including the Alliance dock wave.
The suite also walks the smithy, Hillsbrad barn, open greenhouse and raised
longhouse. The far lumbermill is checked for support without bypassing native
admission. Two-storey roof-shell rays and the existing tower radial rays check
closure separately from visible roof tessellation.

The installed `curved_world --kilnwater-diagnostic --hidden --no-vsync --user
<isolated-profile> --output <task-evidence>` follows Battlefields, deployment,
staging, live/result and return-to-title controls. It captures town plans,
important exteriors/interiors and all twelve native perimeter rays. Its short
cap and selected casualties are diagnostic fixtures. Use an ordinary bounded
session/profile for unscripted full-roster rendering; the profiler advances a
100-second native warmup before timing so the long approach can reach combat. Set
`SDL_AUDIO_DRIVER=dummy` for agent captures.
`CURVED_KILNWATER_CAPTURE_FILTER` optionally selects comma-separated frame-name
prefixes. Every UI frame still draws so controls retain their normal IDs.
Diagnostic exterior cameras move sideways out of nearby crown envelopes;
vegetation remains in the actual rendered scene.
Far-backdrop views keep the eye inside the terrain patch and use a recorded
narrower FOV. Some source-compressed background objects remain obscured or
buried; these views do not establish their original playability.
The diagnostic also captures fifteen isolated recipe views on a separate flat
native H3 fixture after returning to the title. These inspect four changed
outbuilding families and seven furnishings without changing the match world.
They do not verify the objects' normal-map placement, visibility or admission.

New receipts and compact source/native comparisons belong under
`out/kilnwater-detail-20261118/`. The preceding fidelity pass is retained in
`out/kilnwater-fidelity-20261118/`, and the earlier reconstruction in
`out/kilnwater-rebuild-20261118/`. Old `out/kilnwater-20261117/evidence` describes
the retired layout. Consult the new verification receipt for actual passes,
failures, timings and render coverage. Silent-device synthesis is not physical
listening. Controller hardware and other platforms require separate evidence.
