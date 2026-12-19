# Native ownership

This is an exploratory battle sandbox, with a provisional display label and no
campaign, economy, progression or fixed player faction. The default sandbox
contains four terrain recipes and six playable combat roles. A scenario
selects the active factions, and battlegrounds can also deploy non-playable
garrisons and neutral actors.

| Owner | Source | Responsibility |
| --- | --- | --- |
| World geometry | src/math | Hyperbolic and spherical metrics, physical tangent vectors, frames, exp/log, transport, isometries |
| Terrain/navigation | src/world/terrain.*, terrain_sampling.cpp, src/sim/walking.cpp, navigation.cpp | Terrain graph, native stacked supports, bounded physical movement and resumable structure routes |
| World objects/structures | src/world/objects.*, structure.*, src/sim/objects.cpp | General positioned identities, authored solids/floors, conservative static index and exact normal-ray supports |
| Spatial queries | src/world/spatial.* | Conservative chart candidates, rebuilt at simulation phase boundaries |
| Live identities/storage | src/sim/entities.* | Bounded slots, opaque lifetime-validated handles, independent actor instances |
| Actor values | src/sim/values.* | Effective values, lifecycle health, source-owned modifiers |
| Combat/timing | src/sim/combat.cpp, weapon_action.cpp, projectiles.cpp, spells.cpp, runes.cpp, aegis.cpp | Weapon actions, armor and damage, native flight and aim, healing, wards and ground runes |
| Riding | src/sim/mounts.cpp, src/content/mounts.hpp, src/assets/mount_mesh.cpp, src/view/mount_motion.cpp | Native mount admission, speed, indoor deadlines and Dazed, authored procedural mounts and observed rider poses |
| Water | src/sim/water.*, swimming.cpp, src/view/water_effects.*, water_screen.* | Native swim movement and entry sweeps, breath and drowning, polar AI input, observed underwater presentation |
| Tactical commands | src/sim/tactics.cpp, recon.cpp, stealth.cpp, world.cpp | Squads, patrols, ally strength, retreat, formations, movement, awareness and controller transfer |
| Scripted bot decisions | src/bots, src/sim/actor_controls.*, assets/core/bots | Content-selected Lua decisions, copied observations, explicit commands and fail-idle scheduling; [contract](BOT_POLICIES.md) |
| Adaptive combat | src/sim/combat_ai.cpp, combat_drill.cpp, src/ai, src/app/combat_session.cpp, combat_gpu.cpp | Optional combat intents, isolated practice drills, class weights, recurrent replay and Windows compute backend |
| Autonomous Complex | src/sim/autonomous_embodiment.cpp, autonomous_objectives.cpp, src/ai/autonomous_policy.*, src/app/autonomous_gpu.cpp | Physical observations, object identity and visibility, pilot-specific controls and memory, and complex actor–critic inference and training |
| Bot model library | src/app/combat_model_library.*, src/ui/combat_models.* | Profile model IDs, descriptions and picker preferences, copies and checkpoint recovery |
| Arena | src/modes/arena, src/app/arena_mode_library.*, src/ui/arena_lobby.* | Native round rules, fighter lives and results, plus profile-owned presets and lobby controls |
| Authored content | src/content | Ordered pack inputs, transactional catalog validation, prepared Lua programs and typed combat, match, landscape, visual and audio definitions |
| Battlefield rules | src/modes/match_rules.*, match_program.*, pack_match.* and mode adapters | Capture and income ordering, validated match events and staged rule actions, objective state and results |
| Procedural assets | src/assets, src/audio/synth.* | Reusable native mesh and waveform evaluators |
| Graphics/camera | src/view | Retained GPU resources, camera-relative native instancing/projection, screen-space scenery tessellation tiers, bounded native snapshot interpolation, real free flight |
| Audio device/mixer | src/audio/audio.* | Synth cache, bounded prioritized voices, intrinsic distance/pan, SDL stream |
| Input/UI/console | src/app/input.*, gamepad.*, src/ui | Semantic actions, hot-plug device lifetime, capture/rebinding, shared session menus/console and validated requests |
| Title and mode selection | src/app/front_menu.*, src/content/catalog.* | Settings and the battlefield list from installed content manifests |
| Application runtime | src/app/runtime.* | SDL window, OpenGL and ImGui contexts, gamepad and console history |
| Windows event loop | src/app/window_thread.* | SDL event pump, window state and window-thread commands. The game worker owns simulation and the current WGL context |
| Feedback reports | src/ui/feedback.*, src/app/feedback_report.*, feedback_snapshot.* | F10 form, native backbuffer capture, bounded session diagnostics and local inbox |
| Multiplayer lobby | src/net | Bounded LAN transport, versioned messages and host-owned lobby state |
| Coordination/settings | src/app/main.cpp, settings.* | Asset paths, window/context, fixed-step accumulator, lifecycle, preferences, diagnostics |

Domain code does not depend on SDL, ImGui or OpenGL. JSON and Lua headers stay
at their loading and interpreter boundaries. UI and controllers issue public
commands. The native simulation validates movement, hits and healing. Tactical
Lua returns bounded intents. Prepared ability and match programs stage operations
for their native owners. Presentation resolves procedural recipes from committed
events, including the ability identity and its source or target.

Catalogs are immutable for a world's lifetime. The application constructs a
complete replacement terrain/world before switching maps. Graphics resources
are rebuilt for the new terrain. Terrain generation can verify independent edges
in parallel and inserts them in sampling order. The hub synthesizes the shared audio
bank on a worker and reuses it across sessions. Each session owns its mixer.
There is no hot reload, general editor, ECS framework or singleton engine.

One `curved_world` application owns the window from the title through every
battlefield. It discovers session labels and launch choices from pack manifests
before constructing a world. A sandbox entry without a fixed map reads the
catalog for its map picker and curvature control. The single Arena entry opens
a map preview and passes a copy of the active game-mode rules into the World.
Selecting a map or fixed
session creates its world, renderer and audio scene. Returning to title releases those
resources and drops world-specific input and selections. The window, UI context,
gamepad and developer-console history persist across sessions. The LAN lobby
continues pumping while the console has input focus. [Multiplayer foundation](MULTIPLAYER.md)

Coppermere prepares its immutable field and CPU terrain presentation on workers
while the application continues drawing the package-owned loading screen. Workers
retain the selected content evaluation; OpenGL resource upload and publication stay
with the game worker. A completed field still precedes World construction.

Autonomous Training is a native session in the battlefield picker. Its regimen
owns the learner, checkpoint, curriculum cursor and episode history. Each
exercise owns its rule mode and world. The spectator observes the current world
and releases its renderer before the next exercise replaces it. Fast-forward
advances the same native episodes and preserves the selected speed across maps.
The spectator can detach into the ordinary native free camera, including while
paused; its selected mode survives exercise changes. Automatic checkpoints
commit weights and the matching curriculum cursor every 15 completed exercises
or at the first exercise boundary after 90 wall seconds since the last save.
Pause and normal exit save immediately. Model digests are cached by accepted
weight revision; checkpoint payloads retain full validation.
The guided curriculum defaults to the selected model's Test Cell checkpoint,
with explicit context selection and the same learner, writer, time ledger and
bounded logs. All six humanoid lanes remain active together; promotion evidence
is class-specific. Explicit teachers produce training-only labels in a
separate recurrent supervised replay pool. Ordinary policy samples alone own
actor-critic behavior probabilities and rewards. Teachers use the same command
and physical admission path and are absent from Frozen evaluation and ordinary
play. Compatible lesson episodes retain immutable catalog/terrain resources,
replace their World and actors, and release the renderer before replacement.

The normal client loads its primary interface as an external RML/RCSS/Lua
package. The package owns screen identities, widgets, navigation and drafts;
native observation/admission adapters retain preferences, deployment, model,
lobby and World authority. Title, loading, shared session menus and character
resource/ability HUD use the same replaceable package and application-owned
RmlUi host. Specialized maps, scoreboards and developer/training/report tools
retain their documented adapters. [Replaceable interface contract](INTERFACE.md)

The active scenario supplies the faction roster and diplomacy. Native world
storage and deployment sites size to that roster. The sandbox starts with its
five authored factions. Coppermere has two playable sides. Rimegate has two
playable armies and their allied garrisons. Those two modes have neutral
stable actors. [Timberline Gulch](GULCH.md) has two ten-soldier teams.
Session manifests can select a pack-owned rules definition. The shared match host
runs pack objectives on compatible maps. Dedicated battleground clients retain
their physical layouts and HUDs and resolve the selected rules against the active
content set. [Match rules and adapter ownership](MATCHES.md) · [Content and external mods](CONTENT.md)

Read the canonical contracts for details rather than inferring them from this
overview: GEOMETRY.md, SIMULATION.md, ACTOR_VALUES.md, CONTENT.md, LUA_API.md,
RECIPES.md, CONSOLE.md. REFERENCE_INVENTORY.md is source inspection; STATUS.md and out/
contain implementation status and evidence, not new normative contracts.
