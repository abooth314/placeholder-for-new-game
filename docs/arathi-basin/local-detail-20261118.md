# Local water, bank and building detail study, 2026-11-18

This continuation uses the same pinned TBC Anniversary 2.5.6.69546 source and
accepted L=256 m horizontal fit as the [earlier fidelity audit](fidelity-20261118.md).
Gate, flag, site, faction and session identities remain fixed. Original archive
extracts and the accepted wet-bed tables remain immutable. The source describes
static geometry; it does not establish live client collision or roof access.

## Dense baseline

An independent reader reconstructed all 3,868 original freshwater mask cells
into the same 19 components. Its 35,196 probes cover original fan interiors,
exact shore contours, offsets to both sides, two dry-bank rings, the earlier
80 controls and 1,032 perimeter locations. Native CPU audits separately measure
the authoritative field and the actual displayed ground triangle plane.

| Observation | Baseline evidence | Correction scope |
| --- | --- | --- |
| Source-wet analytic beds | 15,463 points; maximum error 0.49123 mm; no robust wetness mismatch | Preserve the measured wet data and movement owner |
| First dry ring | RMS 1.48875 m, maximum 13.1632 m over 5,860 points | Original ADT fan banks before native road/pad/foundation adaptations |
| Second dry ring | RMS 2.20331 m, maximum 13.3518 m over 2,600 points | Same local bank study; largest errors are inside play |
| Playable dry-ring subset | RMS 1.63916 m, maximum 13.16316 m over 4,479 points | Source-faithful bank correction with route verification |
| Playable second-ring subset | RMS 2.39053 m, maximum 13.35178 m over 1,985 points | Preserve declared roads, pads and foundations |
| Dense perimeter | RMS 1.04127 m, maximum 4.88575 m over 1,032 points | Local measured residuals rather than a strip extension |
| Wet shore hidden by displayed ground | 120 probes, including 56 inside play; maximum plane-minus-field bias 0.9533 m | Finer local render approximation; no bed compression |
| Rendered ground coverage | A face exists at all 35,196 probes | No measured justification to expand the finite strip |
| Liquid contour edges | 172 edge midpoints exceed the bed by over 2 mm, worst 39.45 mm | Source-coordinate contour subdivision before nonlinear placement |

All 15,654 original liquid-face centroids are wet in the expected 18 exposed
regions. Component 4 remains a dry buried mask remnant. Reconstructing original
source clipping and associating its endpoints with the native audit shows that
all 172 problematic edge midpoints belong to zero-depth contour segments.
Their small error comes from a straight native chord across a nonlinear fit.

## Bank and contour derivation

The new bank table is separate from `water_survey.inc` and `water_survey.json`.
It stores original five-point ADT fans for 5,275 dry cells around the accepted
mask. Shared-corner weights retain complete source banks through two dry cell
rings, then fade over two additional rings. It applies after inferred rock
relief and before roads, interaction pads and building foundations. The accepted
wet bed and Stable dry approach refit keep their final precedence.

Liquid presentation subdivides only zero-depth source contour segments before
the existing nonlinear transform. A positive-depth fan anchor preserves winding.
Interior water geometry, masks, levels and simulation queries retain their
source definitions. The native core's existing 65,536 liquid-face bound applies.

The first dry-ring RMS error falls from 1.48875 to 0.264671 m, with the maximum
falling from 13.1632 to 4.16011 m. The second-ring RMS falls from 2.20331 to
0.455181 m, and its maximum from 13.3518 to 5.85671 m. Before later native
grading, all 8,460 bank probes agree with the original fans within 0.4955 mm
(RMS 0.1801 mm). Final bank errors outside the playable boundary are below
0.50 mm. The dense perimeter RMS changes from 1.04127 to 1.02474 m; its
4.88575 m maximum remains a measured residual rather than a coverage gap.

The final liquid presentation contains 26,139 faces. All centroids are wet in
the expected 18 exposed regions, component 4 remains absent, and no edge
midpoint penetrates the native bed by over 2 mm. The worst negative edge depth
is 0.5316 mm. All 15,463 original source-wet observations retain the same native
height, region, level and wet state. The accepted wet table files are unchanged.

## Retained native grading

An optional read-only height trace records the deltas of the existing height
calculation. It closes against actual terrain sampling within 4.11e-10 m. It
does not calculate a competing height field or alter precedence. All 174 final
bank errors above one metre have observed native grading contributions. The
largest individual stage is crossing grading at 33 points, road/field grading
at 130, objective pads at eight and the retained wet blend at three. Several
stages can contribute or cancel at one point; these counts are not exclusive
causes. No foundation, camp, recess or workpad contribution exceeds one
centimetre at these 174 points.

| Probe in author east/north metres | Original fan height | Final native height | Observed native changes |
| --- | ---: | ---: | --- |
| Stable approach −210.5303, 104.9567 | 15.96832 | 10.11161 | Road/field −2.14049 m; crossing −3.04510 m; final Stable refit −0.67130 m |
| Northern approach 10.3993, 91.4487 | 9.98088 | 4.45711 | Road/field −3.82431 m; crossing −1.69957 m |
| Stable approach −209.1823, 102.3298 | 14.24989 | 10.08978 | Road/field −2.05648 m; crossing −1.90125 m; wet blend +0.65962 m; Stable refit −0.86212 m |

The source fan at each row is recovered before those adaptations. A zero road
classification at a probe does not imply a zero bridge-approach or grading
effect. The complete 8,460-point attribution is indexed as
`local-data.bank-stage-attribution`. Changing these retained access grades would
require a coupled crossing, support and route correction with its own evidence.

## Measured observer policy

Coppermere requests 0.20 m displayed-ground edges in the steep contour band,
with 0.12 m only within 0.04 source cell of a fan seam. Seam distance is the
minimum distance to the four cell edges or either diagonal, using the same
already-inverted source grid. The bank span is 1.2 m, ordinary shallow shore
0.35 m and deeper measured fans 1.2 m. Coppermere selects seven refinement
passes. Existing detail consumers Gulch, Kilnwater and Tideglass retain five by
default; layouts without a detail callback retain two. The generic observer
budget is bounded to 1–8 and changes neither navigation nor native heights.

| Observer profile | Ground faces | Hidden wet-shore probes | Inside play |
| --- | ---: | ---: | ---: |
| Previous accepted presentation | 1,412,190 | 120 | 56 |
| Dense 0.12 m steep band, seven passes | 3,661,255 | 13 | 3 |
| 0.20 m steep / 1.2 m bank, seven passes | 2,116,000 approximately | 46 | 11 |
| Selected seam policy | 2,700,085 | 13 | 3 |

The selected mesh has 1,429,492 vertices, 26.3% fewer faces than the dense
candidate and 91.2% more than the previous presentation. Its wet-shore
plane-minus-field error has p95 1.324 mm, RMS 20.767 mm and maximum 470.385 mm.
There are no missing ground faces at any of the 35,196 probes. Thirteen wet-shore
samples remain hidden by displayed ground, including three inside play; fine
source fans and local chords still have bounded approximation error. This is
not exact source-mesh parity.

All 35,196 native observations are identical across the observer profiles. A
default production audit reproduces the selected trial CSV byte for byte
(SHA-256 `f36f96b985e8f2ace17dc1f6ca07f61f61cd589ad54ab0d03dd49160c6a6f591`).
A connected synthetic sharp-fold fixture separately verifies that increasing
the observer budget leaves sampled heights, valid navigation nodes and edges
unchanged while reducing rendered error from 0.932394 to 0.0183932 m. Two
earlier fixture construction failures are retained in the task evidence; the
corrected connected fixture passes without relaxing map admission.

## Building feasibility

Whole source WMO envelopes and usable room bounds are different measurements.
This pass evaluates the original visible triangles in memory, applies the full
placed rotation and scale, then the accepted nonlinear map fit. Measurements
are projected into each retained native primary recipe's physical frame. Model
axes are Z-up; source MODF rotation uses `Rz(y+180°) Ry(x) Rx(z)`. The Mine's
approximately −4° and −1.5° tilt is included. Complete transformed model bounds
agree with independently stored MODF world bounds within 0.041 source units.
This check bounds placement mistakes before interpreting visible envelopes.

Two primary format references corroborate the rotation convention: the pinned
[Noggit implementation](https://github.com/wowdev/noggit3/tree/59e58add868608339fe292970196985d4ce050ff)
and [1.12.1 client-internals research](https://github.com/samwhosung/wow-1121-client-internals/blob/e0b58261a1f19adcb9a3cf492bd90fb10cc9324a/docs/models.md).
Neither is represented as matching-build client collision evidence. Revision,
retrieval time, complete snapshot hashes and notices are retained externally;
no reference implementation is copied into runtime code.

| Matching-build placed visible envelope | FileDataID | Width / depth / height in the current native physical frame |
| --- | ---: | --- |
| Watch Hall | 107973 | 58.877 / 54.213 / 56.162 m |
| Company Den | 106787 | 57.876 / 53.902 / 56.075 m |
| Forge | 106732 | 32.171 / 39.309 / 27.287 m |
| Mill | 106759 | 43.050 / 45.869 / 29.927 m |
| Mine | 110761 | 62.253 / 91.172 / 25.050 m |

These full envelopes include roof, tower, rear and underground geometry; they
are not usable room dimensions. Nonlinear placement and physical-frame
projection make them different from an unplaced model's local-axis bounds.
The Forge source room projects to approximately 14.382 × 18.337 m in native
horizontal axes, versus the retained 18.00 × 12.60 m enclosure. Its two source
portal centres project near local Z −8.067 and +9.088 m, versus the compact
native openings near −6.48 and +6.47 m. Source portal width and height are
approximately 3.94 × 3.61 m. Correcting this depth gap coherently would also
require the floor, rear access, foundations, active fixtures and pickup approach
to move together. That coupled change is left explicit rather than extending
only the visible shell.

The final native composite measurements include the separately placed closed
tower, roof and chimney modules. They use the same primary physical frames as
the source table above. The signed residual is native minus source, not a
statement that the source floor plan is uniformly scaled.

| Assembly | Source visible W / D / H | Final native W / D / H | Native minus source W / D / H |
| --- | --- | --- | --- |
| Watch Hall | 58.877 / 54.213 / 56.162 | 24.274 / 20.515 / 25.194 | −34.603 / −33.698 / −30.968 m |
| Company Den | 57.876 / 53.902 / 56.075 | 24.274 / 20.515 / 25.194 | −33.602 / −33.387 / −30.881 m |
| Forge | 32.171 / 39.309 / 27.287 | 25.474 / 19.277 / 27.151 | −6.698 / −20.032 / −0.136 m |
| Mill | 43.050 / 45.869 / 29.927 | 23.592 / 18.115 / 15.267 | −19.458 / −27.754 / −14.660 m |
| Mine | 62.253 / 91.172 / 25.050 | 41.250 / 74.588 / 10.980 | −21.003 / −16.585 / −14.070 m |

All dimensions are metres. The recipe and complete assembly remain compact;
matching the Forge chimney height does not establish matching room depth, and
the Mine envelope includes multiple separate procedural chambers. These placed
frame heights differ from earlier unplaced model-axis or normal-height spans.
The precise inputs, actual values and residuals are in
`local-data.native-building-comparison`.

Source sheets support projecting shaped Hall eaves, a stronger entry gable,
articulated side windows, and a Mill with bent roof, rounded dormer, open ridge
vent and low projecting canopy. They do not prove walkable upper floors. A
complete Hall expansion would also require compatible foundations, stairs,
compound rails, source-active lights and all actual starting lanes. The fixed
gates and objectives are not moved to make a larger model fit.

## Compact roof details

The procedural Hall recipes now add projecting, slightly upswept eaves,
articulated entry gable moulding and side-window hoods and sills. Each gains
47 visual parts. All original solid parts, walk surfaces, enclosures, source-
active lights and door positions remain. The Watch Hall has 586 parts and the
Company Den 611, within the existing 640-part bound. Their compact complete
assembly remains a deliberate scale adaptation.

The Mill upper module replaces a rectangular front dormer with a faceted
rounded gable and arched opening, and shapes the open ridge vent's cap. A low
projecting canopy emphasizes the existing open bay and saw deck. Two edge posts
are solid; existing floors, ramp, saw clearance, enclosure and supports remain.
The base Mill has 254 parts and its upper module 91. No new upper floor or
walkable roof is authored. The protected-structure hashes and precise added
parts are recorded in `local-data.building-detail-fit`. Final native recipe,
circulation, dimension and render receipts accept these bounded details. Close
views show the canopy posts grounded, the Mill saw aisle open and the retained
Hall entries and rooms unobstructed.

## Active fixtures

Full source placement shows positive model V projecting to positive native
room X, including every Mine group. The previous Mine normalization applied
the opposite sign. This pass corrects the sides of 34 Mine attachments and
transports each fixture's heading through its actual room frame. All 63 active
non-particle identities remain: 34 Mine and 29 Forge. All 29 Forge fitted
placement records are unchanged; the original particle-smoke omission remains
explicit. The source baseline hash and an independent parent/index/FileDataID
identity comparison are indexed with the fit receipt.

The asymmetric passage's negative-V bones now lie on native negative X and
its positive-V lantern on positive X. A native regression checks these actual
placed sides, in addition to existing two-way Mine passage routes. Source
attachment identity is stronger evidence than a generic furniture analogy;
runtime geometry remains procedural recipes. Shared Gulch pickup recipes are
unchanged.

## Remaining presentation limits

All 19 source components are audited. The 18 exposed bodies have wet source
shore probes and native liquid faces; component 4 remains the dry buried
remnant. Tiny components 12 and 19 have 40 and 10 liquid faces, plus ten and two
wet source-shore probes respectively. Their wet fragments miss the coarse
mask-fan centroids, so zero wet centroid probes in that separate census does
not mean the fragments are buried. Component 19's diagnostic target changes
by about 0.075 chart metres per axis because its largest liquid face changed
under contour subdivision; its before/final images are not a direct pixel pair.

Matched fall views show the existing segmented curtains and dry ledges at
falls 5, 6 and 7 before this pass. The corrected dry banks change the outline
and width of some exposed ledges, particularly at fall 6. The waterfall
placements and all three relevant recipe files are byte-identical to the
accepted baseline. This is a retained inferred-flow presentation limit with
changed bank exposure, rather than a removed curtain or lost water component.
Static masks and levels do not prove continuous live source flow across every
ledge, so unsupported connecting flow geometry is not added. The matched
before/final image hashes and unchanged files are recorded in
`local-data.falls-before-after`.

The foreground-bank occlusion in the southern bridge view also exists in the
baseline. All four crossings retain native two-way route evidence and source
wet beds beneath them. Actual native views and dense probes cover every
perimeter sector, including the finite rim near fragment 19. There are no
measured rendered-face holes at the probe locations; unsampled local error
and the finite strip edge remain limits.

Eight focused native groups pass in 61.66 s: Coppermere, water mechanics,
recipes, landscape, terrain kernel, building routes, structures and structure
gameplay. All 92 final views across seven bounded runs exit successfully,
including normal battlefield entry and return. The independent reviewer
inspected the actual layout, close interior, exterior, route, perimeter and
water sheets. These are native Windows evidence; physical controller input,
other platforms, live source collision and delivered FPS are not established
by these receipts. Root-owned compact images, test logs, source/runtime
manifests and the final checkpoint remain under
`out/coppermere-local-detail-20261118`.

All source material and client-derived measurements remain copyright-sensitive
and require distribution review. Runtime art stays editable procedural recipes;
source meshes, raster art and recorded audio are not installed.
