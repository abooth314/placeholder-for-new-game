# Isle of Conquest construction and evidence

The 2026-11-24 absolute-scale correction supersedes the playable .22 scale below.
The source survey keeps that compressed authoring basis; the battlefield applies
a uniform 4.15636 metric similarity to terrain, structures, scenery and water,
using .9144 m per source unit at L4256.11636. The old ratio audits checked layout
proportions and did not establish absolute size relative to a person. See
[the scale and Workshop report](SCALE-20261124.md) for measurements and checks.

The requested target is a recognizable survey-guided reconstruction of Isle of
Conquest in the native prototype. The internal module and pack remain `saltwake`
to preserve handoff IDs; the player-facing title is Saltwake Strait. The previous
original Saltwake layout is being replaced, rather than treated as completed map
fidelity evidence.

## Source baseline and coordinates

Baseline: Retail 12.1.5.70783, source `src.client-retail-70783`. The archive reports
matching terrain, placements and examined base WMO geometry in 70961. Wrath
3.4.3.54261 and Mists 5.5.4.70960 remain comparisons, not silent replacement inputs.

Source X is north, Y is west and Z is up. The construction parameters map to
Fermi east `(-Y-800)*0.22`, north `(X-800)*0.22` and normal height `Z*0.22`, at
hyperbolic curvature radius 1024 m. Fermi subtraction is not a native distance.
`survey.json` retains 15,651 editable elevation stations on a 20-source-unit
grid; the mesh evaluator builds its own triangles and native routes. Native
foundation planes and authored road/structure clearances are separate adaptations.

The second layout pass checks all 28 native ground-geodesic distances between
the two headquarters, five banners and Lighthouse against the uniformly scaled
source plan. The maximum relative discrepancy is 0.5063%, below the 1% bound.
The former 256 m curvature radius produced up to 8.20% error; the shallower
curvature preserves landmark distance ratios while retaining native geometry.
This measures landmark spacing, not walking distances over hills or through doors.
`layout_report.hpp` and the `--layout-report` validation command reproduce it.
The continuation expands this to 28 source controls and 378 pairs, including
separate banners, graves, commanders, supplies and coastal landmarks. Every pair
remains within 1%; the maximum relative discrepancy is 0.6856%. See
[the fidelity review](FIDELITY.md) and `placement_report.hpp`.

## Detailed structure pass

The keep assembly uses 40 source WMO placements and separate native templates.
The southern courtyard footprint is approximately 31 by 41 m; the northern
footprint is approximately 39 by 46 m. Source axes are converted consistently:
local native X = -source Y × 0.22, Y = source Z × 0.22, Z = source X × 0.22,
with native heading π minus the source ADT yaw. The headquarters have different
plans: an open courtyard, lower rooms and raised war room in the south; two
lower barracks and a high circular upper hall with a spiked crown in the north.
Floors, stairs, door gaps, enclosures and furnishings are procedural native parts.

The Workshop follows its measured split floors and industrial funnel/exhaust
silhouette. The Hangar is an open arched shelter over surveyed terrain rather
than an invented high platform. The Refinery has its short above-deck machinery,
deep foundations and separate control hut. Four timber channel bridges, a radio
tower, four prison longhouses, the prison headquarters, two pits and a drain
retain their own source anchors and dimensions. Pits and the drain use native
terrain excavations; the drain has a covered passage. The Lighthouse reaches
the measured 26.15 m above its source origin.

Some source doorways, ship holds and lower rooms become smaller than the native
1.9 m actor at this uniform scale. Those receive limited doorway/headroom
adaptations. Exterior footprints, landmark spacing and the separate source
floor planes remain the fitting constraints. This is a procedural reconstruction,
not an exact mesh/collision clone. Furniture arrangements and inaccessible
visibility-only groups remain approximate; static source portals do not prove
current live-server traversal.

Scenery classification uses model filenames rather than broad substrings that
mistook fires and first-aid crates for fir trees. Tree, palm, shrub and boulder
heights are derived from source model bounds and placement scales. Particle-only
fire helpers remain recorded but are omitted until their visibility is known.

Main reference identities: Alliance HQ 307597/placement 4157361; Horde HQ
307449/4304100; Workshop 116785/4307346; Docks 306811/4307060; Hangar
307391/4307358; Refinery 107091/4306533; Quarry ship 308261; Lighthouse
311740/4304185. Keep origins, courtyard centers, commander anchors and banners
retain distinct roles. Visibility groups/portals are not presumed to be rooms or
walkable doors.

`ship-survey.hpp` retains the 14 Alliance and 13 Horde control nodes from
`route.airship.1248` and `route.airship.1252`. Native cubic interpolation, 6.5 m/s
segment timing and the ten-second dock wait are prototype choices. The archive
does not establish a current live spline or loop period.

## Rules and evidence classes

| Feature | Native choice | Evidence/qualification |
| --- | --- | --- |
| Starting reserves | 400 per faction | Dated 2018 announcement and May 2026 HUD |
| Gate penalty | 50, once per physical gate | Dated August 2018 hotfix |
| Resource cadence | 20 seconds, +1 per fully owned node, cap 400 | Cadence inferred from selected 2026 frames; award, cap and phase provisional |
| Banner opening | 8 seconds | Pinned client Opening cast row; current server handling unmeasured |
| Full ownership | 60 seconds; defended owner restored after opening | Historical community implementation; current behavior unmeasured |
| Vehicle assembly | 180 seconds for Siege Engine | Historical description/code; current timing unmeasured |
| Resurrection | 30-second waves, nearest fully owned graveyard | Prototype rule; precise current wave/ghost relocation unmeasured |
| Bombs | One carried, loss on death, ten-second fuse, five-second disarm | Historical fuse/carry support; current disarm/damage/respawn provisional |
| Vehicle damage bonus | +15% / +30% for extraction sites | Historical developer Q&A intent; current full formula unmeasured |
| Health and damage | Native scaled values in rules/arsenal | Playable prototype values, not current Blizzard scaled NPC values |
| Victory | Commander after breach, or zero reserves | Supported defining routes; simultaneous exhaustion is a native draw |
| Coast enforcement | Authored offshore fatigue exposure | Provisional native policy, separate from surveyed coast and area labels |

Raw reference files remain unchanged on removable D:. The authorized fidelity
continuation adds derived controls, observations and review evidence, then refreshes
its search/media/hash indexes. The authoring tool reads that archive explicitly,
while build/runtime inputs are retained under the repository. WoW
and its launcher are not used. Reference art, models, UI, sound and footage stay
external research; native art consists of project-authored editable recipes and
procedural material/synthesis evaluators.

## Ownership and validation

The mode owns match state, objectives, production, bombs, tactical priorities and
its HUD. Geometry/structure owners provide supports and conservative queries;
simulation owns validated boarding, carried motion, launch, collision and damage.
Shared application changes are guarded registration and diagnostics. Other map
targets and registrations are preserved.

Required evidence before handoff: domain rules and actual projectile gate damage;
boarding/ejection and moving deck support; normal Battlefields/menu entry and
return; source-compared overview, landmark/interior/rear/gate/eight-sector frames;
an independently bounded native bot match; current relevant regressions; runtime
without archive inputs; clean optional exclusion; and procedural audio output.
Generated-input, physical controller and human-listening evidence remain distinct.

The 2026-11-18 detail pass was built and inspected in 55 new native frames.
Native walks reached the commander room from each courtyard and reached all five
objective approaches. Floor/headroom/enclosure checks passed for the four lower
keep rooms, Workshop, Refinery hut, ship hold, four prison longhouses, prison
upper headquarters and covered drain. The normal Battlefields entry, team join
and return-to-title flow passed in the isolated runtime.

The full shared-checkout regression run completed 65 tests: 61 passed, four
failed. The failing cases were Cinderlock (fixture/chair overlap), Kilnwater
(barn furnishing obstruction), Tideglass (covered mine gallery walking route)
and Stormglass (Windcut Span support/approach). Saltwake and shared geometry,
content, structures, structure gameplay and spherical gameplay passed. The
receipt is `out/isle-conquest-20261117/detail-regression/junit.xml`; retain its
failure output while the separate map work continues.

Compact evidence and runtime fingerprints are recorded in
`out/isle-conquest-20261117/verification.json`, the landmark distance report, and
`final-render/`. Five contact sheets cover the 55 views; selected full-size PNGs
and a combined overview/interior sheet are retained. The distant Workshop rear
camera and breached-gate camera have foreground occlusion, so those frames do
not establish hidden-face fidelity. The native silent-device mix is 9.36 seconds
at 48 kHz stereo; buffer analysis is separate from human listening.

Fresh optional OFF-build exclusion, physical-controller checks and human audio
listening were not performed in this pass. The earlier independently bounded
bot match predates the detailed geometry and is not evidence of a current bot
siege victory. Live-server unknowns and the explicit source/clearance limits
above remain open. Owned superseded captures and scratch files are held under
`out/manual-delete/saltwake-detail-pass-20261118/`; only the user deletes them.

## Further map and interior review, 2026-11-18b

This later pass supersedes the generic furniture, single Refinery deck,
Docks room placement, raised Horde aft bridge and cropped background described
by earlier checkpoints. The source pin, .22 uniform scale, L1024 curvature,
faction sides and all 28 audited ground anchors are preserved. The 378-pair
audit still differs by at most 0.6856% from the scaled source plan, with zero
ground-position mismatches. This measures ground geodesics rather than original
live walking times or exact surface routes.

The independently authored furnishing recipes use 39 source model envelopes and
375 selected source attachment controls. Of these, 339 static and 28 moving
fittings are installed; eight unsupported native floor locations remain omitted.
Another 23 tilted static candidates were excluded before the yaw-only survey.
Installed static poses retain the source plan to numerical precision. Vertical
native floor adjustments reach 0.4057 m; source actor scale, low openings, rug
thickness, procedural shapes/materials and unvalidated seat collision remain
explicit limits. The total mode now uses the existing allowance of 128 recipes.

Source measurements put the Docks aft cabin at local Z[-10.46,-8.17] and hold at
[-6.14,-1.70]. The lowered Horde crew floor is at native Y6.6209 beneath the
Y7.55 main deck. The Refinery has lower work platforms, separate upper walks,
an open well and source-positioned cargo; its beveled gangway join passes normal
native walking. The background uses 18,876 additional coarse height controls
without changing the main-island fine survey or gameplay boundary. Its distant
vegetation remains less complete than the retained main-island scenery.

Seven focused tests passed after rebuilding their owning binaries: camera,
recipes, structures, geometry, terrain, content and Isle of Conquest. The mode
test physically crosses the Docks deck/hold/captain route, walks from the Horde
main deck to its lowered crew area through player intents, checks moving fitting
poses/scales, and retains the previous commander, objective and bridge routes.
The static path graph intentionally excludes moving platforms.

The final isolated normal-menu diagnostic returned successfully and saved 85
reviewed views. Compact contact sheets and 18 representative lossless frames are
under `out/saltwake-detail-20261118b/final-evidence`; native receipts, source and
runtime hashes accompany them. Full shared-suite, fresh OFF-build exclusion,
physical controller, human audio listening and a current autonomous siege
victory were not tested. Superseded/raw owned output is held under
`out/manual-delete/saltwake-detail-20261118b`; the player deletes it manually.
