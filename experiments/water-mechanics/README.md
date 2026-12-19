# Water mechanics workshop

Historical standalone prototype. The live implementation is now documented in
`docs/SWIMMING.md` and uses a single polar AI input and ten-times breath refill.
The files below retain the original isolated workshop design for comparison.

A standalone C++20 design and executable preview for swimming, breath, water
entry, screen feedback, and future AI support in the curved-world prototype.
The live game's targets, actors, movement, shaders, input bindings, model
layouts, checkpoints, maps, and saved profiles do not import this experiment.

## Try the preview

From the prototype repository, run `experiments/water-mechanics/Preview.bat`,
or run the built `out/water-workshop/build/water_workshop.exe`. The packaged
preview can run directly beside its three bundled LLVM/MinGW runtime DLLs.
No game installation, server, account, downloads, or audio device is needed.

| Control | Action |
| --- | --- |
| WASD | Move relative to facing; normalize combined swim inputs |
| Space / C | Ascend / descend in water |
| Right mouse drag; arrow left/right | Look / turn |
| Q / E | Tilt facing down / up; forward motion follows pitch underwater |
| 1 / 2 / 3 / 4 | Wade / surface / underwater / critical air |
| 5 / 6 / 7 | Deep fall / shallow fall / water-walking fall |
| 8 / 9 / 0 | Air pocket / AI surfacing rehearsal / optional fatigue |
| T | Detach the camera above water while the character stays underwater |
| P | Toggle applying the optional AI advice inside this preview |
| M | Reduced motion: remove distortion, animated bubbles and damage flashes |
| R / Tab / Esc | Reset current scenario / pause / close |

The scene is a procedural pond with decorative ruins. Its analytic pond
adapter is deliberately small. The game must supply its real full-body,
terrain, structure, and water-volume sweeps during a later integration.
The preview publishes audio cue/mix values but has no sound playback.

## Movement design

These values are editable gameplay choices for a WoW-like feel. Units are
physical metres and simulation seconds. `Rules`, `Body`, and `Capabilities`
are the only tuning inputs; behavior depends on capabilities, not class names.

| State | Default behavior |
| --- | --- |
| Dry | Return ordinary on-foot motion to the movement owner |
| Wade | Gradually reduce speed toward 75% as feet enter deeper water |
| Swim entry | Feet depth reaches 65% of body height; 1.17 m for the 1.8 m test body |
| Swim exit | Feet depth falls below 50% of body height; 0.90 m for the test body |
| Surface swim | Hold the mouth about 0.12 m above the surface; upward input stays at the surface |
| Underwater | Neutral buoyancy, 3D pitch steering, explicit ascend/descend |
| Swim speed | 67.5% of unmounted running speed; 4.725 m/s for a 7 m/s runner |
| Backward swim | 70% of the forward swim speed |
| Diagonal swim | Normalize the combined 3D propulsion vector |
| Currents | Add an independently bounded physical tangent; default limit 6 m/s |
| Cannot swim | No swim propulsion; sink at 0.8 m/s and use normal breath rules |
| Water walk | Support feet at the surface; deliberate dive requests release of the effect |

Land sprint and ordinary mount bonuses do not multiply the swim cap.
`Capabilities::run_speed` is the actor's unmounted on-foot value; swim buffs and
aquatic forms/mounts use the explicit `swim_multiplier`. No swimming stamina
cost is imposed by this design. Dry sprint, shore jumping and step admission
remain the existing movement owner's responsibility.

`propose_motion` returns a physical tangent vector at a native `h3::Vec`
position. It uses `Space::frame`, `project`, and the active geometry. The
preview advances native points with `Space::exp`. No chart-coordinate
subtraction is used for velocity or route distance. Hyperbolic, spherical,
and flat modes are exercised in the domain tests.

The two swim thresholds prevent shore flicker. A separate 4 cm hysteresis
around the mouth prevents tiny surface movements from alternating breath loss
and recovery. Visual ripples should not change the authoritative volume every
frame. Surface buoyancy only captures swimmers near the surface; underwater
characters can remain still at depth. Diving releases the surface hold.

## Breath, drowning, and optional fatigue

Three distinct samples have distinct responsibilities:

1. The full body and feet determine wading, swimming and support.
2. The mouth's containing volume determines air access.
3. The camera's containing volume determines underwater presentation.

A third-person camera above water cannot refill a submerged character's
breath. A submerged camera cannot consume an above-water character's breath.
An authored dry air pocket can refill the character while their body remains
underwater. A dry cave below a water column's bed must remain dry; the caller
must identify the actual containing water/air volume and region.

| Setting | Default |
| --- | --- |
| Breath capacity | 180 seconds |
| Recovery in air or an air pocket | 5 seconds of breath per simulation second |
| Low / critical warnings | 25% / 10% remaining |
| Drowning | Once breath is exhausted, 10% maximum health each elapsed second |
| First damage tick | One full damage interval after breath reaches zero |
| Water breathing | Prevent breath loss and refill the meter; no drowning damage |
| Fatigue | Disabled by default; requires an explicit authored region |
| Enabled fatigue capacity / recovery | 60 seconds / 10 seconds recovered per second |
| Enabled fatigue damage | 10% maximum health each second after exhaustion |

Fatigue is independent of mouth submersion, water breathing and water walking.
It must not be inferred from pond depth. It can support an ocean boundary in
a later map without penalizing ordinary deep-water exploration.

`advance_breath` owns timers and emits damage as a fraction of maximum health;
the simulation owner applies that amount using an environmental damage cause.
Armor, shields, hostile hit credit and combat entry should not intercept it.
Use the fixed simulation delta, pause with the simulation, reset on respawn,
and retain partial breath across controller transfers. Dead actors do not
continue consuming breath. Arbitrarily splitting elapsed time yields the same
damage count. Presentation never advances either timer.

## Water landings

Resolve the earliest swept water-surface crossing on a descending flight.
Before cancelling a fall, establish all of the following:

- The body actually crossed a real, contiguous water volume.
- No bridge, bank, roof, rock or other solid was hit first.
- Water walking is inactive at the crossing.
- The actual plunge lane has a verified full-body sweep, including horizontal
  momentum and capsule radius; a single water-depth lookup is insufficient.
- Both water depth and swept descent clearance meet the required depth.

The default arcade braking policy is:

```text
plunge_distance = downward_speed^2 / (2 * 180 m/s^2)
required_depth = max(2.0 m, plunge_distance + 0.35 m)
```

At the game's current 30 m/s terminal fall speed this requires 2.85 m of clear
water. At 20 m/s it requires the 2.0 m minimum. These are tunable design values.

`resolve_entry` returns `Caught` only after the proof succeeds: clear the fall
history, remove the descent speed, accept the swept plunge, then transfer to
ordinary swim/buoyancy handling. Deep water then eliminates this fall's damage.
Shallow, obstructed or unverified entries retain the incoming fall speed and
fall history so the existing solid landing can deal ordinary damage. With
water walking active, the surface is an ordinary impact surface.

Cancellation applies to one fall only. Leaving the water and falling again
starts a new fall. A later solid collision, drowning, or unrelated damage is
still processed. A wet acoustic material and proximity to water grant no
immunity. High-speed crossings must be ordered by sweep time even when one
simulation step reaches both water and the bottom.

## AI interface and future learning

`ai.hpp` implements a separate schema with **20 own-state features**:
swimming, wet mouth, breath fraction, water breathing, swim capability, water
walking, feet/mouth/water depth, swim speed ratio, three current components,
known-air-route mask/time/margin/age, fatigue fraction/region, and whether
breath is actually being held. Values are finite and normalized. Unknown air
routes keep their mask and related values at zero.

Visible contacts expose only four public values: known, swimming, submerged
mouth, and water walking. Hidden contacts have a zero mask and zero data.
Enemy breath capacity, remaining breath, hidden route knowledge and exact
underwater depth are not exposed. A later perception adapter should retain
the current game's sight rules and age any remembered observations.

`assess_route` prices verified legs using intrinsic physical length, swim speed,
and along/across-route currents. Cross currents consume propulsion before
along-route progress. Impossible currents, unsupported swimmers and unverified
geometry do not become viable paths. The estimator simulates breath recovery,
air-pocket legs, drowning ticks and optional fatigue; it preserves a default
five-second air reserve. Any leg longer than one simulated hour is rejected as
outside this local planning horizon. Geometry verification and freshness must
come from the actual query owner.

`air_advice` gives scripted policies an urgency and a suggested vertical
component from the verified route's first step. It does not assume a clear
vertical shaft: an exit under a roof may initially require a lateral or
downward route. This is advice only. Learned policies, Frozen policies and
the player retain their own actions; the module imposes no tactical leash,
retreat gate or automatic air-seeking override. The optional preview autopilot
only rehearses the open pond's known upward route.

For later integration:

- Keep the current 32 intent outputs and existing aim/steering meanings.
  Add a dedicated signed water-vertical head, initialized to zero (hold depth),
  or an equivalent hold/ascend/dive choice. In water, the player's Jump input
  maps to ascend and a semantic Dive input maps to descend. On land, Jump
  retains its current meaning. Aim pitch continues to steer forward swimming.
- Add water columns and air pockets to the existing Floor/Route query owner.
  Route and clearance replies need region identity, water/geometry revision,
  observation age, full-body clearance and a real air destination. A camera
  ray or a map's shallow-ground admission field cannot prove these facts.
- Version and migrate CPU/GPU observation encoders, network layouts, recurrent
  replay, checkpoints and inspectors together. New input weights begin at zero
  and the new output begins neutral. This experiment changes none of them.
- Rehearse shore entry/exit, normalized swim steering, breath recovery, pockets,
  roofs, opposing currents, deep versus shallow plunges, underwater combat,
  and pursuit across land/water. Mix body sizes and water capabilities.
- Reuse objective progress, damage and death outcomes. The implemented water
  reward is only the negative environmental damage fraction. No per-tick
  reward is given for surfacing, gaining breath, floating, or re-entering
  water, avoiding an easy breath-farming loop. Preserve source attribution
  so environmental damage cannot award a hostile kill or duplicate a death
  penalty during replay.

## Presentation and audio contract

`effects.cpp` computes observer-only envelopes. `water_shaders.hpp` supplies
the real GLSL screen pass used by the native preview:

- Depth-aware blue/green absorption and fog, clamped to the ray's exit through
  the water surface. Far underwater scenery fades gradually.
- Gentle refraction, a short wet-lens fade on camera exit, and smooth water
  entry/exit blending. No camera shake, field-of-view pumping or aim changes.
- A legible breath bar with seconds and persistent low-air warnings. UI is
  rendered after the effect, preserving text clarity. Health remains separate.
- A restrained low-air vignette and short environmental damage feedback.
  Reduced motion removes refraction, bubbles and flashes while retaining the
  meter, text, color and static warning border.
- Enter/exit, low-air, gasp, drowning and fatigue cue events, plus low-pass,
  underwater ambience and bubble-rate envelopes. A future procedural audio
  adapter can crossfade the dry mix toward a roughly 1 kHz low-pass and play
  synthesized bubbles/splashes. These are parameters and cues only; audio
  synthesis, mixer integration and physical listening are pending.

Animation should consume accepted movement: blend a procedural float/swim pose,
pitch the torso toward actual travel, and drive stroke/leg phase from accepted
speed. Use the existing actor-rig owner when integrated. The workshop supplies
movement and screen feedback; it does not install actor animations.

## Source and verification

| File | Owner |
| --- | --- |
| `water.hpp` / `water.cpp` | Rules, medium transitions, movement proposals, breath and entry outcomes |
| `ai.hpp` / `ai.cpp` | Observation schema, public contact mask, route estimates and optional advice |
| `effects.hpp` / `effects.cpp` | Camera effects, HUD state and procedural audio signals |
| `water_shaders.hpp` | Depth-aware screen shader |
| `preview_win32.cpp` | Separate procedural pond, Win32/OpenGL renderer and preview-only input |
| `tests.cpp` | Focused domain and presentation-state checks |
| `CMakeLists.txt`, `Build.ps1`, `Preview.bat`, `Verify.ps1` | Standalone targets, coordinated builds and repeatable verification |

Build in the repository with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File experiments/water-mechanics/Build.ps1
```

It uses the existing pinned toolchain, a separate build lock and at most four
compiler jobs. Compatible CMake caches are retained; Ninja checks dependencies
on every build. Use `-Configure` to explicitly reconfigure. Only the existing native geometry implementation is read as a
dependency; the game target and installed runtime are not built or modified.
All workshop compilation and evidence stay under `out/water-workshop`.

`Verify.ps1` builds and runs the 29 focused domain cases and 13 bounded native
render checks, asserting the landing, breath, fatigue, camera and AI outcomes.
It writes captures and `verification.json` under that same output directory.

The exported `Source` folder includes a snapshot of the native geometry files
under `geometry/math`. Build that source with a C++20 compiler and CMake/Ninja:

```text
cmake -S Source -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

The PowerShell wrapper is for the owning repository's pinned toolchain. The
portable CMake project can also accept `-DWATER_GEOMETRY_ROOT=/path/to/src`.
The interactive preview is Windows-only. The domain library and tests have no
Win32/OpenGL dependency; other platforms have not been run here.

Render evidence and JSON receipts cover the standalone scenarios. Live game
collision admission, real map volumes, controller bindings, animation,
network authority, save/load migration, GPU learning and audio playback remain
future integration work. They are not established by this isolated preview.
