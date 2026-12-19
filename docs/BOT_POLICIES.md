# Content-owned bot policies

The normal catalog prepares the optional `modules/bots.json` from every selected
pack. Every World installs a controller provider from that immutable package
before deploying actors. Policy IDs, filenames, module references, defaults,
unit/faction bindings, parameters and the learned-controller setup filename are
external content. `assets/core/modules/bots.json` is the shipped inventory.

Ordinary scripted actors use the selected Lua policy. A missing inventory,
empty selection, null binding or failed call leaves those actors idle. The
provider remains attached, so deleting content cannot reactivate the legacy
native tactical planner. Possession and explicit validated move orders retain
their command ownership. Animals keep their native environmental behavior.
An actor actually owned by a learned controller keeps that controller and its
existing numerical model, training and checkpoint format.

## Inventory and replacement

```json
{
  "schema": 1,
  "modules": [{"id": "example:movement", "source": "agents/movement.lua"}],
  "policies": [{"id": "example:bot", "label": "Example bot",
    "source": "agents/main.lua", "parameters": {"distance": 4}}],
  "bindings": {"default": "example:bot", "units": {}, "factions": {}},
  "learning": {"source": "agents/learning-setup.lua"}
}
```

All fields except `schema` are optional. `learning` is independent of the
tactical inventory; omit it when learned controllers are not installed. Its
script uses the existing `native.combat_policy` setup API. Requesting a learned
model without a prepared setup reports an unavailable provider; it never opens
a compiled default path. The existing seven-profile network/checkpoint shape
is preserved.

Unit bindings take priority over faction bindings, then the external default.
A null value selects no policy. Later selected packs can replace whole module,
policy and learning records only with the pack's explicit `replace:true`
permission. Bindings may override earlier selections. Duplicate JSON keys,
unknown fields, invalid references, escaping paths, invalid Lua and oversized
inputs fail catalog preparation transactionally. `PackInputs` fingerprints
manifest absence as well as every selected source and module.

To remove tactical scripting, clear `modules` and `policies` and set the default
to null, then remove the unreferenced files. Retain `learning` if desired.
Removing the whole manifest also removes that pack's learned setup. Replace or
rename the files and update this inventory to install a different implementation.
Recreate the session/catalog to load edits. Live file watching is not provided.
No executable rebuild is required for these content changes.

The shipped `core:bot-tactical` module exposes the same entry used by the core
policy so a selected pack can compose it without copying its tactical script.
Stormglass uses that module in its faction policy and supplies matching core
parameters plus its own quiet-activity interval. Replacing or removing that module
also requires updating any selected wrapper that references it.

Coppermere binds both field factions to its pack policy in
`src/modes/coppermere/content/bots/`. A pilot observes its own gate, its
outgoing road, the barrier state and the five public flags. A site's variant
is its one-based district index. Its owner remains observable during an
assault, a friendly channel exposes its caster to teammates, and `seconds`
gives the remaining lifetime of that team's local incoming warning. The policy
chooses muster lanes, road junctions, capture attempts, guard posts and
reinforcement from these facts. It shares the core combat and class policies.
The map module uses `geometry.terrain_at(u, v)` to read the terrain surface
at native Fermi coordinates. Coppermere's surveyed east coordinate maps to
negative `u`. Deck traversal and every movement request still go through the
world's support, collision and speed checks.

`coppermere_scripted_opening` checks both complete rosters in a spectator
opening. `coppermere_scripted_recovery` checks reinforcement after a player
warning, an interrupted claim, graveyard departures and obstruction recovery.
For a longer run, pass the project root, `--scripted-match` and a
duration in game seconds to `curved_coppermere_scripted_tests`. Use
`--scripted-match-player` to leave a possessed Blue soldier at spawn. Both
runs report physical positions, completed bridge passages, capture events,
combat and policy failures, and end early at victory.

Tideglass publishes its three public posts with one-based district indices.
For a scripted pilot, `owner` remains the last secured owner during an assault.
`mode.post_challengers` identifies the challenging team by district, including
during a banner lock. `contested`, `interactable` and contention `seconds` describe whether
the pilot can attack or defend the flag. A friendly channel publishes its
caster in `parent` and sets `occupied`. The pilot's one-based `mode.roster_slot`
survives a resurrection wave, even though the replacement actor gets a new
live identity. The one- and two-post income rates come from the selected
rules. Lua uses the score race to exchange two relief riders between posts
while leaving flankers available. The package also
uses the Landing's twelve physical waypoints to leave the ship, local contacts
for fights and healing, and friendly warnings to choose reinforcements.

`curved_tideglass_scripted_tests <repository> <game-seconds> <roster-seed>`
tracks each life across gate exits, post visits and graveyard departures. Seed
zero uses the stock rosters. Other seeds omit one class per team using the
normal roster controls. The surveyed terrain seed stays fixed. The
`--recovery` fixture stages an interrupted claim and a hostile assault,
checks teammate-only channel identity, observes a scripted defense and
measures the replacement soldier walking away from a controlled graveyard.
It also stages two starts taken from real match failures and requires a bot
to reach Waterworks and Lighthouse respectively. Append `--trace` after the
roster seed to log each newly observed failed pilot request, its endpoints
and the pilot's reported duty.

## Calls, observations and commands

The entry returns `function(context, memory)`. It returns an object containing
`command`, optional committed `memory`, `reason`, and positive `next_ticks`.
Each pilot owns its sandbox and copied memory. Source is prepared once, with
bounded memory and instruction execution through `PreparedLuaVm`. `require(id)`
loads only explicitly declared modules; it performs no filesystem search.

Context includes the native clock, physical self/equipment/capability values,
visible contacts/projectiles, public deployment point, strategic outpost/keep
facts, public deployment sites and active teams, mode-owned objects, same-team reports, external parameters and optional
mode facts. `match` supplies public score, timer, carrying, presence and activity
facts. Object `id` and `parent` use exact decimal strings for their 64-bit tokens;
`variant` is the native object's factual variant. Local objects need visibility;
landmarks reveal their location but conceal unseen changing state. Arena held
posts use the same object observation contract as other modes.

`combat_enabled` is the simulation's combat gate. Arena, Timberline Gulch
and Coppermere report `match.active` from their round state. During a live
round, a movement drill can turn off combat and still test navigation.
Other modes can opt in through `AutonomousMatchContext::active` and otherwise
retain their existing gate. The native interaction checks still apply.
`evidence` contains at most 32 unexpired awareness records with their last-known
native point, confidence and observation times. It never substitutes an unseen
actor's current position. Evidence references cannot be used as live cast targets
unless that actor is also in the admitted contact set. Lua chooses which evidence
to investigate and when to stop searching.

`self.serial` is the within-world spawn serial for repeatable policy variation.
Use exact `ref` values for live target identity, and `serial` for formation or
patrol seeds; world-epoch bits must not change seeded replay decisions.
For actor-backed duties use `object.variation_id or object.id` for repeatable
tie breaks. The optional decimal variation token omits the world epoch.
Use only the complete `object.id` for command admission and remembered identity.

Commands request stop, route or local movement; explicit physical yaw/pitch;
focus; primary/release/secondary/guard buttons; sprint/jump/mount/dismount;
ability slots and their observed targets; or one observed object interaction.
The simulation rechecks liveness, visibility, range, capabilities, resources,
costs, cooldowns, collision and mode admission at commit. All movement goes
through the existing physical route/step owners. Boarding transfers observations
and interactions through the existing pilot/body relationship. Geometry exposes
bounded `distance`, `delta`, `offset`, `step` and `support` evaluations.
`support(point, hint, radius)` returns that requested point's supported,
statically clear floor or nil. Lua chooses any alternative candidate. The
query does not choose a tactical destination or plan a route.

A same-team, non-interactable `exit` with variant 3 describes a supported
jump-off point. The shipped object policy may route to it and request a jump
when moving near the edge. The normal command admission, air movement and
landing physics decide the outcome; a mode does not teleport the actor.

Local destinations are limited to 240 metres and route endpoints to 8192 metres;
the map's own support/clearance checks and bounded route scheduler still apply.
Long routes retain the requested supported endpoint. An ambient interpolation
through terrain is not substituted for an induced surface route.

Primary attacks use the explicitly requested physical look and ordinary native
contacts. `focus` records intent without invoking a native aiming heuristic.
A simultaneous primary/release request from idle is a quick tap; held charged
attacks use later release requests. Class effects and costs remain authoritative.
An explicit `secondary_target` requests the ordinary validated target cast;
omitting it uses physical aim. This does not invoke native tactical selection.

Lua chooses targets, preferred range, retreat, formations, objectives, report
responses, aim/lead, release timing and ability timing. It does not call native
advance/flank/guard tactics or a whole-bot function. The shipped policy is a
replaceable baseline; its mode strategy has no claim of complete battleground
parity. For example, it does not yet select vehicle boarding or seat roles.
Legacy native tactics remain for learned-controller compatibility and focused
mechanical fixtures, and are bypassed for script-owned actors.

The detailed copied-value and sandbox bounds are documented in the original
[policy API workshop](../experiments/bot-scripting/API.md). The integrated
extensions above apply to the normal runtime. `World::actor_control_report`
exposes selected policy, label, source identity, reason, error and scheduling
counters without a Lua or JSON dependency in interface code. Presentation may
observe it; it cannot mutate policy memory or authoritative game state.

## Validation

### Scripted strategy, terrain approaches and concealment

The stock core inventory composes `core:bot-strategy`, `core:bot-navigation`
and `core:bot-stealth` with its combat, object and report modules. These apply
to Scripted controllers. Learned models, checkpoint formats and training are
independent of these policies.

Strategy selects from admitted public/local object observations and ordinary
control posts before selecting combat targets. It prioritizes dropped friendly
flags, hostile carriers, a bounded escort/watch contingent, threatened posts
and useful cart presence. Actor/object identity varies duties deterministically;
nearby allied coverage discourages excess guards. Target selection preserves
damage-breakable control and avoids chasing unrelated contacts. Enemies in
firing range still warrant a combat response. Carriers continue home during a
fight, and guards retain their objective perimeter while facing distant fire.
Nearby copied sound evidence can still prompt a local investigation. No policy
receives an unseen hostile carrier's live position.

In a flag handoff, a scripted teammate close to the newly occupied enemy
stand observes the allied carrier and the public home stand. It can step
to the side to keep the return path open. The script submits a local
movement command to the same support, collision and movement checks as
other actions. The carrier retains normal delivery control.

Navigation retains a selected intermediate point through its native route.
Concealed actors can select supported ground beside a threatened approach,
including terrain outside a road. A displacement timer can choose a bounded
side step after a stall; failed/timed-out intermediate routes return to the
original destination. Support alone never proves a traversable route. Native
search, collision, slopes and movement speed retain authority. Coppermere's
concealed raiders can attempt a short terrain approach before falling back to
its surveyed roads; Tideglass retains its Landing stairs and post assignments.

Sneak-capable actors preserve concealment between contacts, seek exposed
support/ranged targets, flank outside an opponent's front, commit their feet
for an opener and spend an earned vanish reset before re-engaging. A close
unengaged target can warrant an immediate opener. An admitted Sap can instead
cover a physical side passage around an objective guard; allies avoid breaking
that control. Objective interactions deliberately reveal the claimant. Sap's
authored two-second duration does not promise enough time to finish a defended
capture channel. The observer publishes the existing carrying/control state,
own stealth timing/reset facts, and authored ability sneak/unaware/minimum-range
requirements; admission still checks every request.

The tactical inspiration is Blizzard's [Rogue overview](https://worldofwarcraft.blizzard.com/en-gb/game/classes/rogue):
concealed approaches, rear attacks and disengagement. The prototype's authored
abilities and rules determine the implementation; it does not add WoW abilities
or copy WoW's balance values.

`tests/scripted_strategy_checks.hpp`, run by `curved_bot_policy_tests`, exercises
physical objective progress past distractions, flag recovery/return, carrier
escort/interception, a concealed rear damage contact, terrain bypass, actual
Sap and control preservation, reveal/use admission, a 49-actor planning budget,
and a surprise-kill/vanish retreat. Receipts from the November 24 pass are under
`out/ai-strategy-20261124/`. Map opening/recovery checks remain necessary: these
focused fixtures do not establish whole-match winning strength.

`curved_bot_policy_tests` / CTest `bot_policies` covers the sandbox and command
boundary plus ordinary catalog/world attachment, same-executable replacement
and deletion, prepared-source immutability, no native fallback, explicit move
orders, actual native damage/healing and bounded scheduling.

The `building_routes` garrison fixtures explicitly select the legacy native
controller to exercise post assignment, seating, occupation and threat response.
The `closed_world` seam fixture tests that native controller and the installed
scripted controller separately. Native targeting retains its body-hit assertion;
scripted swordsmen must acquire the opponent and make an actual body or shield
contact, with successful policy execution. A shield block is a committed physical
contact and does not increment the separate body-hit counter.
