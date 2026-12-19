# Stormglass fidelity and placement audit, 2026-11-18

The geometry target remains **Eye of the Storm, normal map 566, client
12.1.5.70783, normal 15 versus 15 rules**. Stormglass Reach, its faction/site
names and `stormglass:reach` remain the provisional project identities. This
follow-on pass preserves the rebuilt source layout and corrects demonstrated
presentation, scenery and home-resurrection discrepancies.

## Three independent placement checks

1. The normal client's ADT chunk containing each objective was joined directly
   to its same-build AreaTable row. This does not use the archive's manually
   named site list. Area IDs 3869/3871/3872/3870 resolve to Mage Tower/Draenei
   Ruins/Fel Reaver Ruins/Blood Elf Tower in the native NW/NE/SW/SE order.
   WmoAreaTable can contain inherited, zero or generic indoor areas; model
   filenames and room names are insufficient to name the gameplay site.
2. UiMapAssignment row 39884, UiMap 112, independently establishes the
   north-up paper coordinates. Source X increases north and Y increases west.
   The native chart uses E = -0.65(Y - 1569.054688),
   N = 0.65(X - 2174.782227). Its two-dimensional determinant is +0.4225;
   this mapping does not introduce a reflection. All eight axis-swap/sign
   candidates were compared with the actual runtime roots. The selected
   mapping fits within numeric rounding; the next candidate has about
   159.8 m RMS chart error. Native recipe storage order is X=east,Y=up,Z=forward;
   it must not be confused with the E,N,height chart order.
3. Labeled original minimap imagery was compared with a labeled actual native
   overhead frame and ground views. Camera projections of explicit north/east
   probes independently check the rendered handedness. The 2013 guide footage
   at 35 s also visibly labels the northeast map icon as Draenei Ruins. Its
   title/upload date are qualified; the exact recording build is unknown.

| Subject | Expected from source | Actual / correction |
| --- | --- | --- |
| Mage Tower / Lumen Archive | NW; Area 3869; historical source enum 3; grave 1108 | Native site 0, correct root and owning arrays; retained |
| Draenei Ruins / Shattercourt | NE; Area 3871; source enum 2; grave 1107 | Native site 1, correct root and owning arrays; shell/entrance turned +90 degrees |
| Fel Reaver / Copperwake | SW; Area 3872; source enum 0; grave 1105 | Native site 2, correct root and owning arrays; retained |
| Blood Elf / Saffron Spire | SE; Area 3870; source enum 1; grave 1106 | Native site 3, correct root and owning arrays; shell/entrance yaw corrected by -11 degrees |
| Small northeast hut | Entrance outward along source local -Y; chart forward -62 degrees | Prior forward -152 degrees; rotate shell, steps and terrain entry +90 degrees |
| Large northeast hut | Entrance outward along source local -X; chart forward 136.5 degrees | Prior forward -43.5 degrees; rotate shell, steps and terrain entry 180 degrees |
| Alliance / Aurora | Northern start 1103; blue; near-side Mage/Draenei pair | Correct; explicit `home_courts[0] = {0,1}` |
| Horde / Cinder | Southern start 1104; red; near-side Fel Reaver/Blood Elf pair | Correct; explicit `home_courts[1] = {2,3}` |
| Initial normal ownership | All four objectives neutral | Correct; retained, distinct from Blitz rules |
| Home fallback resurrection | Named home safe location on raised starting shelf | Previously lower landing; now the shelf's supported roster slots, with launch navigation resumed |
| Paper map | Equal chart metre scale on both axes | Previously square atlas squeezed into a 474/687-aspect panel; crop east gutters and project directly from strip bounds |
| Ownership standards | Three reported banner positions around each objective | Replaced one invented nearby marker with twelve source-positioned standards, colored together by their site's simulation owner |
| Central flag / two bridges | Central neck; independent west/east deck endpoints and pitches | Existing measured anchors retained; no mirror or tower swap |

The six named graveyard destinations come from the retained **8.1.5.29683**
WorldSafeLocs table and historical community implementation. Later table
requests were unavailable. They are not represented as verified current-server
selection behavior. The source starts, objective graveyards, flag delivery
points, model roots and buff positions remain separate records. Source enum
order is FR,BE,DR,MT; native order is MT,DR,FR,BE. It is an explicit permutation,
not a reason to reorder geometry.

The heading audit found a real model-basis error beyond the correct root
positions. The Mage entrance points along source local +X; the elven towers
and small hut use -Y; the large hut uses -X. Low ordinary-geometry plans and
horizontal ray surveys corroborate these different axes. Blood Elf's opening
is centered at chart bearing264.5 degrees; the Draenei tower's broad western
breach is near264 degrees; the huts have openings near118 and316.5 degrees.
The numeric corrections above are chart bearings; physical native tangent
angles differ under the H3 metric. No model was translated. Fixed north-up
compound captures check the result because a camera that rotates with a model
can make an incorrectly oriented model look plausible. Missing source faces
are geometric evidence, not proof of ordinary access or live collision.

## Reference expansion and three review passes

The owning removable-drive archive now includes three more recordings
(2011 remote-camera starts, a 2013 5.4-titled guide, and a 2015 normal match),
timestamped surveys and seven new qualified observations. There are twelve
additional orthographic structure views, four scalar height-band surveys,
four further model-local height profiles after full inverse placement pose,
seven independent identity/orientation joins, 23 editable painted-road
centerlines and twelve community-reported standard placements. The searchable
JSONL/SQLite catalog, source cards, video acquisition hashes and full file
manifest are regenerated together. Original source art remains reference-only.

The first pass corrected map projection and home fallback, added projecting
Mage window bays/corbels and warm interior masonry, refined the two elven
crowns and slender broken shaft, lowered bridge wings, added scroll insets,
and clarified the branching road network. Both bridge placements now share
their source material family instead of an invented blue/gold split.

The second pass added five-degree pitch/roll variants for non-colliding
floating rock scenery, the twelve ownership standards, and curved road-pillar
silhouettes. Full source poses still determine each envelope center. The
variants bound each of those two angles to at most 2.5 degrees of quantization
error. They do not import source model vertices. Ground rock collision proxies
retain their established conservative native policy.

The final pass adds more fractured floating-rock courses, a rounded preparation
dome in place of the conical silhouette, and original geometric bridge crest
details. Further model-local measurements correct Draenei's crown lean and
shoulder height, Blood Elf's blade plane and flare height, and the base fins'
axes. The Mage's projecting timber window band now has four supported bays;
real movement checks approach each bay around the native stair opening.
Their accessible floors, like the three stair flights, are a native adaptation
rather than evidence of ordinary access in the source client. Side-profile
bridge views expose the hanging masses beneath the deck. Outside and inside
views of each of the eight perimeter sectors
resolve cases where a large source-positioned floating rock obscures a cliff.
Every pass is inspected in actual native renderer frames, including rooms,
upper gallery, broken hut interiors, graveyards, both starts and both banks of
each bridge. The source scene contains no evidenced ordinary underground
tunnel to add. Modeled upper rooms and historical exploit occupation are
kept separate from a claim of modern ordinary access.

## Later close detail continuation

A second close survey retains the same source pin, four site quadrants,
corrected entrance headings, faction ends, paper-map projection and raised-shelf
resurrection. Actual horizontal source sections refine the earlier height-band
interpretation. Mage's broad eaves belong to low hipped corner roofs with flat
stubs and a narrower central point. Draenei's large crown arm is on positive
recipe X and curls back to an almost on-axis tip; the prior native tip atX-3.24m
was wrong. The eye opens toward recipe +/-Z. Blood Elf's low base now has
projecting supports and triangular relief. Source-local controls do not replace
the already validated world placement or physical tangent frame.

Bridge pendants have broad offset heels rather than centered spikes. Their
shared-ring vertices and the periodic rock skins close previously unintended
seams. Seven floating-rock profiles use six coarse scalar sections with distinct
cap offsets and ledges. The two native launch-cap exceptions are retained.
Lightning and floating-particle source assets now have separate bounded recipes;
lightning additionally retains pitch/roll in the established five-degree bins.
The conspicuous horizontal line below the west bridge was traced to the former
flat effect proxy by isolated native frames and projected endpoints. Original
effect timing, material alpha and emission remain unverified.
All23 lightning bindings across six source model variants use the Match owner's simulation clock for two
brief100ms flashes in an eight-second native cycle, with staggered phases.
Deployment and results hide them. This explicit native cadence is not a source
timing claim; pausing freezes it. Capture fixtures show a flash and its cleared
state separately, and the non-colliding particle clouds remain a distinct role.

Troll urns, masks, hollow vessels/bowls and tied cloth sacks have editable authored
shapes instead of one truncated cone. Mage tables gain candle details and two
benches outside the existing stair/bay/center aisle. These roles are corroborated
by declared candidates and historical footage; exact active modern furnishing
selection and ordinary source upper access remain qualified. No additional
source tunnel, upper spire room or playable water is inferred.

The owning archive stores eight additional measurement records and eight
recipe-basis source elevations in `data/detail-20261118.json`, with input
hashes and derivation. `tools/stormglass/audit_detail.py` and the local task
receipts compare evaluated native sections, retained placement and the full
local 3D pose basis. Native mesh checks inspect geometric edge incidence,
independently of recipe part order, to catch reopened ring/wrap seams.

## Validation and remaining bounds

The mode tests exercise source/native identity order, faction colors/home pairs,
neutral ownership, isotropic paper projection, both fallback resurrections,
three standards per site and owner-color changes. Existing tests exercise
native player movement, supported entry/exit and stairs, bridges and rails,
the four upper library window bays,
void death, scoring/flag transitions, resurrection and all three pickup effects.
A bounded 30-bot match visits all sites and flag routes and reaches its score
cap. Recipe checks enforce the 640-part and 120,000-vertex per-recipe limits
and verify real collision-only contact/support. The actual validation outcomes
and selected runtime hashes belong to the local task receipts, rather than
being inferred from these descriptions.

The recreation still approximates irregular source topology and original
materials, particles, fine furnishing selection and most ground-prop pitch/roll.
Painted roads are interpreted from Anniversary minimap art with roughly 5–12
source units of local centerline uncertainty; the heights remain the pinned
normal Retail survey. Fermi geometry is not a Euclidean scale copy: physical
northward spacing grows away from the center. The former start ramps were
retired in the 2026-11-20 spawn-rock pass; three Mage stair
flights, room paving and approach grading are explicit native adaptations.
Source Z=1120 skirt clipping, native kill height -125 and server boundary/reset
behavior are not claimed as live-client measurements.

The renderer uses a silent audio device for capture. Physical controller use,
human listening and other platforms require separate evidence. No WoW client
or launcher was started, and no finished source models, images or recordings
are runtime assets. The game must run independently of the archive drive.

Reference record IDs include `orientation.site-*`, `orientation.ui-map-112`,
`observation.fidelity-guide-map-labels`, `observation.fidelity-farsight-bubble`,
`road-survey.*`, `standard-survey.*` and `figure.fidelity-*` in the archive.
The four `measurement.model-height-profile-*` records retain model-local
scalar envelopes and their inverse-pose method.
Every native derived input, recipe, mapping and observer binding is tracked
by `provenance.json` with review flags, consumers and replacement/removal steps.
