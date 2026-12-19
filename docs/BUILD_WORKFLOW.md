# Build and private playtest workflow

The focused `curved_bot_qualification` target builds the normal client (when
enabled), integrated bot tests and their command/content regression targets.
CTest `bot_policies` is also part of the normal test wrapper. It exercises
replacement and deletion through new normal catalogs using the same executable.

The focused `curved_interface_qualification` target builds the normal client,
interface integration tests and package/VM contracts. The integration executable
accepts repository, evidence-output and optional separate C-local state paths;
use the output-storage adapter and register a local-state pin before a new run.
Its native mouse/keyboard checks cover direct Scripted selection, checkbox
drafts, icon HUD commands, feedback and complete live package replacement.
`CURVED_INTERFACE_TEST_WIDTH`, `CURVED_INTERFACE_TEST_HEIGHT` and
`CURVED_INTERFACE_TEST_SCALE` select bounded visual-test sizes without changing
the player's saved preferences.

`curved_controller_menu_tests` uses an isolated SDL virtual Xbox-layout pad
through the production Windows event thread, runtime and stock title package.
It covers discovery before gameplay, stick/D-pad traversal and repeat,
activation/back, native settings admission and title hot-plug. Run it with
repository, managed evidence and registered C-local state directories as its
three arguments. Hardware enumeration is recorded separately; this is not a
physical button test. The interface qualification target includes this binary.

This is the canonical build contract. It adapts the current **Mandelrift V2**
build/playtest approach to this independent project: compatible CMake caches,
Ninja dependency checks, a private source copy, preserved unchanged timestamps,
and verified frozen runtime bundles. It does not depend on a Mandelrift checkout.

Windows PowerShell 5.1, the free pinned LLVM/MinGW UCRT x64 toolchain, CMake and
Ninja are sufficient. An IDE, Microsoft compiler/SDK installation, account,
Visual Studio license and Python installation are not required. The initial
download needs internet access. Archive hashes and notices are retained locally.

## Normal development

From the repository root:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools/test.ps1
```

To verify another compatible build, pass `-BuildDirectory` and a separate
`-ResultsDirectory` to `tools/test.ps1`; use `-CoreOnly` for a core-only build.
The test wrapper checks the required test inventory and completed receipts,
including the enabled battlefield and Windows client GPU groups.

The supported build is Release in out/build and installs into dist. CoreOnly
uses out/core without building the SDL client. Jobs is 1..4, default 4. Additional
options are Configuration Release/Debug, Configure, Target and NoInstall.
SourceDirectory, BuildDirectory, InstallDirectory and ToolchainDirectory support
private builds and fixtures; they do not select a system compiler implicitly.

The opt-in `-CoreOnly -TypedGrowthLab -NoInstall` combination also builds the
isolated Windows neural-growth and synthetic microarena tools against native
simulation and DirectCompute. Use a task-specific managed SSD BuildDirectory
and target `curved_typed_growth_qualification`. It requires no SDL renderer or
audio dependencies and does not install experimental models into the player.
The switch is part of cache compatibility and the native build receipt;
ordinary builds leave `CURVED_BUILD_TYPED_GROWTH_LAB` disabled.

With `CURVED_NATIVE_IPO` enabled on Windows/Clang, CMake probes ThinLTO support
once per configure and shares the result across targets. Supported native Release
libraries compile with IPO and pass the link flags to their consumers. Dependency
compilation caches remain compatible. Each link/backend uses one worker within
the four-job Ninja limit and reuses its owning build's `native-thinlto-cache`.
Unsupported toolchains compile normally. The option can be disabled for a
matched comparison. No fast-math or reduced-precision policy is enabled.

The wrapper checks CMakeCache.txt against the source path, CMake and compiler
paths, Ninja executable/generator, configuration and client option. It explicitly
configures only when these differ, configuration is missing, or Configure was
requested. It **always asks Ninja to check the normal build**. Ninja owns source,
header and included-CMake dependencies and CMake auto-regeneration. The JSON
dependency lock is registered as a CMake configure dependency too. Never skip
Ninja just because an executable exists or the Git status looks unchanged.

A no-op prints "ninja: no work to do" and leaves native object/executable times
unchanged. An edited CPP recompiles that translation unit; edited headers rebuild
their consumers. Changing data, Lua, documentation or recipes needs no native
compilation. Installing updates runtime content. Because a CMake install overlays
an existing directory, use playtest or a fresh package for a clean asset tree
after deleting/renaming assets.

Progress lines use `[Ninja completed/total steps]`. This total includes compiler,
link, resource and custom-command work; it is not a count of C++ files. After
Ninja finishes, the wrapper reports the actual **native compiler inputs** for
that invocation, with separate link, resource and other-step counts. The
`native_work` object in `last-build.json` records these counts and the exact
CMake object paths for the C/C++/ASM compilation steps. On a failed build these
are attempted inputs, and the receipt remains unsuccessful. A warm no-op has
zero compiler inputs and zero Ninja steps. Build progress uses a local
`NINJA_STATUS` value and restores the caller's value afterward.

One FileShare.None lock owns each build directory across configure, compilation
and installation. Conflicting writers fail instead of using the same objects.
Every invocation writes last-build.json and separate streamed stdout/stderr logs
under its build directory. Native exit status determines success; a warning on
stderr is not a failed build. Environment PATH is restored afterward.

## Source-copy playtest

```powershell
.\Playtest_Prototype.bat
# Or prepare without opening a window:
powershell -NoProfile -ExecutionPolicy Bypass -File tools/playtest.ps1 -PrepareOnly
# Force a fresh private build while keeping previous evidence/settings:
powershell -NoProfile -ExecutionPolicy Bypass -File tools/playtest.ps1 -Rebuild
```

The launcher hashes current source, CMake/lock files, tests, tools, docs, recipes,
the interface workshop's test sources and fixtures, the Windows icon resource,
notices, enabled-mod selection and authored mods. Generated output, .git,
downloaded tools/dependencies and personal settings are excluded. The toolchain
identity includes its selected compiler drivers/library, build executables,
runtime DLLs, their paths, and the pinned setup script.

On a source change, it synchronizes a private source tree under
out/playtest/cache and compiles **that copy** with its own Ninja/CMake outputs.
The fixed paths and unchanged file timestamps let Ninja retain existing objects.
Changed bytes receive a fresh compiler-visible timestamp even if an editor
backdated the original. Deleted authored files are removed from the private copy.
An attempted-input receipt is written before compilation so a partially failed
build followed by a revert cannot reuse stale objects. The private copy/cache is
retained for inspection and reuse. Synchronization leaves byte-identical files
with their existing timestamps when they already match the receipt.

The launcher reports private-copy file counts separately from compilation.
Its content subset includes `assets/`, mode-local `src/modes/*/content/`,
authored mods and enabled-mod selection. JSON, Lua and numeric pack attachments
are runtime inputs: editing, adding or deleting them refreshes the private copy
and fresh installation while a compatible warm Ninja cache reports **zero
native compiler inputs**. Genuine native source/header dependencies still
recompile through Ninja. Moving data out of C++ can reduce future compilation,
but files still compiled as native evaluators remain real compiler inputs.

The private build shares only this repository's pinned toolchain and verified
download archives. Dependency source/build trees and native objects are private.
Only the game target and its dependencies are built; run tools/test.ps1 separately
for the full native test suite. A new staging directory receives a complete
install, runtime DLLs and notices, preventing retired assets from lingering.

The private copy is checked against the captured source manifest before and
after compilation. If files change while being copied, the launcher can
capture a fresh manifest and retry. After a copy verifies, the build and
installation use its files. Edits in the checkout can continue while that
build runs. A later launch can pick up those edits.

A successful runtime is frozen into a bundle addressed by its
executable/runtime hashes, with a complete manifest. The current.json selection
changes only after verification. Failure keeps the previous selection and logs.

If source and toolchain are unchanged, playtest verifies every runtime file's
actual bytes and reuses the bundle without invoking the compiler or CMake.
It explicitly reports zero compiler inputs, zero copied/installed content files
and the number of runtime content files verified. Source-build preparations
report installed content separately, retain `native-build.json` with the build
receipt, and include `native_work` and content-copy/install/verification counts
in `preparation.json` and the latest work count in `last-preparation.json`.
These are additive receipt fields; selection and frozen-bundle schema 1 stay
compatible, including older selections without the optional executable field.
During cache reuse, unsupported selection or frozen-bundle schemas fail before
a new selection is written. An explicit `Rebuild` retains its existing recovery
behavior.
Modified/missing/extra runtime files fail verification. Rebuild creates a new
private compilation. Once selected, its warmed Ninja cache is used for subsequent
edits with the same source path and toolchain. If an identically addressed old
bundle was altered, it is preserved under quarantine before the verified
replacement is selected.

Authored enabled mods refresh from the copied source into out/playtest/profile.
Settings persist there across versions. Make authoring edits in repository user/,
not in generated profile copies. Other user data is preserved. Launch/report
paths and compiler output are recorded under out/playtest/reports. A profile
lock prevents two launched playtests writing the same settings concurrently.
The launcher waits for the game to close and propagates failure. Runtime PATH
contains only Windows system paths, so the bundle must supply its own runtimes.

If a selected frozen bundle has an attested SSD output alias among its ancestors,
the launcher registers `<playtest-relative-path>-native-runtime` as ordinary C
state and verifies a complete launch copy there. The immutable source bundle and
selection keep their existing hashes. A unique C staging directory is published
only after the complete runtime manifest matches; failed stages and changed
copies are preserved. Reuse verifies the C copy again. `launch.json` records both
the frozen bundle and actual native runtime directories. This satisfies the
interface package's existing redirected-path guard without weakening it. Saves,
models and authored mod synchronization still use the same protected profile.
Preparing or launching an agent runtime does not select a player bundle.

The desktop launcher and all of `out/playtest` are the player's. Agent
preparation and smoke runs use a separate cache, profile, bundle selection and
reports under `out/agent-playtest`. Agent launches use SDL's dummy playback
device. A bounded run defaults to 120 frames.

```powershell
& .\tools\playtest.ps1 -Agent -PrepareOnly
& .\tools\playtest.ps1 -Agent -GameArguments @('--frames','120','--no-vsync')
```

For a private compile check that only needs the executable, use
`tools/build.ps1 -Target curved_world -NoInstall` to reuse `out/build` without
building unrelated test executables or staging a runtime.

The native validation script prepares the agent bundle by default. Use
`-RuntimeDirectory dist` to validate an existing installed distribution with
the same isolated test profiles and audio device. Its populated profiles warm
up the battle before measuring and report route failures. Deterministic native
tests exercise seam traversal and blocked destinations. A scripted weapons run
verifies healing.

GameArguments cannot replace managed user/assets/output paths. All playtest
outputs stay inside this project. OneDrive Files On-Demand entries are read and
hashed like local files. If the sync provider cannot supply a file, make the
project available offline and retry. Symbolic links, junctions, other reparse
points and escaping manifest paths are rejected. Older bundles, failed stages
and logs are retained. No other checkout or process is modified.

## Rimegate Valley playtest

Choose **Battlefields → Rimegate Valley** in the main game. The existing Valley
shortcut and `Playtest_Valley.bat` open the same `curved_world.exe` directly at
Valley deployment. **Return to title** goes to the shared hub. This shortcut
keeps its own cache, profile and reports under `out/valley-playtest` and accepts
`-PrepareOnly` and `-Rebuild`.

```powershell
.\Playtest_Valley.bat -PrepareOnly
& .\tools\playtest.ps1 -Valley -Agent
```

Agent runs use `out/agent-valley-playtest` and default to a bounded, silent
render capture. Valley captures, profiles and offline simulations run through
the same executable's `--valley-tool` entry. `tools/valley.ps1` writes direct
development results under `out/valley`.

## Native performance receipts

Rimegate Valley uses the same real-time loop for play and performance
measurement. Run a frozen Valley profile from an agent workspace.

```powershell
& .\tools\playtest.ps1 -Valley -Agent -GameArguments @('--profile-seconds','30','--profile-view','ford')
```

The views are `battle` for a moving observer above Driftstone, `ford` for a
ground-level view along Frostbrook, `ridge` for the Long Ridge road, and
`third` for a possessed swordsman walking toward the battle. The profiles
use a hidden window, the dummy audio device, and swap interval zero. Each
receipt records the render resolution and GPU, frame percentiles, camera
and character travel, simulation ticks, combat work, and CPU/GPU timings.
The client saves the final rendered frame as `profile.bmp`. Keep other
clients, compilers, and tests idle during these runs.

Regular sessions use the saved Graphics frame rate. Match Display requests
VSync. `--no-vsync` overrides display sync for the launch, including when the
player enters Valley from the title. Native profiles bypass frame pacing.
Tideglass supports `--session tideglass:reach --profile-seconds 20`. It opens a
hidden, silent window, advances the ordinary battle to 110 game seconds, then
measures the real client loop above Waterworks after one render warmup second.
Its receipt includes full-game FPS, achieved simulation seconds, frame
percentiles, scene GPU time, actual LOD work and optional `--native-cpu-profile`
slices. It saves one native battle frame. This is a spectator profile; it does
not qualify moving-character input. `--cpu-terrain-rebase` remains available.
Warmup GPU work completes before measurement, and the FPS denominator includes
completion of all measured GPU work. `gpu_drain_seconds` records any final queue
drain; per-frame percentiles describe submission intervals and are labeled so.
Rendered sandbox and battleground sessions also yield to drawing after about
8 ms of catch-up work. Every started simulation tick still completes at its
fixed step, and queued ticks continue on later frames within the existing
backlog limit. Under load, the achieved simulation speed can fall below the
selected multiplier.

Use `--combat-ai learn` or `--combat-ai frozen` with a Valley profile to
exercise the learner. Set `--warmup-seconds 220` to measure after the field
armies have had more time to make contact. For Coppermere use `--session coppermere:field
--profile-seconds 30`; add `--profile-camera first` or `--profile-camera third`
to measure an actually moving possessed actor and camera. Coppermere first
advances the match by 110 game seconds to reach the active field. Its report
records actual actor and camera travel, blocked or suppressed input, measured
simulation time and optional native timing slices. Timberline uses `--session
gulch:timberline --profile-seconds 30`.
These profiles write the learner counters with the match report and save a
rendered `profile.bmp`. Valley profiles use the directory containing
`--settings` as their player profile. Coppermere and Timberline use `--user`.

`dist/curved_world.exe --profile-seconds 30 --fill-population --population 240
--no-vsync --output out/profile` runs the ordinary real-time accumulator and
publishes frame percentiles, actual simulation/wall duration, combat activity,
GPU identity, asynchronous scene GPU time and CPU submission/UI/swap timings.
Use a separate `--user` directory for repeatable settings/content fixtures.
Runs must be isolated from other rendered clients, compiler jobs and CPU-heavy
tests. A high frame count without simulation keeping pace is not a successful
performance result.

`--profile-camera first` or `--profile-camera third` adds a normal character and
generated camera-relative player intents. This profile keeps native movement,
body clearance, possession, interpolation and camera obstruction active. Its
receipt records character/camera travel and suppressed input; it qualifies
only when actual native motion occurred. This is generated intent evidence,
not physical keyboard/controller verification. Stationary Watch profiles do
not qualify moving-camera performance.

Add `--hidden` for a bounded moving-camera profile that keeps the window off
the desktop. Its generated intents work without window focus and continue to
honor pause and UI capture.

`--cpu-terrain-rebase` forces the portable CPU double path for a matched render
comparison. The default can use native FP64 terrain camera transforms when the
driver exposes the extension. Reports identify the chosen path and distinguish
static terrain uploads, CPU rebases and camera-basis updates. Framebuffer parity
checks, not an extension string alone, qualify the optional GPU path.

Detailed nested native timers are opt-in with `--native-cpu-profile`. Ordinary
gameplay and FPS profiles retain exact work counters and whole-tick timings
without reading the clock for every inner query. Disabled slice durations are
reported as `null`. Use a matched opt-in run for cost attribution, and do not
add overlapping nested slices together.

`curved_render_qualification` builds the client, renderer benchmark, mesh LOD
contracts and presentation tests through the same coordinated build wrapper.
The `mesh_lod` CTest checks material area, doorway apertures, real triangle
reduction, scene resolution, zoom, conservative projection and tier hysteresis.

The hidden `curved_render_benchmark` isolates scenery rendering from simulation,
UI and audio. Pass repository root, installed assets directory, a managed task
output, `sandbox|flat|sphere|coppermere|tideglass`, `overview|ground|wide`, and optionally a
frame count (16–3600, default 240) and `moving`. Tideglass is the Gilneas-derived
field. It uses the installed battlefield packs; the loose core `assets/` tree
does not contain those packs. Register separate C-local state before preparing
a new runtime or profile. It opens no audio device and never focuses its hidden
window or synthesizes desktop input.

The benchmark freezes the native world, completes each GPU frame, records both
CPU submission and asynchronous scene GPU distributions, checks OpenGL errors
and the unchanged world digest, and saves one actual rendered frame. Its moving
option moves only the observer; it does not qualify physical actor travel or
full-game FPS. Run matched alternating Full/LOD cases with
`CURVED_DISABLE_SCENERY_LOD=1` present/absent and keep compilers and other
validation processes idle. Ordinary real-time profiles remain necessary to
establish frame-rate gains and achieved simulation speed.

Identical terrain movement attempts reuse exact native results in a bounded
thread-local memo, after checking the current structure neighborhood. Set
`CURVED_DISABLE_TERRAIN_MOVE_CACHE=1` for a matched diagnostic baseline; remove
the variable entirely to restore reuse. Live body and obstacle sweeps remain
active in both modes. The `support_cache` test compares fresh and reused native
movement tick by tick, changes input and relocates live blockers, and checks
the diagnostic opt-out without requiring a particular wall-clock speed.
`CURVED_DISABLE_TERRAIN_SIGHT_CACHE=1` independently disables repeated exact
terrain sight traces. Concealment and structure checks remain current in both
modes. Coppermere reports UI/overlay and audio CPU distributions separately, and
its native planning slice includes scripted observations and VM decisions.

Large hyperbolic terrain meshes can submit only conservatively visible,
consecutive index ranges. Reports record total and submitted terrain triangles
and draw ranges. Set `CURVED_DISABLE_TERRAIN_CULL=1` for a matched diagnostic
baseline; remove the environment variable entirely to restore normal culling.
On Windows an empty variable is still present and also disables culling. This
is visibility culling, not a geometric level-of-detail or collision change.
The default range contains at most 512 consecutive triangles; the original
4,096-triangle range can be selected with `CURVED_TERRAIN_CHUNK_TRIANGLES=4096`
for a matched comparison. Accepted diagnostic sizes are 256–16,384 triangles.
All ranges enclose their original vertices and retain the original index order.
An unchanged set of shader-derived clipping planes reuses the visible ranges;
changing the terrain, native camera basis, zoom, aspect, lens shift or far clip
refreshes them. Reports count `terrain_visibility_updates`. Set
`CURVED_DISABLE_TERRAIN_VISIBILITY_CACHE=1` to force a fresh scan every frame
for a matched framebuffer comparison.
Coppermere also memoizes repeated, exact-coordinate height evaluations per
thread and content lifetime; set `CURVED_DISABLE_COPPERMERE_HEIGHT_CACHE=1`
for a matched uncached diagnostic, and remove it entirely afterward.

`curved_simulation_benchmark <repository> <managed-output> [ticks] [warmup]
[population]` advances the ordinary native sandbox with no window, audio or
learning. Defaults are 300 measured ticks after 900 warmup ticks and 240 actors.
It fills the same authored population fixture as the rendered profile, records
tick distributions and actual query work, and emits a native digest every 30
measured ticks. Matching cache-on/off runs must have equal starting, intermediate
and final digests before timing changes qualify. This is CPU throughput evidence;
the real-time rendered profiles still own full-game FPS and pacing evidence.

`curved_performance_qualification` builds both benchmarks, rendering contracts,
bot policy tests, riding tests and static-cache replay checks with one writer.
CTest `movement_cache` compares fresh and reused movement through a crowded
authored floor, removes live blockers, disables the support and observes the
actual fall and landing. It also changes room and wall geometry, ignored sight
identity and world lifetime in both flat and hyperbolic space.

Profiles include the slowest frames above one simulation tick, with simulation,
render submission, overlay, swap and mixer CPU time for those frames. The
report also records the active map's ground area, scouting arrivals and route
work. Startup graphics frames remain in the timing samples. Use
`--frontier-diagnostic --map 0 --output out/frontier-view` for the scripted
overview and interior screenshots; this is a paused render diagnostic.
`--amenity-diagnostic --map 0` uses the configured interaction key at the
castle benches and eight other stations. It captures the player prompt,
sit-down, seated pose, stand-up and each active animation.
`--weapons-diagnostic --map 0` captures eye-level contact and timed blocks,
steady bow draw, close and legal catapult aim, release, charge and support casts
using scripted native input. `--spooky-diagnostic --map 2`
captures the actual terrain apertures, the crypt at two torch phases, the
branches, the distant mausoleum, floor and stair joints in Hollow Moor's
multi-level buildings, and close views of pumpkins and animals. Castle views
include the wall walk, great hall, cellar stairs and furnished storeroom.
The diagnostic also captures each animal's death pose.
`--globe-diagnostic --map 3` captures the opposite landmark from eye height and
at the edge of the view with its center off-screen,
an enterable village house from both sides of its doorway, and a scaled keep.
`--rune-diagnostic --map 0` stages a secondary cast on uneven ground and
captures the placement preview, arming, active glyph and native detonation.
`--class-diagnostic --map 0` exercises the shieldless hammer, both Infiltrator
blades, Radiance, Ward, Sneak and Judgment with scripted inputs, rendered cues
and native outcome counters. It captures the Judgment aim, hit and slow and
checks that the target's speed recovers.
`--gulch-diagnostic --hud-only` renders one possessed-character HUD frame.
The `arena_hud` CTest exercises native post transitions, signed/custom scores,
waiting and multiteam rosters, responsive layouts and Watch focus actions without
a graphics device. For native Arena HUD frames, run `out/build/curved_arena_hud_tests.exe
<repository-root> --render <output-directory-under-out>` with this repository's
pinned toolchain runtime DLLs on PATH. It uses a hidden window, silent audio,
an isolated fixture and no learner. It captures Watch, possessed and spectated
views, compact layouts, standings, five teams and signed scores; `native-hud.json`
records the actual objective states and frame bounds. It does not launch or
modify a player playtest bundle or profile.
All in-game HUDs share Coppermere's 17-pixel text baseline, compact chrome and
viewport scaling through `configure_hud_scale` / `hud_viewport_scale`. The saved
Text size multiplier still applies. The title uses its existing menu scale.
`--coppermere-diagnostic --hud-only` captures neutral flags, contested claims,
active scoring and an assault on a held base. The `score-hud.json` receipt
records the native state for each frame.
`--coppermere-camera-diagnostic` checks an Archer's upward third-person aim
and native arrow release, then mounting from first person, the mounted view
lock, dismount restoration and cast cancellation. It saves five rendered
frames and `camera.json` through the regular Coppermere camera/draw path.
`--movement-diagnostic --map 0` uses scripted keyboard input to jump onto a
village bench, walk along and off it, and sprint with a fixed camera heading.
The receipt measures the sprint's cross-track distance in native metres.
`--travel-diagnostic` checks sandbox, battleground, and Testing Room commands
from the title console. It enters the Testing Room, checks the dummy actors,
the Cleric's heal, and the three drop platforms, then saves two reports through
the real F10 form. Captures include the models, form, and spelling menu. On
Windows the run also checks that the event thread keeps pumping during an
intentional game-thread stall. Use a fresh isolated
`--user` and `--output` under `out/`.

Run `tools/audit-architecture.ps1` for the focused geometry suite. It checks
crypt shell joins, fixture mounts, floor support, stair jump clearance,
building routes and full-size door clearance on the small spherical sandbox
maps. The receipt goes to a new directory under `out/architecture-audit`.
Add `-Render` for
Hollow Moor close-ups at its default curvature, `-Flat` for the flat map,
or `-SphereRadius 20` for the smallest globe. The visual pass complements
the authored contact probes and preserves the isolated profile.

## Workflow verification

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/test-build-workflow.ps1
# Or choose a fresh isolated output directory under this repository's out/:
powershell -NoProfile -ExecutionPolicy Bypass -File tools/test-build-workflow.ps1 -ResultsDirectory out/workflow-tests/my-check
```

This uses the production wrappers and a tiny actual C++ fixture, not mocked
compiler results. It checks no-op object times; selective CPP/header recompiles;
CMake include/data regeneration; configuration/client changes; forced configure;
writer exclusion; failure/recovery; copied-source caching; asset deletion and
mode-local JSON/Lua pack edits/deletion and mod refresh without recompilation;
actual compiler-input counts versus real link/resource/custom steps;
schema-one compatibility and unsupported-schema rejection; preserved settings; timestamp-only touches;
the actual desktop batch path with agent-owned outputs and preparation only;
interface workshop test sources and fixtures in the private copy;
selective recompilation of backdated edits; failed partial-build reverts; and
runtime corruption rejection, clean recovery and subsequent cache reuse. The
script writes its fixtures and logs under `out/workflow-tests` by default. An
explicit `ResultsDirectory` must be a fresh directory under `out/` outside the
player-owned playtest trees. Every invocation has a log and successful runs
retain a snapshot of their work-count receipt alongside `runs.json`/`result.json`.
