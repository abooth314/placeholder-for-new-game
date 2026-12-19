# Saltwake Strait

Local survey-guided procedural reconstruction of World of Warcraft's Isle of
Conquest. Internal `saltwake:strait` identifiers are retained from the handoff.
The fidelity target is the Retail 12.1.5.70783 survey. See `survey.json` for the
source-to-native Fermi mapping and `provenance.json` for derivation/removal.

The mode uses native simulation, procedural recipes and synthesized sounds.
The removable reference archive is used only by the optional authoring tool.
Neither the build nor the runtime loads it.

The playable layout uses a yard-calibrated 0.9144 m per source unit: 4.15636
times the former linear size and about 17.28 times its ground area. Retained
numeric attachments and procedural recipes keep their original .22 authoring
basis, converted once at the battlefield boundary together with the curvature
radius (4256.11636 m). Humanoid dimensions and movement speeds retain physical
gameplay values. Ground-vehicle widths are fitted independently to pinned client
mesh envelopes and display scales, with larger native body capsules and boarding
clearance. The eight-landmark audit differs by at most
0.5063% from the scaled source plan. The expanded 28-anchor, 378-pair audit
remains within 0.78%. Horde belongs
in the north and Alliance in the south; their actual roster/ownership bindings
are checked separately from map art. Distinct banners and graveyards retain
their own qualified source anchors. See `docs/isle-of-conquest/FIDELITY.md`.
Keep walls use 40 surveyed placements;
headquarters, industry buildings and coastal prison structures have distinct
procedural plans, native floors and enclosure volumes. The smallest doors and
low ceilings receive limited adaptations for the native actor's headroom.
See `docs/isle-of-conquest/SCALE-20261124.md` for absolute measurements and the
Workshop bay/vehicle apron, and `RECONSTRUCTION.md` for the fitting limits.

The further detail pass preserves those anchor distances and adds 39 independently
authored furnishing recipes fitted to selected source attachments. Docks rooms
use measured aft/hold bounds, the Horde gunship has its lowered covered crew
floor, and the Refinery has layered work decks and an open well. Background
terrain now reaches the retained offshore contours. The sharper battle map uses
the same native terrain and projection as its markers. Unsupported source tilts,
native headroom/access adaptations and omitted furnishings remain explicit in
the survey and detail audit.

The 2026-11-20 continuation adds faction-specific gate silhouettes and
breach-state collision, interior timber/metal detailing, procedural scenery
accents, vehicle projectile art and individual synthesized launch cues. See
`docs/isle-of-conquest/FIDELITY.md` for its source and approximation limits.

Choose **Battlefields → Saltwake Strait**. Activate interacts with banners,
supplies, vehicles, cannons and portals. Opening and full capture are distinct.
Defeat a commander after breaching an exterior gate, or exhaust reinforcements.

Autonomous Complex v1 chooses its own objectives, movement, interactions and
weapon controls. Its native object view includes all banners and gates,
commander landmarks, Seaforium supplies, visible vehicle/seat availability and
mobility, sally portals and Hangar boarding access. An interaction revalidates
the selected object's live identity, ownership, reach and sight; it cannot
substitute a nearby free seat. Seaforium retains its Activate interaction.
The adapter does not board a vehicle or fire at a gate on this model's behalf.
Boarding retains the field pilot's policy identity and gives the vehicle or
weapon station ordinary native control. Local movement works on the moving
airship deck, which is excluded from the static route graph. Attached cannon
aim follows the model's facing independently of its moving parent. Other bot
models keep the existing native policy.

Current implementation and validation are in progress. Live-server unknowns
remain explicitly provisional: resource cap/phase, exact health/damage/scaling,
respawn and interaction details, transport spline/timing, boundary enforcement
and simultaneous terminal events. The prototype uses 400 starting reserves,
50 per gate, 20-second resource ticks, 8-second opening and 60-second capture.
The first two have dated/observed support; the latter timings retain the archive's
different observation, client-table and historical implementation evidence.

Disable this complete mode with `CURVED_BUILD_SALTWAKE=OFF` in a fresh runtime
installation. Do not overlay an old installation when checking exclusion.
No public source-code license or clearance for reference resemblance is assigned.
