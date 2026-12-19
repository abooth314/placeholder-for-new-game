# Isolated bot policy API 1

The script entry returns `function(observation, memory)`. Values are copied;
scripts receive no pointers, mutable native objects, world writer or filesystem.
Each pilot owns its VM and explicit committed memory. Immutable prepared source
can be shared. Native gameplay state always belongs to World.

```lua
return function(ctx, memory)
    local opponent = nil
    for _, contact in ipairs(ctx.contacts) do
        if contact.relation == -1 then opponent = contact; break end
    end
    local command = {}
    if opponent then
        local d = geometry.delta(ctx.self.position, opponent.position)
        command.look = {yaw = math.atan(d[1], d[3]), pitch = 0}
        command.focus = opponent.ref
        command.primary = opponent.distance <= ctx.self.attack.range
    end
    return {command = command, memory = {last = opponent and opponent.ref or 0},
        next_ticks = 1, reason = "Example decisions"}
end
```

## External package

The caller supplies ordered `PackSource` roots and a relative manifest path to
`load_package`. Reads use the existing bounded, contained `PackInputs` owner.
Duplicate JSON keys, unknown fields, escaping paths, oversized sources, malformed
Lua, undeclared selected policies and unapproved overrides fail preparation.
The immutable candidate publishes only when all selected inputs validate.

| Record | Fields and meaning |
| --- | --- |
| Manifest | `schema:1`, optional `modules`, `policies`, `bindings` |
| Module | Namespaced `id` and pack-relative editable Lua `source` |
| Policy | Namespaced `id`, display `label`, pack-relative Lua `source`, optional copied `parameters` object |
| Bindings | Nullable `default`; nullable policy IDs in `units` and `factions` maps |
| Selection | Unit binding, then faction binding, then external default; explicit null selects nothing |

`require(module_id)` loads only a module explicitly declared in this prepared
package. Its source runs under the caller's remaining instruction allowance.
Module cycles and absent names fail. There is no path search or Lua `package`.
Deleting all entries and setting the default to null is valid. Restart/recreate
the standalone host to adopt a changed immutable package. Live reload is not
implemented.

## Observation

| Value | Meaning |
| --- | --- |
| `tick`, `seconds`, `step_seconds` | Native clock and physical fixed step |
| `self` | Pilot's actual live body values and public equipment metadata |
| `home` | Native deployment point; a map fact, not an assigned tactical goal |
| `contacts` | At most 96 currently visible live actors within 60 native metres, sorted by distance then RefId |
| `projectiles` | At most 24 visible projectiles within 24 metres, with current/previous native points, hostility and physical radius |
| `objectives` | Copied native outpost facts: ID, position, owner, activity, contest state and radius |
| `objects` | At most 96 observations from the existing mode object owner; exact string token, kind, native point, visibility and state-known flag |
| `reports` | At most 32 unexpired same-team interpreted reports with known site or currently visible target position, revision, kind, role and expiry |
| `mode` | Optional bounded copied facts supplied by a mode adapter; the stock scripts accept `mode.objectives` |
| `parameters` | The selected policy's external JSON parameter object |

Every actor record contains exact integer `ref`, content `unit`, faction index,
squad membership, native `position`, current/maximum health, base/effective
movement speed, mana, stamina, body radius, native yaw/pitch, capabilities,
disabled/airborne/sneaking/riding/casting/swimming flags, guard and ward values,
cooldowns, attack metadata and current weapon phase/timing. Contact records add
`relation` (-1 hostile, 0 neutral, +1 ally), native distance, a physical tangent
`delta` and transported physical `velocity`, both ordered east/up/north.

The self record additionally contains the dynamically equipped `abilities`
array. Entries contain slot, content ID, cost, actual resource amount, range,
radius, amount, remaining cooldown, authored target relationship/self/injury
constraints, and the authored `bot_rule` hint. Lua interprets that hint. Native
code never runs `class_ability_context` to choose whether a scripted cast is
useful. Actual admission still checks capabilities, status gates, geometry,
target eligibility, resources, cooldown and charge state.

`available` on an ability is a read of native admission gates, not a tactical
recommendation. A script separately evaluates target utility and effect-specific
opportunities. Self-owned placed fields expose position, arming clock, remaining
lifetime and damage, allowing Lua to choose when to request a detonation. The
record also exposes current measured speed, in-combat/indoor flags and physical
route failure; Lua decides how to respond to those observations.

Visible snapshots never disclose a hidden opponent just because the world
stores it. Selected actor IDs must occur in the copied observation or identify
self. Native commands re-resolve the full current handle and recheck gameplay
eligibility. A retired identity cannot resolve to a replacement actor.

Mode object tokens are decimal strings because existing mode IDs use all 64
bits, including values above signed Lua integer range. Visible or explicitly
public object state includes owner, availability, occupancy, contest/carry/drop/
breach flags, health/progress/timers, interaction radius and physical rig
capabilities. An unseen landmark exposes its map location and kind but omits
dynamic state. Unseen local objects are omitted. The native adapter never
chooses which object or report a policy should prefer. The example pack's
`objects.lua` and `reports.lua` make those choices themselves.

## Native geometry functions

These run only inside a policy invocation and operate in the active native
flat, hyperbolic or spherical metric. A point is an array `[t,x,y,z]` in native
dimensionless coordinates, not a Cartesian screenshot position.

| Function | Arguments, result and limits |
| --- | --- |
| `geometry.distance(p,q)` | Two valid native points; returns ambient geodesic metres |
| `geometry.offset(p,east,up,north[,yaw])` | Evaluates the requested physical tangent offset in p's frame; offset norm at most 240 m; returns a native point |
| `geometry.step(p,q,metres)` | Evaluates the signed ambient geodesic step from p toward q; absolute requested length at most 120 m; returns p for coincident endpoints |
| `geometry.delta(p,q)` | Returns the physical logarithm in p's east/up/north frame, in metres |

Invalid points, non-finite numbers and excessive offsets raise a bounded error.
These functions do not choose a target, goal, distance, formation, route,
intercept horizon or action. The surface navigation service separately admits
routes and locomotion against terrain, structures, supports and body clearance.
An ambient step is not an induced surface route.

## Returned commands and memory

| Field | Meaning |
| --- | --- |
| `command.movement` | `stop`, `route` or `local`; default stop |
| `command.destination` | Required native point for route/local; at most 240 m from the planning origin |
| `command.focus` | Optional exact observed actor RefId; no native target selection |
| `command.look` | Requested physical `yaw` and `pitch` radians; pitch in [-pi/2,pi/2]; native turn/contact mechanisms still apply |
| `command.primary` | Held ordinary primary input; requires explicit look for aimed execution |
| `command.release` | One-tick ordinary charged-weapon release request |
| `command.secondary`, `secondary_target` | One-tick secondary request and optional explicit observed target |
| `command.guard`, `sprint` | Held ordinary requests; resource/status/physical admission remains native |
| `command.jump`, `mount`, `dismount` | One-tick requests; contradictory ride requests reject the reply |
| `command.abilities` | Up to three distinct `{slot:1..3,target:observed_ref}` requests; no native utility selection |
| `command.use` | One-tick exact observed usable object token; native code refreshes observation, range and availability before the existing mode's validated use callback; other action requests wait because use can replace the body |
| `memory` | Optional JSON-like object, at most 64 top-level keys and 8 KiB |
| `next_ticks` | Integer planning interval 1..90; default 1 |
| `reason` | Optional diagnostic string, at most 240 bytes |

The command, memory and diagnostic reason commit together only after full
validation. Unknown keys, invalid handles, duplicate slots, non-finite numbers,
cycles, metatables, sparse/mixed tables or excessive result depth/nodes reject
the whole reply. Scripts cannot directly deal damage, change values, grant
resources, bypass cooldowns or declare match results.

The fixed-step host admits at most 16 plans per tick, prioritizing the oldest
successful planning turns so later actors are not starved. Valid held commands
have a bounded lifetime of at least 32 ticks, or the requested cadence plus
three ticks. One-tick edges never repeat while a pilot waits for its next turn.
A failed call discards its VM and commands and retains only previously committed
explicit memory; retry is delayed 15 ticks. Missing policies idle immediately.

The existing prepared Lua sandbox limits each pilot VM to 2 MiB and each load or
call to 20,000 instructions. No OS, I/O, network, dynamic loading, coroutine,
debug, error-catching or random API is exposed. Source is at most 64 KiB per
file. Policy results are at most eight nested levels and 1,024 nodes. The
diagnostics owner exposes policy identity/label, source fingerprint, plans,
errors, deferred turns, latest reason/tick and committed memory for an explicit
future inspector. Selecting a bot does not activate a debug overlay.

The candidate `World::controller_objects(handle)` and
`World::use_controller_object(handle,id)` expose reusable observation and
interaction admission over the existing mode-owned object callbacks. They do
not require a learned model or choose goals. `ballistic_gravity(attack)` exposes
the existing physical trajectory calculation as copied weapon metadata so
Lua does not need to guess a second gravity value.

## Candidate native owner API

| API | Responsibility |
| --- | --- |
| `ActorControlSource::owns(world,handle)` | Identify the explicitly controlled live bodies without choosing their actions |
| `ActorControlSource::sample(world,handle)` | Supply a typed control frame; the Lua runtime applies its own bounded planning scheduler |
| `World::set_actor_control_source(source)` | Own/replace the provider and clear old uncommitted frames; explicit null detaches the provider, so package deletion must use an empty Runtime rather than this ownership operation |
| `World::actor_controls(handle)` | Borrow this tick's copied control frame for native physical consumers |
| `World::externally_controlled(handle)` | Query current non-player control ownership |
| `World::controller_objects(handle)` | Copy admitted mode observations with knowledge/visibility classification |
| `World::use_controller_object(handle,id)` | Refresh and validate a selected object's identity, knowledge, availability and range before its owner executes use |
| `World::controller_ability_available(handle,slot)` | Read native equipment, status, resource and cooldown admission for a zero-based equipped slot; no utility policy |
| `ballistic_gravity(attack)` | Evaluate the existing authored ballistic acceleration independently of controller selection |

No API reads a policy filename or shipped policy ID. The current Runtime claims
scripted non-player field bodies and preserves independently selected neural
controllers. Wildlife movement, learned teacher policy and complete vehicle
piloting remain separate entries in the migration inventory.
