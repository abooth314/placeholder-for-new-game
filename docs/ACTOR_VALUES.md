# Native actor values

The canonical implementation is ActorValues. String names resolve to typed IDs
at UI/content boundaries. Simulation loops use typed IDs. Attack base damage,
range, cooldown, projectile speed and splash stay in attack definitions; native
actor multipliers affect damage, reach, recovery and healing.
Faction, controller and capability eligibility are typed properties.

| Name | Units; base/default | Legal effective range | Write policy / consumer |
| --- | --- | --- | --- |
| health.current | hit points; defaults to health.max at spawn | 0..effective max | Native damage/healing/death; setav/modav/damageav/restoreav |
| health.max | hit points; unit definition | 1..1000000 | Base + source modifiers. Lowering clamps current and raising preserves it |
| health.regen | fraction of effective maximum per simulation second, .02 by default | -10..10 | Positive recovery starts five seconds after damage. A negative rate drains to 1 HP |
| morale.current | fraction; defaults to 1 at spawn | 0..10 | Setav/modav. Tactical plans blend toward squad morale |
| morale.bias | fraction; 0 | -5..5 | Base + modifiers. Adjusts target squad morale before blending |
| movement.max_speed | metres/s; unit definition | 0..60 | Base + source modifiers, used by real surface movement |
| movement.velocity | metres/s actually travelled this step; horizontal component while airborne | 0..60 | Read-only |
| movement.jump_speed | upward metres/s; 6.3 for default jump-capable units | 0..36 | Requires Jump capability and respects the geometry's altitude limit |
| movement.sprint_multiplier | factor; 1.65 | 1..12 | Base + modifiers. Sprint caps at 60 m/s |
| movement.sprint_drain | stamina per simulation second; 18 | 0..10000 | Base + modifiers. Zero allows sustained sprinting while a pool exists |
| stealth.detectability | factor; 1 | 0..40 | Scales hearing and visual suspicion while sneaking. Battleground fighters use it to scale the distance at which they detect the actor. |
| mana.max | points; opt-in unit definition | 1..1000000 for casters; 0 without a pool | Base + modifiers for authored casters |
| mana.current | points; defaults to mana.max at spawn | 0..effective maximum | Native spending, regeneration and explicit console pool lifecycle |
| mana.regen | points per simulation second | 0..10000 | Base + modifiers; regeneration at 25% for 2.5 s after a successful cast |
| stamina.max | points; 100 for most movers, 0 for siege | 0..1000000 | Base + modifiers; zero disables sprinting |
| stamina.current | points; defaults to stamina.max at spawn | 0..effective maximum | Native sprint, thrust and guard spending; setav/modav/damageav/restoreav |
| stamina.regen | points per simulation second; 19 for most movers | 0..10000 | Base + modifiers; resumes one second after the last expenditure |
| rage.max, focus.max, energy.max | points; opt-in unit definition | 1..1000000 if authored, otherwise 0 | Base + modifiers for actors with the pool |
| rage.current, focus.current, energy.current | points; defaults to capacity at spawn | 0..effective maximum | Native recovery and console pool operations |
| rage.regen, focus.regen, energy.regen | points per simulation second | -10000..10000 | Base + modifiers. Negative values drain to zero |
| rage.per_melee_hit | points per hit; 10 for Swordsmen | 0..1000000 | Adds Rage when a primary melee hit deals health damage to a hostile |
| combat.damage_multiplier | factor; 1 | 0..100 | Base + source modifiers, applied to attack definition's damage |
| combat.damage_taken_multiplier | factor; 1 | 0..100 | Base + modifiers, applied to incoming typed attacks after armor matchup |
| combat.range_multiplier | factor; 1 | .01..30 | Shared by aim, targeting and AI plans. Absolute attack reach caps at 60 m |
| combat.cooldown_multiplier | factor; 1 | .01..100 | Base + source modifiers, applied to cooldown when an attack executes |
| support.heal_multiplier | factor; 1 | 0..100 | Base + source modifiers, applied to native healing |

For each base value: effective=clamp((base+sum(additive))*product(multiplier)).
All additions precede all multiplications. Base writes must lie within that
value's legal range; effective results clamp after aggregation. Non-finite
numbers, multipliers outside [0,100], absolute additive terms above 1000000 and
unknown/read-only value IDs are rejected.

A modifier has a source string, typed value, additive term, multiplier and
expiry tick. Same source+value replaces that one contribution. Different sources
stack. Removing a source removes only that source's contributions. Expiry 0 is
permanent; otherwise the modifier disappears at the beginning of the actor
phase when current tick >= expiry. Equipment uses equipment:<BaseId> sources.
At most 16 source/value contributions are retained per actor.

Reducing effective maximum health clamps current health; increasing it preserves
current health. Unrelated edits never heal or revive. Native healing is capped
by effective max and cannot revive a dead actor. Damage is nonnegative, clamps
at zero, and triggers immediate lifetime invalidation before slot cleanup.
Mechanical units have no passive health recovery and cannot receive healing
spells. Explicit console restoration remains available for them.
Changing a multiplier does not rewrite cooldown already in progress or damage
already snapshotted into an airborne projectile.

## Combat effects

Actors can carry any number of buffs and debuffs. Each record has a stable
numeric effect ID, an optional source actor reference, an expiry tick, a
positive stack count, and two finite numeric data values. Expiry 0 means
permanent. An effect disappears when its expiry tick is reached.
`World::apply_combat_effect` accepts custom IDs from 256 through 2147483647. Applying
the same ID and source refreshes that record in its current polarity. Different
sources can carry separate instances. `World::clear_combat_effect` clears the
specified ID and source. Custom data and stacks are available to native
handlers and combat observations. The combat model observes up to ten records
of each polarity per decision.

Effect IDs 1 through 7 are reserved for Ward, Aegis, Judgment, healing absorption, Sneak,
Vanish, and summoned provenance, respectively. `World::mark_summoned` adds an
indefinite provenance effect whose first data field is the actor's faction index
and whose optional source is the summoner. Ward, Aegis, Judgment, Sneak, and Vanish keep their
dedicated runtime handlers. `World::apply_healing_absorb` creates effect 4 in
the debuff list for an organic actor. Its first data value is the remaining
amount of healing it can absorb. A native heal spends that pool before it raises
health, consuming multiple instances in application order and removing any that
are exhausted. Radiance can spend absorption on a full-health target. Passive
health recovery spends it when recovery is due. Healing absorption and
damage-absorbing shields can coexist. Administrative health restoration writes
the health pool directly.

Inspection and console reads use these owners. Examples:

    set <RefId> movement.max_speed 4
    mod <RefId> spell:haste movement.max_speed 0.5 1.2 8
    unmod <RefId> spell:haste
    damage <RefId> 20

Legacy `set` edits base values. `setav health` uses the validated damage/heal
lifecycle; `restoreav` clamps to effective capacity and cannot revive or add a
missing pool. Damage/restore accept amounts up to 100000000. `tim` keeps the
target at 1 HP and `tgm` grants damage immunity. Explicit `kill` bypasses both. Armor is a
typed property edited with `setarmor`. See [Combat matchups](SIMULATION.md#combat-matchups).

Destructible fortresses use the same value storage, modifier rules, console
health operations, armor, and damage protections. They start with 2,600 HP
and zero passive recovery. Lethal damage runs the native ruin transition
and preserves the reference for inspection. The native rebuild restores
health to the effective maximum once the site is clear.

Mana is authored per unit, with zero capacity/regeneration by default. Each
attack has an optional native mana_cost, paid once only after its effect or
projectile is admitted. Failed targets, blocked casts, cooldowns and exhausted
budgets consume no mana. AI, Lua-controlled and possessed actors use this same
cost/cooldown path. Clerics start with 85 mana, regenerate 4.2/s and spend 15
for 22 healing on a 2.4 s cooldown. Ward costs 1.25 times the primary mana cost
with a minimum of 6. The shield absorbs 1.25 times the primary heal scaled by
`support.heal_multiplier`, clamped to 1â€“60. Arcanists start with 162 and
regenerate 6.5/s at full rate. Regeneration pauses while the primary cast is
held. A minimum-charge bolt costs 18 mana, a full charge costs 31.5 and a
proximity rune costs 24. Swordsmen, archers and catapults have no mana pool.

The Swordsman enters with 0 of 100 Rage and loses 2 points per simulation
second. The Archer starts with 100 Focus and recovers 5/s. The Infiltrator
starts with 100 Energy and recovers 10/s. Each pool clamps between zero and
its effective capacity. The HUD and combat model use the actor's ability
resource alongside health and stamina. A unit with multiple authored ability
pools displays and observes the first available in Mana, Rage, Focus, Energy
order.

The shared **Overhead resource bars** setting defaults to on for every mode.
The stack shows health, the actor's ability resource, and stamina from top to
bottom. A dim track marks a pool the actor does not have.

The unit's `initial_values` object can set the spawn amount of any current
pool and `morale.current`. Initial values are absolute points for pools and
a fraction for morale. See [Unit definitions](CONTENT.md).

Sprint applies to grounded player movement. Spending begins on accepted sprint
movement, resumes from depletion at 12% capacity (or enough for a full step,
whichever is higher), and honors god mode. Tactical morale affects the decision
to break contact while locally outmatched. Lua receives native health observations
and returns intents through its existing bounded API.

Mounted travel evaluates twice the current `movement.max_speed` base before
applying its source modifiers. `Actor::movement_speed()` composes that travel
bonus with Dazed, while `movement.velocity` reports the committed physical
movement. Sprint admission uses the native riding state.

## Prepared abilities and statuses

Enabled packs may declare schema-1 `modules/combat.json` with a `files` array
of pack-relative combat definitions. A definition file contains schema 1 and
optional `abilities`, `statuses`, `tuning`, `armor_factors` and `armor_sounds`.
Reads use the selected PackInputs, containment, byte bounds and selected-byte
fingerprinting. Modules are bounded to 128 KiB, definition files to 1 MiB and
Lua source to 64 KiB. The selected catalog permits 256 ability programs, 256
statuses and 256 tuning entries. Missing modules preserve ordinary schema-v1
packs.

Built-in extra-slot metadata remains in `assets/core/class_abilities.json`.
Its 18 programs, associated statuses and combat tuning are in
`assets/core/combat/`. New abilities declare a `definition` object inside
their program, containing name, description, cost, cooldown, range and optional
amount, duration, radius, factor and charges. They need no AbilityKind or native
switch. Optional `legacy_kind` preserves an observation alias. A metadata-only
legacy definition resolves its kind through the authored core program and
rebinds its numeric parameters.

For example, a pack can define a new periodic heal:

```json
{"schema":1,"statuses":[
  {"id":"example:regrowth","duration":5,"amount":4,"period":1,
   "first_pulse":1,"inclusive_end":true,"healable":true,"scale":"healing"}
],"abilities":[
  {"id":"example:regrowth",
   "definition":{"name":"Regrowth","cost":12,"cooldown":7,"range":15},
   "resource":"mana","requires":["heal"],
   "target":{"relation":"ally","self":true,"healable":true,"injured":true},
   "operations":[{"op":"status","select":"target","status":"example:regrowth","link":true}],
   "script":"regrowth.lua"}
]}
```

The optional script returns a function receiving copied `source`, `target`,
`health` and `max_health` observations and an actions table:

```lua
return function(context, actions)
    actions.action(1)
end
```

`actions.action(index)` stages a one-based operation from that definition.
At most sixteen distinct operations may be selected; repetition and invalid
indices fail the whole request. Without a script all operations are staged in
authored order. Text is compiled during content preparation with the pinned
restricted Lua VM; the callable is retained per world and definition. Chunk
execution, registry retention and invocation are protected. The shared memory
and instruction budgets apply. Contacts and pulses use prepared native
descriptions and have no per-hit Lua callback.

Targets declare relation (`none`, `ally`, `hostile`), self eligibility,
healable/injured/unaware/dispellable filters and an optional bot health threshold.
The native owner checks lifetime, diplomacy, visibility, intrinsic range and
line of sight. Explicit handles, player aim and bot selection use those same
rules. `requires` contains typed capabilities. `weapon` can be `any`,
`melee`, `projectile`, `physical-projectile` or `heal`.
`resource` selects `mana`, `rage`, `focus`, `energy` or `ability`
(the existing Mana/Rage/Focus/Energy order). Costs never create a missing pool.

| Operation | Native boundary |
| --- | --- |
| `damage`, `heal`, `restore` | Typed damage/armor, healing or a named current pool; native absorption, health, hit credit and death |
| `status`, `clear-status`, `dispel` | Definition identity and duration/amount overrides; native modifier capacity and source cleanup |
| `interrupt` | Real weapon/rune wind-up and optional stagger; `only_preparing` preserves Shield Bash |
| `move-supported` | Forward, ally-front or target-flank goal; existing sampled support route and body clearance |
| `leap` | Existing jump admission and authored backward distance/vertical-speed cap; native gravity, flight and collision |
| `raise-guard`, `conceal` | Real shield and supported concealment states; native contact and awareness |
| `prime-arrow`, `prime-melee` | One native arrow body hit or damaging melee contact; shield and solid hits do not apply the status |
| `field` | Support-bound periodic typed damage; native footing, height, distance, visibility and allegiance |
| `detonate` | Existing owned, armed rune aim/range admission and native burst |

Selections are `self`, `target`, `allies` and `hostiles`. Area selection
uses native distance/sight and stable RefId order. A plan admits at most 1,024
expanded actions, one supported motion/leap/detonation and one field. Parameters
may bind immutable metadata with `$amount`, `$duration`, `$radius`,
`$range`, `$factor`, `$cooldown` and `$charges`. Scaling is explicit:
`none`, `damage` or `healing`. Contact plans apply unscaled target statuses
from immutable recipes, while native projectiles retain launch damage, source,
faction and hit credit. A contact status can outlive its caster.
`charge_on_judged_contact` grants a program's `charge_status` on the existing
validated melee/Judgment contact, without dispatching by the ability's ID.

The full plan is preflighted with native actor-value copies, including real
modifier capacity, before effects, spending, cooldowns, gestures or sounds.
Rejected targets, script/budget errors, impossible routes, field overflow and
late modifier failures commit nothing. Accepted plans spend once and execute in
selected order. A secondary recipient killed by an earlier committed native
reaction is skipped; a committed plan never later reports rejection.
Presentation overflow drops feedback without changing outcomes.

A status defines beneficial polarity, dispel eligibility, optional organic
healing eligibility, duration, modifiers, pulse timing and reactions. Pulses
heal, apply typed damage or restore a named pool. Damaging pulses require a
live hostile source; healing snapshots can continue after source death.
Reactions include bounded damage redirection, heal-and-pass charges and healing
absorption. Disabling statuses may break on health damage. Dispel, clear,
competing-source replacement and expiry remove their own modifiers.

`scope: "actor"` replaces competing sources of the same status.
`scope: "source"` retains independent source instances. Same-source
`refresh` is `replace` (replace snapshot and pulse schedule), `refresh`
(extend expiry while preserving snapshot/schedule) or `add` (add stacks up to
`max_stacks` and replace the snapshot). Additive modifiers scale by stacks;
multipliers compose once per stack. Source-scoped modifier keys contain the
exact source RefId. Zero source is a valid unsourced instance. Renew replaces
competing sources; Wound Poison healing absorption retains separate sources.
Mending passes remaining charges, original expiry, source and snapshot.

Expiry is exclusive by default: current tick >= expiry removes the record.
`inclusive_end` adds one scheduler tick for a final pulse at the authored
duration. Renew snapshots healing strength on cast, pulses at +30, +60, +90,
+120 and +150 ticks and expires at +151. Same-source replacement restarts that
schedule. There is no activation pulse.

`World::apply_content_status(target, status_id, source)` gives pickups and
matches the same validated path. Source is optional; a supplied source must be
a current lifetime with appropriate diplomacy. Built-in `core:swiftness`,
`core:renewal` and `core:fury` are reusable pickup statuses. Modes with
different balance declare their own IDs and numbers.

Status `observation_id` is optional. Its default is a deterministic namespaced
FNV-1a identity in the custom range. Explicit IDs and hash collisions are checked
across the selected set; pack order cannot renumber effects. IDs 1 through 15 retain
their aliases. The model's field order, numeric aliases, two effect data values
and input/output/checkpoint layout remain unchanged. Definition identity,
pulse tick and modifier override live outside that model layout. Events and
gestures publish world-lifetime `presentation_id` views for visual/audio
bindings.

`combat/tuning.json` owns Ward/Aegis timing and costs, Judgment range/damage/
slow/cooldown, rune costs/arming/lifetime/radii, stealth balance and arcane pulse
tuning. The 5-by-5 `armor_factors` matrix follows damage-type rows and armor-type
columns; `armor_sounds` follows armor order. Replacing an existing definition
or tuning value requires the pack's replacement permission. Unknown tuning,
invalid bounds and unresolved armor sounds reject the candidate. Curved-space
queries, projectile sweeps, body/guard contact, jump/flight, directional Aegis
and rune draping remain native physical evaluators.
