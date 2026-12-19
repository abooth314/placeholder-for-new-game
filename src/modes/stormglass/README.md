# Stormglass Reach

Choose **Battlefields → Stormglass Reach**, choose one of the six native classes and a team, or select **Watch the battle**. Aurora Ward and Cinder Accord each field 15 fighters. The shared controls menu includes **Activate / interact**. Stormglass supplies **B** when that action has no saved binding and B is free. Use **Tab** for the north-up map and **Esc** for the session menu, including **Return to title**.

## Rules and evidence

The mode uses Eye of the Storm's normal four-site proximity control and central flag delivery as its rules reference. The archived static reference is `12.1.5.70783`, normal map 566 (`NetherstormBG`, WDT FDID `788893`). The August 2026 normal recording supplies visible scoring events. Its match build is unverified, and the static reference pin makes no claim about the live build.

| Owned courts | 0 | 1 | 2 | 3 | 4 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Resources per two simulation seconds | 0 | 2 | 3 | 4 | 10* |
| Pennant delivery | — | 75* | 85* | 100 | 500* |

The target is 1500. `trace.retail-two-v-one` shows the two-second cadence and +3/+2. `trace.retail-final` shows +100 for a three-court delivery, subsequent +4 income and a 1498→1500 clamp. The starred entries use independently editable historical implementation candidates. `rules.hpp` owns the tables. The rules finish a tick after applying capture, delivery and simultaneous resource awards in that order. Both teams reaching the cap on that tick produces a draw. The match persists until the cap is reached or the player leaves or restarts.

The following values are Stormglass choices for behavior the archive leaves open.

| System | Native behavior |
| --- | --- |
| Starting rocks | 15 simulated seconds after joining or choosing Watch, both preparation bubbles release together. Each roster starts on a supported floating rock. Fighters leave its edge and fall to the field using native movement, jumping and landing; the scripted bots observe takeoff points and use the same jump command. |
| Occupation | Within 12.5 native metres and 3.1 m vertically of a court. Grounded fighters count, including mounted fighters. Sneak and Camouflage suppress contribution. Equal opposing populations stall the meter. A net advantage capped at four moves the meter from neutral to secure in 11 seconds at the cap. Pressure first reduces held control to neutral. A held but empty court keeps ownership. An empty neutral court's partial meter decays at 1/28 per second. |
| Claiming the pennant | Use Activate within 3.0 m, on foot and in sight of the pennant. Only one fighter can claim at once. Contact in the 3-second channel can interrupt it through health damage, a weapon or class action, loss of footing, 0.42 m movement or leaving interaction reach. Activate cancels your own channel. An interruption applies a 0.6-second retry delay. |
| Carry and delivery | Carrying reveals concealment and prevents mounting. Entering 3.9 m of an owned court while grounded delivers automatically. A team with zero courts may carry. A successful delivery replaces the pennant at the center after 8 seconds. |
| Drop and return | Activate drops the pennant on supported footing. Death drops it at the last supported carrier position. Either team may claim after 0.6 seconds. A drop returns to center after 15 seconds. A carrier who reaches the void death threshold resets the pennant immediately. |
| Void and resurrection | Native movement and projectile sweeps use solid cliff volumes and empty chasms. Falling below −125 m in the native chart kills through the normal actor lifecycle. A 25-second synchronized wave selects each fallen fighter's closest owned graveyard whose court has zero hostile participants, then the team's supported starting shelf if none qualifies. Revived fighters on that shelf use the launch route again. |
| Caches | Swiftness increases speed by 50% for 9 seconds (45-second replenishment). Renewal restores 40% health, 35% mana and 55% Stamina (35 seconds). Fury increases damage by 24% for 22 seconds (55 seconds). The touch radius is 1.45 m and simultaneous contacts use the stable actor order. |

## Geometry and art

The rebuilt map follows Eye of the Storm's normal Retail 12.1.5.70783 geometry.
The [reconstruction record](REBUILD.md) defines the accepted source, rejected
baseline, coordinate/scale transform, measured anchors and explicit native
access adaptations. The source flag defines the origin. A uniform 0.65 native
metres per source unit maps easting, northing and normal height into a Fermi
chart at curvature radius 256 m. The hyperboloid owns movement and distances.

The long floating landmass retains the surveyed relief, narrow central neck,
independently tilted side bridges, rear shelves and individual rock/overhang
poses. Lumen Archive recreates the round Mage Tower, four roof caps, lower room,
wood walk and furnished upper library. Shattercourt recreates Draenei Ruins'
broken tall shell and two separate huts. Saffron Spire recreates the slender
Blood Elf Tower and its low ring. Copperwake is an open Fel Reaver wreck field.
The normal graveyards and four functional pickup sites use separate measured
anchors. Boots, a healing orb and an armored fist identify their native effects.

All scenery uses editable project-authored primitive recipes and scalar
survey/placement inputs in this directory. The native construction has no
research-drive dependency. Original models, textures, maps and recordings stay
external as reference evidence. The reconstructed starting rocks and Mage's ordinary
upper stair are documented native adaptations. The spires, exterior roof,
bridge underside and void do not imply source-verified gameplay access.

The Stormglass faction policy delegates to the shared scripted tactics and
requests a four-tick decision interval during quiet activity. Native movement
continues between decisions. Carriers, active channels, an observed target or
hostile, and requested interactions, attacks, abilities, jumps or mounting
retain the normal one-tick request. A newly visible event can wait up to three
simulation ticks for the next quiet decision, plus any existing planning-budget delay.
The policy is editable content and does not change learned controllers.

[Provenance and removal inventory](provenance.json) records the layout,
structures, family recipes, individual placements, UI/icon and sound bindings,
shared dependencies and review flags. The game's overall name stays provisional.

## Verification and exclusion

The [follow-on fidelity/placement audit](FIDELITY.md) records the independent
source/name/heading checks, four corrected entrance orientations, paper-map
projection fix, home fallback correction and further procedural detail passes.

Build with `tools/build.ps1`. `tools/test.ps1` includes Stormglass when its CMake option is enabled. The focused native test executable also accepts `placement`, `geometry`, `rules`, `bot-cadence`, `opening`, `court-route-probe` or `bots` after the source-root argument. Run the installed executable with `--stormglass-diagnostic --user <isolated-profile> --output <task-directory> --no-vsync` for hidden native captures and a match receipt. Use a task directory under `out/`. The diagnostic uses generated input and a silent audio device.

Set `CURVED_BUILD_STORMGLASS=OFF` in the CMake cache and install into a fresh runtime directory to exclude the mode. CMake registers the driver, catalog path, procedural recipes, test target, mode documentation and notice as a unit. Shared terrain and catalog utilities can remain. The inventory lists the precise bindings and residual infrastructure for source removal.

For a smaller image set, set `CURVED_STORMGLASS_FOCUSED_CAPTURE=1` before the
diagnostic. It saves the starts, outward views, paper map, interiors and wreck
field; the receipt records all views and whether each image was saved.

Set `CURVED_STORMGLASS_CAMERA_CAPTURE=1` for the narrower player-camera check.
It renders each faction's ordinary third- and first-person views from the start
and from a supported edge fixture, records projected landmark positions, and
checks a physical camera-relative right strafe. Marked frames show projected
reference points even if terrain occludes them. Input is simulated; this is
not an OS mouse, keyboard or controller test.

For an uncapped, silent native performance diagnostic, set
`CURVED_STORMGLASS_PROFILE_SECONDS` to 2–60 before launching the diagnostic.
`CURVED_STORMGLASS_PROFILE_VIEW=moving` (the default) uses a possessed actor
with generated movement; `overview` watches the same full roster from above.
The receipt records frame, simulation and renderer timings, actual travel,
render resolution and GPU identity. These are generated-input profiles and
should be run without competing workloads when comparing performance.
Set `CURVED_STORMGLASS_PROFILE_CPU=1` for overlapping native CPU slices, or
`CURVED_STORMGLASS_PROFILE_NO_AI=1` for an AI-disabled control. The extra CPU
timers add overhead and do not add together cleanly.
