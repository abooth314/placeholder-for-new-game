# Later integration checklist

Integration is now authorized and implemented in the normal content, simulation
and build paths. See [the current contract](../../docs/BOT_POLICIES.md). The
checklist and patch below are retained as the original preparation record;
they are not an outstanding instruction to apply the old patch again.

The user explicitly requested preparation without changing the active game.
The native overlay and this workshop are candidates, not root integration.
All paths in this document refer to the current source owners; regenerate the
overlay and compare its source hashes before any later merge.

[integration/native-hooks.patch](integration/native-hooks.patch) is the generated
candidate diff for existing native files. Its application was checked against a
task-owned copy of those source files. It has not been applied to the game. The
new implementation sources remain under this workshop's `src/`; the later
integration must add them to their native/content owners and connect startup.

## Prepared connection points

1. Add the reusable actor control source contract and its command admission
   implementation to the simulation owner. The isolated overlay generator
   precisely patches the current World, tactics and weapon boundary. It fails
   if an expected source anchor changes rather than silently editing another
   function. World owns the source lifetime and per-tick command frames.
2. Prepare bot packages through the actual ordered catalog pack roots. Supply
   the selected manifest from external content metadata. Add the resulting
   immutable package and fingerprint to the world's catalog transaction. Do
   not compile a shipped policy ID, source path, default role or fallback.
3. Attach a runtime before ordinary bot planning. A selected scripted controller
   claims all appropriate non-player bodies, even if the package is absent or
   empty. Possession still revokes bot input. Leaving a policy null must leave
   that body inert. Disabling or replacing a control source is an explicit
   native ownership change, not the response to a script error.
4. Include the external manifests and editable Lua in the runtime input manifest,
   frozen bundle, enabled-pack selection and input fingerprint. Use fresh
   staging after file deletion. Preserve compatible native Ninja objects for
   content-only changes; no game policy files are compiled resources.
5. Connect the normal title, mode, scripted/learn/frozen selection and per-team
   controller requests to external policy identities. Keep unavailable IDs in
   user preferences and diagnose their availability. UI packages display the
   supplied inventory and issue validated requests; they own no simulation copy.
6. For each battleground, publish public/observed objective and interaction
   facts through a generic mode observation adapter. Port assignment utility,
   role weighting, response thresholds and task choice into external scripts.
   Native match rules continue validating captures, flags, gates, vehicles,
   scores, ownership and results. Do not call an old native objective planner
   behind a new Lua `choose_objective` wrapper.
   The candidate already reuses `set_autonomous_object_handlers` through generic
   controller observation/use methods and reads the existing same-team report
   stream. These share physical admission with the existing owners without
   requiring a learned model. The field pack supplies actual object and report
   utility modules; each map still needs normal-session qualification.
7. Reconcile existing optional behavior overrides and training teachers with
   the new content route. The legacy `advance`/`flank` API is not sufficient to
   migrate its underlying native policy. Preserve native neural evaluators and
   active weights; any scripted teacher or heuristic fallback needs its own
   external policy and explicit training-only selection.

## Native mechanisms and policy separation

The native command handler receives already selected targets, points, look
angles and button requests. It contains no role name, policy identity, target
score, preferred distance, retreat threshold, ability utility or objective
priority. Existing geometry, route budgets, hits, action timing, mount admission,
cooldowns and costs remain authoritative.

The old native planners remain in the active game because no integration was
requested. In the isolated host, claimed bodies bypass squad/actor planning,
native target fallback, default ability selection and automatic guard policy.
Weapon release and sprint inputs come from the source. Normal native physics
still runs. Remove unreachable legacy policy after normal-session parity and
ownership coverage have been proven; do not remove mechanisms used by humans or
the independently active neural work.

## Required qualification after attachment

- Normal sandbox and Arena deployment, every playable role, perception/cover,
  support and hostile attacks, resources, cooldowns, projectiles and deaths.
- All battleground objective paths, indoor and stacked support routes, mounts,
  water, stealth, garrisons, team-chat requests, vehicles and interactions.
- Player possession/release, actor death/redeployment, changing teams or maps,
  empty/missing/broken packages, external overrides and unavailable selections.
- Scripted, Learn and Frozen controllers retain distinct ownership. Existing
  training processes, model/checkpoint identities and native outcomes survive.
- Same executable after source edit, entry rename, full package replacement
  and complete policy deletion through the ordinary runtime bundle workflow.
- Game's actual rendered frames and explicit debug control, with separate
  physical controller, listening and multiplayer evidence where requested.

Current standalone tests are deliberately narrower than these integration
requirements. They prove the replaceable policy mechanism and actual native
World command path without claiming completed gameplay parity.
