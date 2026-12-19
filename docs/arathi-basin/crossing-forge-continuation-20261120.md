# Coppermere starts, Mine and crossing continuation, 2026-11-20

This pass uses the pinned TBC Anniversary 2.5.6.69546 source survey and the
existing L = 256 m curved-world fit. The source's X axis points north and Y
points west; Coppermere's authoring east is the negative of native Fermi X.
The source's flag and gate coordinates are reconstructed server anchors
corroborated against the client terrain, not all matching-build client-owned
placements. Do not infer a different faction orientation from a rotated map.

## Live anchors

The current pack data agrees with the independently retained fitted positions
for both gates and all five flags within 0.0082 m ambient distance. Watch is
the northwestern Alliance analogue, with Stables as its first objective;
Company is the southeastern Horde analogue, with Farm first. The remaining
sites are the northeastern Gold Mine, central Blacksmith and southwestern
Lumber Mill. Both sides start with neutral objectives.

The fitted Watch gate-to-Stables distance is 134.40 m ambient versus the
135.95 m source reference; Company gate-to-Farm is 178.90 m versus 179.59 m.
The ten flag-pair distances in the live authoring data differ from the prior
straight-line source references by at most 3.63%. Those are native ambient
hyperbolic distances between fitted anchors, not induced surface travel times
or evidence that every original access path is identical. The independent
calculation and each pair are retained in
`out/coppermere-fidelity-continuation-20261120/anchor-audit.json`. The earlier
`fidelity-20261118.md` records the seven alternative orientation fits and the
qualified graveyard and pickup residuals.

At the end of this 2026-11-20 pass the north-up 3D diagnostic displayed east on the left, whereas
the in-game north-up battle map places east on the right. An earlier capture
incorrectly labeled the 3D view as east-right; the diagnostic caption and
metadata now describe the actual view. The same screen-right basis is used by
the shared first-person and orbit cameras, so the mismatch is not confined to
this review pose: when looking north, the native 3D camera's screen-right
direction is authoring west. Correcting that shared camera requires coordinated
input, aiming, rendering and cross-mode tests. It is separate from the surveyed
anchor coordinates, which are unchanged by this pass. The later
[handedness follow-up](handedness-20261121.md) describes the shared camera and
atlas correction without changing those anchors.

| Flag pair | Source straight-line reference | Fitted native ambient |
| --- | ---: | ---: |
| Stables–Blacksmith | 223.5 m | 216.86 m |
| Stables–Farm | 444.4 m | 428.27 m |
| Stables–Lumber Mill | 294.5 m | 302.83 m |
| Stables–Gold Mine | 326.1 m | 327.45 m |
| Blacksmith–Farm | 222.1 m | 214.59 m |
| Blacksmith–Lumber Mill | 153.6 m | 150.91 m |
| Blacksmith–Gold Mine | 246.4 m | 238.60 m |
| Farm–Lumber Mill | 262.5 m | 270.41 m |
| Farm–Gold Mine | 316.5 m | 313.18 m |
| Lumber Mill–Gold Mine | 398.5 m | 388.15 m |

## Island bridges

Legacy placements 604140 and 604139 use the same low bridge model, FileDataID
114549. Its measured visible source envelope is approximately 16.082 m wide
and 35.895 m long after the documented unit conversion. The two native
instances keep their previously fitted 1.12 and 1.10 uniform instance scales
and deck elevation. Their common editable base recipe is stretched along the
deck by 16.15/15, leaving width and height unchanged. Visual masonry, solid
sections, sloped walk surfaces and navigation points all use the same fit;
slopes are divided by that factor. `Crossing::deck_half_length` supplies the
corresponding landing, clearance and route extent. Source wet beds continue
to override the graded landings. The still-short high arches are unchanged.

The evaluated low-bridge recipe is 32.322 m long. With the retained instance
scales its north and south visible spans are 36.200 m and 35.554 m,
respectively, compared with the 35.895 m source model. The preceding native
spans were approximately 33.622 m and 33.022 m. These compare whole visual
envelopes, not matched source vertices or measured surface routes.

The resulting longer landing grade is an adaptation to the curved native
terrain rather than evidence of exact original collision, bridge elevation or
walkable source roof. Its support and source-bed checks are separate from the
rendered appearance.

A bounded audit sampled 1,819 retained source points around these two
crossings. At the 762 robust wet probes, native bed heights and wet region/state
match the retained 2026-11-18 native audit, with a maximum source-height residual
under 0.5 mm; this is a comparison to that earlier
audit, not an immediately preceding runtime snapshot. For 436 nearby dry-bank
probes, the source-height RMS residual is 0.908 m versus 0.857 m in that
earlier audit; the maximum is 5.367 m versus 5.524 m. The longer span therefore
does not uniformly improve the surrounding terrain fit. The detailed points
and stage-independent summary are retained under
`out/coppermere-fidelity-continuation-20261120/`.

## Forge openings

The matching-build visible room portals project to approximately 3.94 m wide
and 3.61 m high in the fitted native frame; they are visibility geometry,
not a direct measurement of character collision. The current two entrances
were respectively about 3.22 m and 2.71 m wide between their visible jamb
faces after the earlier room-proportion refit. Their procedural jambs are now
3.94 m apart. Neighboring solid walls, lintel span, trim and the central
entrance's stairs and continuous walk surface were fitted to the change while
retaining the adjacent window apertures. The compact roof and lintel heights
remain lower than the source portal height; no source access claim is implied.

## Mine ceiling joint

The source Mine model is covered as it passes from the entrance into its
gallery. A fresh native interior view exposed a narrow sky-colored slit between
the existing headhouse and descending-gallery ceiling pieces. A short editable
stone overlap now joins those pieces at the seam. It is also solid, and the
existing descent, chamber, roof and exit checks exercise the resulting native
geometry. This closes a native construction gap; it does not assert exact
source ceiling thickness or collision. In matching native screenshots, a
fixed region covering the slit contains 3,093 sky-colored pixels before the
overlap and none afterward. This color census supports the visual comparison;
it is not a source-collision measurement.

## Starting halls and Mine terminal chamber

The source's placed Hall groups span approximately 41.85 × 22.64 m for the
Watch analogue and 42.21 × 22.68 m for the Company analogue in their fitted
native horizontal frames. Both native halls have an intermediate 1.40 × 1.18
horizontal fit. Their floors, solids, indoor enclosures, stairs, route points
and six active source-derived lights follow that fit. The exterior opening is
kept at approximately 4.196 m between the solid jambs, consistent with the
nominal source visibility portal; that portal does not prove original live
collision. The closed tower shafts are taller, their caps are rejoined, and
the camp-side rails, terrain footings and two Watch-side trees are refitted
around the widened halls. Gate and objective positions remain fixed. The halls
are still smaller than the source group, and their upper spaces are not made
walkable on the basis of the external silhouette.

The Company main-room floor was then extended rearward from local Z −9.23 m
to −12.00 m. Its walls, ceiling, roof and trims stretch with the floor; the
existing dais, source-fitted lights, front doorway and tower stay in place,
leaving a nominal 2.61 m aisle between the dais and rear wall before actor
clearance. The Company footing and rear rail follow the extension. A 0.25 m
grid found 1,118 of 1,177 cell centers on the corresponding source floor-like
triangle cluster; the remaining wedge is at the negative-X edge. The source
candidate lies about 0.42–0.66 m lower in this frame, so the level native
extension is an explicitly playable approximation, not an exact collision fit.
The final evaluated whole-assembly visual envelopes are approximately
33.95 × 24.26 × 28.23 m for Watch and 33.95 × 27.03 × 28.23 m for Company
(width × depth × height in their physical log frames). The corresponding
placed source visual envelopes are approximately 58.88 × 54.21 × 56.16 m
and 57.88 × 53.90 × 56.08 m, respectively. These whole-shell comparisons
include roofs and towers and do not establish floor or collision boundaries.

The source group is not symmetrically distributed around either retained
native hall origin. In those physical frames, the Watch hall group's visible
X bounds are approximately −17.42 to +24.44 m, and the Company group's are
−15.33 to +26.88 m. Company also reaches approximately −18.99 m in local Z.
The current fit does not reproduce those extremes. A straight stretch to them
would cross the current camp rails or exceed the graded footprint; the source
visible groups are not a floor-plan or collision survey. A fuller fit needs a
coordinated asymmetric layout, fence and terrain refit, with both spawn rows
and playable approaches checked in their respective frames.

An additional in-memory audit isolated connected, near-horizontal visible
triangles in the legacy Hall groups. The largest Watch candidate covers about
445.2 m² and spans local X −15.53 to +19.16 m and Z −8.06 to +11.79 m; the
largest Company candidate covers about 442.5 m² and spans X −13.41 to +21.62 m
and Z −18.04 to +1.82 m. Each group also has a roughly 89 m² connected
candidate about 1.1 m higher, farther toward positive X. These are measured
surfaces, not filled rectangles or proof of original character collision.
Filtering, connectivity limits and per-cluster heights are retained in
`out/coppermere-hall-floor-20261120/receipt.json`; no source model geometry is
exported to the runtime.

The Mine terminal chamber has a 32 × 30 m supported floor and an 8.9 m
ceiling underside. Its enclosing stone walls and native excavation expand with
the floor, while the existing front opening stays aligned with the deep
passage. The transformed source terminal group's whole visible horizontal
envelope is about 36.20 × 30.75 m; the room, ceiling clearance, and complete
source-group envelope are different measurements. Existing source-derived
furnishings retain their fitted locations rather than being presented as an
exact source-scale placement. Four visual-only hanging ties join the raised
ceiling to three lanterns and a suspended pulley; these are native adaptations
to the new height, not claims about the original attachment hardware.
The legacy portal connecting the last two Mine groups spans approximately
14.05 m in plan and 6.48 m vertically before the curved fit, while the native
frames in that area are substantially smaller. Its oblique visibility aperture
does not by itself establish a walkable opening. Matching it needs a coordinated
passage, roof, wall and excavation redesign followed by two-way route checks.

## Validation and scripted-controller integration

On 2026-11-20 the normal Coppermere suite reached the match countdown after
passing its preceding geography, terrain, bridge-autonomy, descent, hall,
scenery and perimeter checks. It failed because zero bots on either team had
mustered at the closed gates. This run included the later Coppermere objective
adapter; during preparation the scripted controller waits and clears the
native tactical muster orders. This is a live integration failure, not proof
that the gates or their approaches are obstructed.

A separate diagnostic run disabled the scripted controller for the native-order
match and completed its match interactions and physical routes, including all
four bridges in both directions, the west road, Mine passage and new Company
rear aisle. A previous combined diagnostic then failed in an independent
reconnaissance fixture that used scripted control and expected a native lookout
order. The final `--native-orders` mode intentionally stops after the isolated
match; the normal suite remains responsible for scripted integration. Another
chat changed Lua policy files during each long run, so the retained input hashes
describe the files at the start of the respective run. The countdown result
still applies to the run that reported it, not a frozen future checkout. The
output and hashes are under `out/coppermere-fidelity-continuation-20261120/`.
Neither the isolated native-order match nor rendered frames establish that the
scripted bots perform Coppermere's match duties correctly.

## Remaining limits

The Mine's original visible envelope is broader than the compact native
multi-section reconstruction, and its continuous source collision is not
established. The two starting halls and the Mill also retain substantially
smaller whole-building envelopes than the source. Source upper-floor and roof
access, the original rear camp exits, waterfall flow, physical controller
behavior, audio listening and platforms other than Windows require independent
evidence. Existing terrain and approach grades include explicit access
adaptations: in particular, the northern island-bridge shoulder and the
Stables approach still have measured differences from the static source fans.
Those residuals do not justify removing working supports without testing the
resulting routes.

The retained hall-entry views are partly blocked by an open door leaf, and the
Gold Mine exterior overview is partly occluded by its foreground roof. A small
tree against the Watch cliff appears detached in one oblique image, but that
view cannot distinguish an exposed trunk from one hidden behind the slope. Its
survey placement should be checked from a second view and against the rendered
terrain before changing or removing it.

The supplementary Mine-mouth view exposed a bright rectangular face behind
the roof. A native terrain audit found the rear excavation rim at local X
approximately −7.04 to +7.04 m, Z −7.64 to −7.63 m, and Y 4.34 to 7.22 m.
An editable solid mineral backing, overlapped by five irregular rock pieces,
now covers that measured region. The backing begins at Y 4.67 m, overlapping
the pre-existing solid roof, whose underside is Y 3.315 m. The rocks are a
source-informed rocky-embankment adaptation, not measured original placements.
The face's identification from the earlier screenshot remains an inference;
the retained terrain-face audit and new exterior frame are separate evidence.
At the same native camera pose, a fixed 195 × 60 pixel region in the compact
before/after frames had 2,197 versus 164 warm, bright pixels under the recorded
color threshold. This is a visual comparison, not proof of source geometry or
total closure; a small bright edge remains visible beside the headhouse.
