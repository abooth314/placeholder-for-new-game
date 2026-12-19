# Implementation status

## Class decisions

The Swordsman is the core sword-and-shield class. Lantern Maceguard and Road
Pikeman were retired from the authored roster.

The Arcanist places a visible proximity rune with Secondary. It arms after a
short delay and expires after 75 seconds. A hostile who steps onto the rune
triggers an arcane burst. A valid recast replaces the caster's previous rune.
Native capture runs on The Green March and Sunward Basin exercised keyboard
placement and detonation. The glyph followed slopes with about 0.85 m and
1.09 m of rise across its footprint. Captures and receipts are under
`out/rune-pass/final/`. Audio was routed to the silent test device.

### Playable class abilities

- **Cleric.** Radiance is one aimed primary cast. A wounded living ally receives
  22 base healing, and a hostile receives a 10-damage bolt from the staff gem.
  Both uses share mana and recovery. The reticle distinguishes the targets.
  Secondary casts Ward on an aimed ally or the Cleric. The visible shell
  absorbs 27.5 hostile damage for up to six seconds and breaks on depletion.
- **Oathkeeper.** Heavy armor and an aimed overhead hammer. Secondary casts
  Judgment, a short-range burst of holy light that damages and slows one enemy.
- **Infiltrator.** Primary alternates between two blades. Sneak trades movement
  speed for quieter footfalls. Each
  observer can be unaware, suspicious or alert. Sight and sound build
  awareness, and guards investigate last known positions and warn nearby
  allies. A directional meter points toward the enemy closest to detecting
  you. The short blade deals a 3× opening strike against an unaware target.

`assets/core/classes.json` binds the new bodies and weapons through `pose_art`,
`offhand_visual` and `melee_visual`. The `sneak` capability owns the stealth
rules. `hostile_damage` composes the dual-use `core:mend` attack.
The Cleric uses the native `staff_cast_pose` gem position. `ActorTrack` reads
`Actor::sneaking` to blend `ActorMotion::crouch` into the authored rig.

The class diagnostic captures the aimed hammer, Radiance healing and damage,
Ward, an undetected opening strike, the two successive Infiltrator attacks
and Judgment's aim, impact and slow.

## Bench landings and straight running

Village-house bench seats and tables publish walkable tops. The player can
land on the seat, move along it and walk off into a swept fall. An obstruction
that stops descent also stops accumulated fall speed. Native regressions
cover reversing at the lip, releasing a slow walk-off and real fall damage.

Possessed camera yaw and held input carry their heading along the ground.
The movement diagnostic used the same keyboard sequence in both geometries.
It retained all 115 health after the bench jump and walk-off and held a
straight sprint for 24.26 m in hyperbolic mode and 24.33 m in spherical mode.
The six captures and native movement reports for each mode are under
`out/movement-fixes/native/`. The tests used scripted input and a silent audio
device. Physical controller feel and live listening remain unverified.

## Combat feel and aiming

Sword readiness, one buffered press, directional hit recoil, timed shield
counters and stamina guard breaks use the native action clock. A grounded
sprint can carry a narrow thrust through a passage where a broad cut catches
stone. Nearby melee AI looks for a side lane when an ally occupies the front.

Bow draws settle at full draw across render subframes. A short draw trades
arrow speed, range and damage for a quicker release. Catapults hold a loaded
stone until release, preview the first native collision and retain the load
when the aim is inside 8 m. The first-person arm sits to the side of the aim
line. Arcane bolts scale with charge and affordable mana. Clerics can Ward or
Mend marked allies.

The production renderer captured sixteen frames under
`out/combat-refinement/verified-render/`. The receipt records legal and
too-close catapult aim, a charged release, Ward, Mend and a timed block.
Verification uses scripted native input and synthesized audio event delivery.
Physical controller feel and listening remain open.

## Hollow Moor and combat presentation

Hollow Moor is the third battlefield. Its graveyards, moving low fog, crescent
moon, animated bats and spiders, wisps and procedural bell sound are authored
with the scene. Jack-o'-lanterns and mounted torches each have a flickering
light. A cold hanging lantern and carved funerary figures mark the distant
burial chamber. The terrain mesh has three real apertures. The upper surface
remains walkable over two buried branches, both of which reach that chamber and
its mausoleum exit. The native fixture travels both branches at 30, 48 and
100 m curvature and exercises clearance, jumps, projectile travel and AI pursuit.

The two existing battlefields have smoother rolling terrain and keeps moved
onto an outer ring. Assault and scouting companies share route legs, stage
reinforcements and pick passing places when obstructed. A blocked step can
reverse to its last supported point. Native perception tests cover sight
blocked by castle walls and the crypt roof, and abandoning
a visible enemy that would require a long route around a river.

The right-hand sword uses a timed, obstructed physical blade sweep. The bow
uses hold, draw and release; secondary zooms while drawing or raises a shield.
Passive shields also intercept blade and arrow contacts. First person uses
separate animated equipment; the HUD samples FPS every 750 ms and shows
distance-sensitive health bars and applied combat numbers. Stereo voices use
native distance, panning and ear delay. Contact shadows use a bounded
instanced tangent pass.

Production renderer captures are in `out/combat-pass/moor-funerary/rendered`
and `out/combat-pass/arms-funerary/rendered`. The structure and frontier captures
are in `out/combat-pass/structure-accepted/rendered` and
`out/combat-pass/frontier-accepted/rendered`. The native test receipt is
`out/combat-pass/funerary-tests/junit.xml`. A separate capacity smoke populated
384 actors.

At 1440x900 with VSync off on the RTX 4090 Laptop GPU, two 30-second 160-actor
profiles kept 29.8 seconds of simulation and dropped no catch-up steps.
Three Crossings moved the possessed actor and camera, averaged 695 FPS, and
measured 10.73 ms frame p99 and 13.95 ms tick p99. Hollow Moor's camera stayed
stationary because its scripted input was captured; the battle still produced
44 projectile hits and 411 audio events. It averaged 548 FPS, with 12.56 ms
frame p99 and 16.56 ms tick p99. Neither simulation had a tick over 20 ms;
cold graphics stalls remain in the frame data. See
`out/combat-pass/{crossings-160,moor-160}/rendered/report.json`. These checks
do not replace physical controller or human listening verification.

## November 10 frontier and combat pass

Both shipped maps now have four times the old intrinsic ground disk area.
At the default 48 m curvature this is a playable radius of 145.33 m and
135,331 m² of ground before accounting for water or structures. Radial terrain
samples keep the outer ground usable; the original inner navigation grid
preserves narrow approaches. Three Crossings has 21 bridges, and both maps
have five frontier waystations with furnished rooms, two staircases and upper
balconies. The tactical atlas marks waystations and can focus the new ground.

Companies share short patrol legs, visit points beyond the former rim and
can detour to a different crossing. Cold AI route searches yield between
fixed steps; short direct moves keep their own admission queue, and automatic
reinforcements are staggered across ticks. Static reachability and body
clearance still govern movement.

Character controls include stamina and hold-to-sprint on Left Shift or L3.
The console supports direct `setpos` and relative `modpos` coordinates,
writable morale and pool values, jump/sprint tuning and combat multipliers.
Armor and damage types change matchups and impact cues. Arcane bolts keep
their launch aim on a native geodesic; all projectile families still collide
with bodies and structures. See CONSOLE.md and SIMULATION.md for the controls
and matchup table.

All 32 native test groups passed (`out/frontier-pass/verified-tests/junit.xml`).
The frontier test covers the area ratio at multiple curvatures, an actual
outer bridge crossing, a walk through both hall floors and a second exit,
patrol arrivals, bounded searches, stamina recovery, material damage/sound
events and constant speed geodesic flight. The original narrow river route
also passes on the expanded map. The three rendered diagnostics passed and
the overview, interiors, balcony and stamina HUD were visually inspected.
Their receipts and screenshots are under `out/frontier-pass/frontier-captures`,
`character-captures` and `structure-captures`.

Thirty-second Windows client profiles at 1440x900, VSync off, on the RTX 4090
Laptop GPU. The two Three Crossings 160-actor runs both enabled native timing
and moved the camera and possessed actor. Battlefield layout, route choices
and combat changed between the before/after builds.

| Run | Tick p99 | Frame p99 | Simulation seconds | Outer patrol arrivals |
| --- | ---: | ---: | ---: | ---: |
| Before: Three Crossings, 160 | 79.61 ms | 18.69 ms | 27.03 | — |
| Expanded: Three Crossings, 160 | 14.49 ms | 10.97 ms | 29.23 | 18 |
| Expanded: Green March, 160 | 13.19 ms | 9.53 ms | 29.57 | 22 |
| Expanded: Three Crossings, 240 Watch | 21.35 ms | 18.81 ms | 29.57 | 17 |

The baseline is `out/perf-stutter-20261109/area-combat-before-map1`; the new
reports are `out/frontier-pass/three-crossings-160`, `green-march-160` and
`three-crossings-240`. None of the expanded runs dropped catch-up steps or
had a simulation tick above 24 ms. The render traces still show cold graphics
stalls in the first five frames and additional early frame stalls in the
160-actor Three Crossings run, mostly in buffer swap. One, four and one
generated routes respectively failed in the expanded runs; none were still
failed at the end. The runs verified a WASAPI stream and played synthesized
events. Human listening, physical controllers, other platforms and longer
soaks are unverified.

## Earlier November 10 performance and stability qualification

All 31 native test groups pass in
`out/polish-20261109/final-native-tests/junit.xml`. The structure group includes
57,571 assertions covering real traversed routes, both 240-unit connected
deployments, caster ridge pursuit, collision/query budgets, small upward/downward
steps, interrupted transitions and floor destruction. A separate 240-actor,
300-tick support replay found no unsupported unowned transition or false positive
support memo. Exact manual unreachable commands still fail and retain accounting.

Measured renderer: **NVIDIA GeForce RTX 4090 Laptop GPU/PCIe/SSE2**, NVIDIA 610.88.
This is the laptop adapter, not a desktop 4090. Detailed GPU scene timings and
exact executable hashes/arguments are retained with each run. Native inner CPU
clocks are opt-in; ordinary runs retain work counters and whole-tick timings.

The moving-camera matrix at `out/perf-stutter-20261109/qualified-01-matrix.json`
measured real native actor and camera travel, detailed graphics, VSync off and
simulation speed 1. These are average real-time FPS, not reciprocal median frame
times or the deterministic capture diagnostic's rate:

| Scenario | Resolution | Population | Average FPS |
| --- | --- | --- | --- |
| Green March, moving third person | 1440x900 | 160 | 445.6 |
| Green March, moving first person | 2560x1494 | 160 | 452.8 |
| Three Crossings, moving third person | 2560x1494 | 160 | 371.6 |
| Green March, Watch stress | 1440x900 | 240 | 154.6 |
| Three Crossings, Watch stress | 1440x900 | 240 | 94.3 |
| Three Crossings, maximum-budget stress | 1440x900 | 384 | 6.0 |

That matrix precedes the final caster-goal correction. Its unchanged hardware,
mode and command receipts remain intact. The final Three Crossings retest at
`out/perf-stutter-20261109/final-river-screen-map1` measured **372.0 FPS** with
160 units at 2560x1494, 27.27 simulation seconds over 30.04 wall seconds,
14.71/18.04 ms p95/p99 frame times, and two path failures (none active at end).
The 400 FPS goal is therefore achieved in the measured normal open-map cases,
not across every map/population or every frame. Cold navigation work still causes
spikes and wall-time clamping; heavy populations are not performance-qualified.

The major fixes include exact-position/revision support proofs, retained native
step targets, physical crowd escape, connected ground spawn/goal admission,
indexed candidate reuse, per-search/per-edge native metric reuse, bounded native
body snapshots, canonical height-only terrain evaluation and domain ThinLTO.
The lost-step reproduction at tick 25 is documented under
`out/perf-stutter-20261109/support-proof-replay.txt`; the fixed 300-tick replay is
`support-proof-replay-terrain-ipo-300.txt` in that directory.

The optional GPU FP64 terrain transform passed 30 scene-only CPU/GPU framebuffer
pairs across both maps, curvature 30/48/100 and near/first/third/maximum camera
views: byte-identical RGB, unchanged world digests and draw counts. Its numeric
and framebuffer receipts are in
`out/perf-stutter-20261109/terrain-gpu-parity-native-fp64-r2`. Eight additional
full UI captures matched the CPU path outside the FPS panel, with all seven
native polish checks passing, in `terrain-fp64-parity-01`. GPU terrain uploads
once and then updates double camera uniforms; CPU double rebasing remains a
tested fallback. Actual frames were inspected for menu/console readability.

Known remaining case: a radius-1.2 catapult can receive a generated destination
on a narrow dry strip between a castle wall and a river. Its nearby bridge is
physically traversable; access to that exact strip is not established. The
unregistered `river-heavy` diagnostic and `river-heavy-control.txt` retain the
reproduction. No route-success workaround or failure-counter relaxation was
applied. Physical controller feel, human listening, other platforms and long
soaks still require their own qualification.

## Earlier scaling, character and structures pass

The battlefield now has five kingdoms: Iron, Ashen, Verdant, Sunward and Violet.
Each has its own castle and spawning statistics in a pentagonal layout. Both
maps extend to a 90 m playable radius, with level castle/structure foundations
and usable approaches. Diplomacy, presets, quotas, console faction validation
and interface panels share the same five-team contract.

The interface uses readable resolution-aware text and a persisted Text size
setting. Menu actions stay reachable while setup scrolls; compact windows put
secondary actions in a row. The console leaves the world visible for native
click targeting of actors, trees, castles and other positioned RefIds. Its
validated command subset, aliases and capability limitations are in CONSOLE.md.
`player` follows the currently possessed body across transfer and respawn.

Character mode starts a normal body at its home castle, backpedals relative to
look direction, supports F1 first person, and respawns after five simulation
seconds. Space jumps; F6 pauses. Controller A jumps while possessed; B/Start
opens or closes menus. Focus/Y and stick clicks preserve possession. A visible
upper-right FPS/frame-time counter accompanies gameplay and menus. Jump-capable bodies can clear low cover and
land on the courtyard's stone tiers. Native gravity, air control, body/ceiling
collision and fall damage own the outcome. Catapults cannot jump. Orbit cameras
stop against solid structures and hide the player's mesh at close clearance.
RT/left mouse swings or shoots without requiring target selection; misses,
obstruction, cooldowns and caster costs remain native. The free camera has a
terrain clearance guard, and Escape opens the menu without releasing a body.

Mana is authored only for casters. Clerics and arcanists pay for successful
casts and regenerate more slowly immediately after casting; martial bodies and
siege equipment have no pool. Source-owned values and console restoreav use
the same validated lifecycle. Healing publishes a visible ribbon/pulse/ring;
magic has a separate editable procedural bolt recipe.

Seeded trees vary recipe, scale and yaw. Larger castles have gates, courtyards,
hallways, stairs, upper halls and battlements. Watchtowers and wayhouses have
stacked floors; courtyard ruins provide jumpable cover and raised firing
positions. Authored solid roofs, walls and bridge rails block bodies and every
projectile type. Arrows lodge visibly, stones leave fragments and magic
dissipates. Death snapshots fall and settle before sinking away. Synthesized
effects use short noise/inharmonic strikes rather than long musical sweeps.

Actor and static-structure broad phases gather nearby candidates before native
body, support and projectile checks. Exact support solves have cheap footprint
rejects. Route endpoints are admitted to clear supports, static paths/edges
are reused and transient crowd blockage does not force full replanning.

## Earlier November 9 playability foundation

The native game now starts at a main menu with battlefield/kingdom/role choice,
Watch the war, Play as character, resume/restart and quit. Joining uses an existing
compatible actor or a validated native spawn and the normal possession path.
Escape or F4 opens the menu. F10 opens the feedback form. Backtick opens a dedicated console with help, live
stats/catalog discovery, bounded output and Up/Down command history. Both pause
simulation accumulation and capture world input. T cycles units/targets.

SDL gamepad input supports hot plug/unplug, radial stick dead zones, camera and
possessed-unit movement, native abilities, unit cycling, focus, pause and menu
navigation. Old 19-action schema-1 settings retain their custom keys. Physical
controller verification remains outstanding; the virtual-device test covers
the production adapter, drift, diagonal bounds, trigger/buttons, held edges,
captured input and unplug cleanup.

Procedural animation now has velocity-weighted walking, arm counter-motion,
body bob, identity-varied idle breathing and composition-specific attack motion.
Damage tint and successful attacks use separate timers. GPU normals follow
part rotation; simulation remains the authority for attack results.

Current evidence is under out/validation/20261109-gameplay. The earlier binary
hash, long profiles and nine-capture receipts below are historical foundation
evidence. They do not identify this changed binary. The current native diagnostic
adds main-menu, compact-menu and dedicated-console captures (12 total).

Working title only: Curved Earth / curved-world prototype. Repository and Git
root remain placeholder-for-new-game. CMake project metadata is 0.1.0; this
project does not yet use a numbered-release workflow or published release tags.
Source, authored content, tools, documentation and notices belong in Git.
Downloaded tools/dependencies, distributions, generated validation and personal
settings remain local and ignored. Publishing requires explicit owner approval.

Launch the current source with Playtest_Prototype.bat (private incremental build),
or open the existing distribution with Launch_Prototype.bat / dist/curved_world.exe
from any working directory. Build with tools/build.ps1; test with tools/test.ps1.
BUILD_WORKFLOW.md documents the Mandelrift V2 compilation/playtest adaptation.
The supported path is Windows x64, free LLVM/MinGW, Ninja and CMake; no Visual Studio is used.
All downloads, generated output and evidence stay in this project.

Default controls: WASD move view/unit, wheel zoom, right-drag orbit/look, Q/E
rotate, Space jump, F6 pause, F focus, O overhead, V free flight, R/C rise/drop, M maps,
K diplomacy, Tab tactical map, F2 council, G inspector, H help. Select a unit and P possesses or
releases it. Left mouse/X uses its compatible native attack/healing capability.
Bindings are editable; the UI displays current bindings. World input is captured
by modals, text fields and rebinding. Settings persist in user/settings.json.

| Reference feature / requested addition | Current native status |
| --- | --- |
| Authoritative Lorentz H³, normal-lifted terrain, physical surface movement, real orbit/free camera | Implemented; finite sampled navigation and tessellation approximations are explicit |
| Five factions, outgoing enemy/neutral/ally, mirrored edits and presets | Implemented, including cached targets and projectile impact eligibility |
| Open map plus constrained waterways/bridges | Implemented as Green March and Three Crossings; recipes are native interpretations, not all twelve HTML map ports |
| Autonomous companies, allies changing retreat/advance, formation depth, reinforcements | Implemented; modest tactics and local separation |
| Melee, ranged projectiles, healing and siege | Implemented through data-defined native primitives |
| Unit possession and return to AI | Implemented for every current actor composition; retains health, equipment, values and native cooldown/lifecycle |
| BaseId/RefId/generation/world epoch; source-owned modifiers | Implemented and independently tested |
| Built-in/external validated pipeline, enabled mod, meaningful Lua policy and authored exception | Implemented; the Wardens sample supplies reusable mod recipes and policy |
| Procedural solid soldiers, bows/shields/staves/catapults, trees, houses, castles, bridge rails and tethered horses | Implemented recipes; appearance/animations remain prototype quality |
| Synthesized combat effects, ambience, intrinsic audio panning and voice bounds | Implemented; device and buffer evidence distinguished from listening |
| Selection, stats, atlas, maps, diplomacy, council, spawn, pause/speed, console/native inspector, settings | Implemented; compact UI refinements included |
| Eight-class parity (spear, mounted charge, battlemage, champion), ten further maps | Deferred; no claim of full HTML parity |
| Shield effects, advanced flanking/screens | Deferred or partial; guard/flank intents exist |
| Unit bodies, authored solid props, stacked supports and projectile obstruction | Implemented with indexed native shape approximations; decorative-only parts remain non-solid |
| Frame counter, GPU identity and scene GPU timings | Implemented; bounded asynchronous scene queries, with separate CPU/frame/simulation receipts |
| Shadows, rich icons, sophisticated LOD, adaptive resolution, full visual parity | Deferred; simple lighting/fog and explicit detail switch |
| Gamepad input | Implemented; virtual-device evidence, physical-device qualification pending |
| Other operating systems, multiplayer, save-game format, campaign/economy | Deferred / outside this milestone |

The implementation includes executable mathematical/domain tests and
presentation/input/settings/console tests. Native diagnostics render populated
battles, selection/possession, free flight, crossing terrain, diplomacy and
inspection, resize to 960x640 and recreate the graphics context. Evidence and
the measured profile are indexed below.

## Historical foundation validation and evidence

Profiled distribution binary SHA-256:
303b1fb16d8cda6092bc10028dfc97ba06e70c0ebaab00e698c21eedeb4bcdbe.
Catalog fingerprint: e92f9832af920f8f. Measurements below use this game binary;
build/workflow and documentation changes do not imply native recompilation.

- out/validation/final-tests/junit.xml (also accepted/tests/junit.xml): all 18 required CTest groups passed,
  none disabled/skipped/missing. Geometry includes independently known distances,
  near/far/high-curvature cases, transport and isometries. Domain checks cover
  actual bridge traversal, spatial coverage, all four combat roles, identities,
  modifiers, diplomacy including arrows in flight, allied strength decisions,
  Lua/mod validation, possession/release/death, replay and bounded cleanup.
- out/validation/current/rendered: native diagnostics and nine framebuffer
  captures covering battle, selection, external Warden possession, free flight,
  crossings, directional diplomacy, inspector, compact 960x640 layout and GL
  context recreation. Settings and captured-input consumers are exercised too.
  BMPs are losslessly converted/checked by tools/review-captures.ps1; actual PNGs
  were inspected. Possession/compact/crossings scenes have readable controls.
- Direct native-window review exercised selection/possession, pause/resume,
  unit movement input, directional diplomacy UI and free-camera transfer, then
  closed the application. Controlled tests supply exact attack/heal assertions;
  manual key delivery alone is not evidence of a successful shot.
- out/validation/current/Portable build [Omega] with spaces: standalone launch
  from a different working directory and Unicode/spaced path, without compiler
  paths in PATH; external mod, assets, screenshot/report and audio stream loaded.
  The actual directory uses the Greek Omega character.
- out/validation/current/hardware.json and profile-open / profile-crossings:
  two 30-second real-time populated native battle profiles, described below.
- out/workflow-tests and out/workflow-validation-*.log: build/playtest fixtures
  and retained failure evidence. tools/test-build-workflow.ps1 verifies the
  production wrappers against actual compiler outputs. out/playtest contains
  the independently compiled source-copy runtime, manifests and launch receipts.
- out/playtest/verification.json: the full copied-source game built and ran its
  nine-capture native diagnostic successfully. A second unchanged preparation
  reused the verified bundle with all 318 native object timestamps unchanged.
  Its independently linked executable hash is recorded there (it differs from
  the profiled distribution build); no cross-build binary identity is promised.
- out/playtest/content-update-verification.json: updating this evidence index
  refreshed the full-game bundle without rewriting native objects/executable.
- out/invalid-mod-validation-final.log and out/validation/invalid-mod-d786f569:
  a deliberately unresolved external attack link failed at native startup with
  exit 1 and a persisted error identifying definitions.json and its owning unit.
- out/packages/package.json and out/packages/verification.json: portable ZIP
  identity, extracted-file verification and native launch receipt.

Audio: the current validation opened the native WASAPI device, generated stream
frames and played queued synth events. Voice priority/capping is exercised
(peak 24 voices in the profiles); lower-priority events are deliberately dropped
under load. An earlier WASAPI open failed and the implemented DirectSound
fallback was exercised in earlier evidence. Neither device/stream success nor
the saved synthesized-battlefield.wav means the agent listened to the audio.

Hardware: i9-13980HX, RTX 4090 Laptop GPU, Windows 11 Pro 10.0.26200, NVIDIA
610.88. Both maps: seed 8147, L=48 m, 1440x900, detailed renderer, vsync off,
1x speed, fixed 1/30 s simulation, population cap 240 and initial peak 240 actors.
Casualties/reinforcements continue normally; 240 is not a constant survivor count.

| Map / 30-second observation | Frame ms p50 / p95 / p99 | Simulation tick ms p50 / p95 / p99 | Peak working set |
| --- | --- | --- | --- |
| Green March | 1.47 / 3.93 / 14.31 | 7.20 / 22.34 / 25.99 | 146.7 MiB |
| Three Crossings | 1.56 / 7.70 / 18.13 | 8.07 / 22.21 / 24.68 | 150.2 MiB |

Both profiles reported zero path/Lua errors and zero dropped catch-up steps.
Wall-time clamping was 0.182 s / 0.171 s respectively; simulated time was 29.8 s.
GPU timing is unavailable. These are measurements on one laptop, not a 4K/240 FPS
target, worst-case benchmark or other-platform performance guarantee.

Failures remain in out rather than being erased: initial disconnected bridge
ramps / isolated navigation goals, an initial native audio failure, Unicode
screenshot path conversion, and Windows PowerShell logging/notice-copy issues
were fixed and their affected checks rerun. The final native validation was
rerun after the user's Norton exclusion change. No security settings were
changed by the implementation scripts.

Known practical limits: finite sampled terrain; local-body separation rather
than full rigid-body collision; decorative prop intersections/camera occlusion;
ordered attacks rather than simultaneous damage; no unrestricted modding of
new primitives; no cross-build/platform bitwise replay promise. Procedural audio
has native device/stream evidence but has not been listened to by the agent.

Next development step after this foundation: improve finite-radius obstacle
navigation and company screening around bridge approaches, then add a native
mounted/charge composition and its procedural horse animation. Keep that slice
bounded and validate its geometry, controller transfer and actual rendered use.
