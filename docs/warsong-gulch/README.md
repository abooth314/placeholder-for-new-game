# Timberline's Warsong Gulch reference

Timberline's presentation follows the **Retail remaster** of World of Warcraft's
Warsong Gulch. Its native routes and stacked supports retain the existing
Classic-derived fit on a 256 m hyperbolic world. This is an adaptation with
intentional reference resemblance, not a claim of identical geometry or assets.
The tunnels use complete native excavations beneath continuous terrain, with
lower paving supports and explicit surface openings at the mouths and side exits.

The source chat is **Warsong Gulch research archive**, thread
`01a1e771-6fe3-7252-a34a-d4a8a5294344`. Its research archive starts at
`D:\Battleground Research\Warsong Gulch\README.md`. The [reference index](reference-index.json) retains
the selected still IDs, source URLs, uploader, timestamps, edition tags, rights
statements and SHA-256 hashes. Captured Retail footage and pinned client-data
geometry have their own build tags; they are not interchangeable evidence.

| Area | Reference used | Native recreation |
| --- | --- | --- |
| Silverwing / Moonwood | `evidence.modern-a-outer-wide`, `evidence.modern-a-room`, `evidence.modern-a-tunnel-mouth` | Blue-gray retaining stone, pointed facade, carved columns, purple swept eaves, crescent ornaments and flanking spires |
| Warsong / Embermill | `evidence.modern-h-outer-wide`, `evidence.modern-h-tunnel-mouth`, `evidence.modern-h-room-reverse` | Dark stone and heavy timber, red canopy skins, horns, iron bindings, skull detail and lookout towers |
| Houses and side paths | `evidence.modern-h-hut-front`, `evidence.modern-a-gazebo`, `evidence.retail-a-gy`, `evidence.model-retail-2445974` | Swept pickup-house roofs, curved graveyard gateway, separate high woodland gazebo, source-fitted tents, exposed roots and curled lanterns |
| Midfield and hills | `evidence.modern-mid-north`, `evidence.modern-mid-transition`, `evidence.modern-mid-logging`, `evidence.model-retail-2411643` | Source-fitted rooted trees, broad hollow trunks, violet crowns, golden acacias, flowers, dry scrub and sampled Retail relief |
| Score HUD | Archive HUD notes and flag-state footage | Procedural blue/red score plates, native capture counts, and Home/Carried/Dropped/Resetting flag glyphs and labels |
| Upper exterior levels | `evidence.modern-a-upper-court`, `evidence.modern-h-high-walk` | Usable covered galleries, real balustrade gaps, planted stone ledges, blue lantern bowls, tied timber, barrels, and curved red awnings |

All runtime art is an editable native recipe. No reference model, image, texture
or sound is an authoring or runtime input. New recipes are in
`assets/gulch/remaster.json`, `assets/gulch/trees.json` and
`assets/gulch/landmarks.json`; their deterministic authoring helper is
`tools/gulch/author_remaster.py`. Existing collision recipes, floors, route points
and indoor volumes in `scenery.json` were retained during the material pass.
`src/modes/gulch/scenery.cpp` places the additions using native points and
physical local frames, with lane/objective clearance checks for forest fill.

Trees and stumps now use a [numeric placement fit](tree-layout.json) from the
pinned Retail survey. It includes all 224 surveyed tree/stump origins: 182 fall
inside the prototype rectangle and 42 lie outside it. Runtime decisions record
additional native route/structure exclusions. Accepted origins are not jittered.
Roots settle across the native footprint; incompatible steep banks receive an
explicit omission instead of a floating tree or a shifted origin.
Family shapes and unscaled heights are procedural footage estimates; original
Retail M2 geometry remains unavailable. `tools/gulch/author_tree_layout.py`
regenerates the numeric include after recipe changes. The shared powerup
authoring helper, `tools/battlegrounds/author_powerups.py`, writes matching boots,
healing orbs and armored fists into Gulch and Coppermere without a runtime
dependency between packs.

## Rights and later removal

Use [the machine-readable inventory](../../src/modes/gulch/provenance.json).
It uses Coppermere's provenance classes and flags all 96 Gulch visual IDs as
copyright-sensitive, project-authored recreations requiring owner review before
distribution. That flag records intentional third-party resemblance; it grants
no license and makes no legal clearance determination. World of Warcraft and
Warsong Gulch are Blizzard Entertainment reference material.

The inventory includes the terrain and layout, flag rules, roster labels, HUD,
build/install/title dispatch, diagnostics, shared icon IDs and cross-pack aliases,
generic audio bindings, console/chat fixtures and documentation. Gulch has no
build exclusion switch today; the integration record gives the coordinated
removal points. Preserve shared systems and retarget other modes' aliases when
removing this content. Runtime installs carry `notices/gulch-provenance.json`.

```powershell
python -B tools/gulch/author_remaster.py
python -B tools/gulch/author_tree_layout.py --reference-root 'D:\Battleground Research\Warsong Gulch'
python -B tools/battlegrounds/author_powerups.py
python -B tools/gulch/audit_provenance.py
python -B tools/gulch/audit_provenance.py --reference-root 'D:\Battleground Research\Warsong Gulch'
```

## Qualification

The research archive distinguishes sampled ground, original structure faces,
visibility portals, authored collision and witnessed player travel. The retained
Classic route fit retains adapted rooms and chutes; the lowered Retail
graveyards are now source fitted. Curvature changes apparent scale and sightlines. New
props are composed to match the reference's visible character; their placement
is not an exhaustive one-for-one translation of all 2,007 Retail placements.
Procedural materials and the native renderer also differ from WoW's textures,
lighting and animation. These are visible parity limits, not cleared checks.

The visual pass does not change match timing, combat classes or flag admission.
The source archive still leaves some live barriers and Retail prop geometry
unverified. Physical controller use, other platforms and listening to audio need
separate evidence. Current implementation receipts and rendered comparisons live
under `out/warsong-visual-parity-20261117/`. The underground/upper-level follow-up
is recorded under `out/gulch-underground-upper-20261117/`.
The subsequent map-detail pass is recorded under `out/gulch-map-detail-20261117/`.
It adds carved woodland alcoves, graveyard planting and boundaries, camp stores,
hut interiors and rear trim, and detailed logging tools, winches and rigging.
The reference index retains the additional carved-prop, hut, mill and stockade
stills with their original source and hash metadata.

The [18 November source audit](reconstruction-audit.md) records the independent
orientation checks and subsequent corrections. It expands the metadata index to
302 hashed media records and 71 source records, with new dated exploration
stills, original WMO envelopes and source-fitted terrain/scenery tables. Native
and render receipts live in `out/gulch-reference-audit-20261118`.

The [finer-detail follow-up](fidelity-followup.md) keeps all 137 accepted tree
poses/scales while refining crown clusters, correcting the shallow stump cut
and datum, and dressing five camps and rear/roof details. Final evidence is in
`out/gulch-fidelity-followup-20261118`. It adds 44 separately qualified archive
observations and six dated stills; the archive now has 5,121 indexed records,
310 hashed media and 71 sources. The shared pickup recipes match Coppermere,
and native regression checks cover collection, buffs and regeneration in both.
