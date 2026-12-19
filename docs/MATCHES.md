# Pack match rules

The session manifest and `modules/matches.json` are editable runtime content.
Installed core/battlefield packs and explicitly enabled user packs use the same
preparation path. The native application discovers their title entries before it
constructs a world. A selected session passes the actual user directory into its
catalog load, including the dedicated battlefield clients.

An independent session names `map`, `scenario` and `rules`:

```json
{"id":"relay:beacon", "name":"Beacon Relay", "description":"Hold the signal.",
 "map":"relay:field", "scenario":"relay:duel", "rules":"relay:beacon"}
```

`native_rules` selects an installed physical adapter and its individual view.
An enabled user pack can reuse an adapter advertised by an installed bundled
session; it must supply its own `rules` binding. Every dedicated title launcher
carries that binding into a catalog-local immutable selection. The selector
checks the adapter's capabilities and fixed physical team/site shape. Tuning,
control rules, prepared programs, pickup actions and HUD labels resolve the
selected ID. A missing or incompatible selection fails with context. The
selected ID also contributes to the world fingerprint. Independent compositions
use `rules` without an adapter. Arena presets
declare the `arena` capability and appear in the shared Arena library; the
player's saved presets and drafts continue to override their stock defaults.

`modules/matches.json` has schema 1 and optional `definitions` and `files`
arrays. A referenced file has schema 1 and a `definitions` array. Each definition
has an ID, name, capabilities and optional control rules, objective sites,
pickup actions, tuning tables, labels and a pack-relative Lua `script`.
`tests/fixtures/content-matches/beacon` is a complete independent example.
`tools/matches/author_rules.py` is the explicit authoring source for the shipped
JSON. Neither the build nor the game executes that authoring tool.

The native capabilities are `control`, `flags`, `kills`, `carts`, `destruction`,
`respawn` and the Arena preset capability. The shared match host validates live
handles, team membership, physical ground distance, normal height, visibility,
mount/swim/airborne state and uninterrupted channel progress. An objective
point is Fermi `[east,north]` in metres, resolved against native supported ground.
Cart waypoints are requests to the native supported movement evaluator. They
are not a chart-space movement integrator. Destructible objectives bind an
existing native damageable prop; content does not infer damage from a drawing.
Dedicated shipped adapters retain stacked floors, gates, transport, route
topology and their original input/diagnostic consumers.
An objective can name an existing instance with `object`, or supply a procedural
`visual`, `yaw` and `scale`. The latter uses an explicit map with
`generate_scenery:false`, preserves its authored buildings and prepares native
objective placements before World and Renderer construction. Flags and carts
receive native kinematic props. Their movement and enable/faction state are
observations of authoritative match state. A bound cart advances its rule
position only after native prop movement succeeds.

Control rules author the team/site count, cap and warning, channel and claim
ticks, banner delay, income tables, time limit and award order. `held_ticks`
preserves a per-team income clock across changes in the held-site count.
`periodic` uses a common scheduled deadline. All ticks are native 30 Hz ticks.
Coppermere's physical channel uses its authored `channel_drift` tolerance for
passive displacement. Deliberate movement input, health damage, an unavailable
flag or an unfinished weapon action can still interrupt or reject a channel.
Repeated Activate presses preserve a live channel's progress. A nearby flag
consumes the interaction context even while unavailable, so that attempt does
not activate an unrelated bench or workstation. Its HUD explains pending team
claims, already owned flags, banner changes, god mode, damage and weapon recovery.
Coppermere uses `income_then_capture`; a winning award freezes that tick's
pending captures. Tideglass uses `capture_then_income`; newly secured posts
participate in that tick's award. Both settle a tie/result once.

The individually styled Coppermere and Tideglass HUDs observe a shared read-only
objective projection. Other dedicated HUDs resolve their objective, cart, depot
and switch labels from the prepared match definition. Actor input, controller
focus, target validation, camera axes and rendering geometry stay native.
Mode event call sites send committed semantic event indices through
`Audio::emit_mode`. Generic match notifications resolve `<rules-id>:<event>`
audio bindings, and both paths publish preparation/battle/complete phases.

## Prepared match program

A script returns `function(event, state)`. Compilation occurs during content
preparation, with the pinned text-only Lua VM. A session retains the callable in
its bounded VM. The restricted libraries, 2 MiB allocator and 20,000-instruction
budget are shared with the prepared Lua contract. No OS, files, network,
unbounded actor query or mutable native object is exposed.

`event` contains `kind`, zero-based `team` and `objective`, `amount`, `tick` and
optional timer `key`. `state` is a copy with zero-based `scores` and `owners`
tables, a persistent named integer `values` table, copied native `observed`
integers and selected numeric `parameters`. Event kinds include `start`,
`assaulted`, `defended`, `captured`, `channel_interrupted`, `income`, `timer`,
`kill`, `death`, `respawn`, `flag_take`, `flag_drop`, `flag_return`, `flag_reset`,
`flag_delivery`, `cart_owner`, `cart_arrival`, `route_switch` and `destroyed`.
Final results are published to observers after native settlement.
The Coppermere and Tideglass control adapters run the selected prepared program
against the same `ControlMatch` primitive, with start, capture, assault,
defense, income and timer events. Physical channel checks and separate views
remain in use. The same-field fixture contains two separately named programs:
one assigns the first control to team zero and wins at three; the other assigns
it to team one and wins at seven.

Gulch, Stormglass, Kilnwater, Cinderlock, Valley and Saltwake use one
`MatchPolicyBridge`. Their shipped `matches/rules.lua` recipes decide capture,
resource, kill and ore awards, reinforcement penalties/income and terminal
results. The bridge receives committed physical observations, stages the
policy, clamps finite counters to their native caps, preserves unlimited
sentinels and rejects changes to physical objective ownership. Native adapters
publish the accepted plan and retain their carrier, contact, route, traversal,
officer, vehicle and capacity checks. They expose `policy_error()` for a failed
handler. Successful handlers can defer the normal result or choose a different
valid winner. Module-free packs keep the original native fallback.

The bridge admits at most 32 program calls and eight due timer callbacks per
native tick. Equal-deadline timers execute in key order. A terminal result
blocks further plans. Gulch's existing score/target console explicitly reopens
that policy state when resuming a completed match.

| Operation | Native admission |
| --- | --- |
| `native.score(team, points)` | Valid team, nonnegative bounded integer, authored score cap |
| `native.penalty(team, points)` | Valid team and bounded nonnegative integer; counter floors at zero, unlimited counters remain unlimited |
| `native.owner(objective, team)` | Valid objective and team, or `-1` for neutral |
| `native.timer(key, delay_ticks)` | Bounded key and positive tick delay; deterministic key order for equal deadlines |
| `native.set(key, integer)` | Bounded key/value and state collection |
| `native.finish(winner, reason)` | Valid team or `-1` draw; one terminal result; no later actions in the same plan |

Each call stages at most 64 operations. Script failure, budget failure or an
invalid operation discards the entire list. The host revalidates the complete
score/ownership projection before committing it. A failed handler keeps native
objective behavior and reports its source error. Script state intended to
survive events belongs in the copied native `values` table.

## Pickup actions

A match's `pickups` array contains named native action recipes. A recipe can
reference a combat-owned `status` ID, or author finite source-owned modifiers
and health/mana/stamina restoration fractions. A status-only recipe executes
through `World::apply_content_status`. Composed modifier capacity is preflighted
before publishing any modifier. Periodic restoration authors first/period/end
ticks and whether damage interrupts it. The final pulse is inclusive. The six
shipped pickup consumers share this scheduler while retaining their separate
contact, selection and reappearance policies. Their original modifier sources,
durations and amounts are preserved.

## Bounds and acceptance

Preparation admits at most 64 match definitions, 32 objectives per definition,
12 teams, 16 pickup definitions, 128 named tuning/label tables, 512 numbers per
table, 256 cart waypoints, 64 state values/timers and 64 operations per event.
JSON reads are bounded to 2 MiB, script reads to 64 KiB. Reads use selected,
contained `PackInputs` and contribute their bytes to the catalog fingerprint.
Duplicate keys, invalid references and replacement without `replace:true`
reject the candidate. Old module-free packs retain their native fallbacks.

The native target is `curved_content_matches_tests` / CTest `content_matches`.
It covers both award orders, the winning-award boundary, single settlement,
Lua rollback and budgets, discovery and changed script bytes, native channel
interruption, pickups and two independent World/session lifetimes.

The additional native target is `curved_match_family_tests`. Its six CTests
are `content_match_family_gulch`, `content_match_family_stormglass`,
`content_match_family_kilnwater`, `content_match_family_cinderlock`,
`content_match_family_valley` and `content_match_family_saltwake`. Each prepares
the normal shipped program and checks its original scoring/result choice,
including Cinderlock's simultaneous tie and Valley's unlimited tickets. It
discovers a separately named policy from `family-policies`, then runs the stock
and alternate selection against the same native battlefield, props and teams.
Both use a one-tick preparation for bounded verification. The alternate
authored timer changes a counter and chooses team one's result through the
native clock. Per-family simulation receipts are separate from rendered
control/composed-host acceptance under `matches/families/`. These tests do not
claim rendered or physical input evidence.

The shared build writer can also run the rendered normal-consumer acceptance:

```powershell
# In a fresh test-owned user directory, copy the beacon fixture to mods/beacon
# and write {"schema":1,"enabled":["beacon"]} to enabled-mods.json.
curved_world.exe --assets <runtime-assets> --user <test-user> `
  --pack-match-diagnostic relay:beacon --output <task-output>
```

This uses the title's normal Battlefields activation path, renders the scored
result, returns through the shared UI request handler, destroys the world and
launches again in the same process. It writes two compact entry/result frame
sets and `pack-match-entry.json`. It uses a hidden window and silent audio.
The return request is diagnostic automation; it is not physical controller or
human listening evidence. Qualification owns the preserved executable hash,
build receipts, rendered inspection and integrated test outcomes.

For the same physical field with different rules, install
`tests/fixtures/content-matches/same-field` as a fresh enabled `rules` folder and
run the same diagnostic with
`--pack-match-diagnostic relay_rules:first,relay_rules:second`. It activates both
normal title entries and their existing Watch/result/Return to title UI. The
receipt asserts equal native flag anchors, terrain vertex count and prop count,
different selected fingerprints, scores and winners, in the same process.

## Native transition inventory

The shared primitive owns control-site capture/income and the composed host's
flags, routes, destruction, timers and settlement. These dedicated branches
still implement physical or mode-family transitions. Their quantities and
exposed priorities resolve the selected pack definition; they are not selected
by a rule-definition ID switch.

| Adapter | Named native transitions remaining |
| --- | --- |
| Coppermere/Tideglass | `Match` admits and interrupts physical channels, opens native gates, chooses supported respawn sites and publishes prop revisions. `ControlMatch` owns deterministic transition order. The selected Lua handler can set owners, award score, schedule timers and finish. |
| Gulch | `flag_action` and `update_flags` retain two-home-flag delivery eligibility and drop/return/reset. A validated capture event enters shared policy scoring; the selected program decides the target result. The console keeps its native score/target and resume behavior. |
| Stormglass | `count_control` and `update_flag` retain population integration, carrier admission and delivery at an owned court. The selected program consumes validated resource/delivery awards and chooses the result; native commitment clamps the authored cap. |
| Kilnwater | `record_damage`, `settle_deaths` and `award_participation` retain attributed fighter/guard eligibility and rank-credit membership. The selected program receives committed kills and cap/clock result events, decides scoring and settlement, and preserves first eligible casualty ordering. |
| Cinderlock | `update_points`, `advance_cart`, `update_control` and `update_carts` retain switch/route arrival, supported cart motion and terminal replacement. Shared policy stages both teams' residual/delivery awards together and decides the result, preserving simultaneous ties. Route geometry belongs to landscape. |
| Valley | `update_sites`, `resolve_assault` and `record_deaths` retain site eligibility, officer admission, marshal/ward removal and native destruction. Shared policy receives casualty/captain/tower penalties, mine income and observed general/ticket state to decide reinforcement changes and results. |
| Saltwake | `update_nodes`, `update_gates`, `update_bombs` and `update_vehicles` retain keep access, commander eligibility, transport and native destruction. Shared policy consumes committed death/gate penalties, resource income and commander/ticket observations; the native match commits its chosen result. |
| Arena | `ArenaMatch` retains round, life, spawn and elimination transitions driven by the selected `ArenaRules`. Stock and additional pack presets are prepared content; saved player rules keep precedence. |

The six family adapters accept independently named prepared policies with the
same declared physical capability shape. Lua does not directly move carriers,
carts, garrisons or vehicles. A different objective composition uses the
composed host or the control-site adapters when their physical shape fits.
Physical controller operation, other platforms and human listening remain
separate evidence requirements.
