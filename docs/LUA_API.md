# Lua native policy API 1

Ordinary scripted bots use the content-owned [bot policy contract](BOT_POLICIES.md).
That provider owns complete decisions and fails idle. The older tactical intent
binding documented below remains a compatibility binding for legacy fixtures
and learned-controller support; it is bypassed for script-owned actors.

The sandbox uses Lua 5.4.9, a 2 MiB tracked allocator per behavior and a
20,000-instruction budget per load or planning call, with a hook every 100
instructions. Text source is limited to 64 KiB. Each file must return one
function. Policies run on staggered actor plans, at most sixteen calls per
native tick. There is no per-hit/projectile callback or writable Lua simulation.

## Prepared scripts

`prepare_lua(source, origin)` compiles editable text once during content
preparation with the pinned Lua version. It returns an immutable, shareable
`PreparedLua` containing process-local bytecode and the source's versioned
identity. Pack-supplied binary chunks are rejected. Source remains limited to
64 KiB and compiled bytecode to 256 KiB. Syntax, allocation and execution errors
include the source origin. Bytecode is neither installed nor accepted as a
portable pack format.

`PreparedLuaVm` supplies the same sandbox libraries, 2 MiB allocator and
20,000-instruction budget to every binding owner. `state()` exposes the opaque
Lua state at the binding boundary; `reset_budget()` starts a fresh invocation
budget. `push_chunk(prepared)` loads trusted prepared bytecode and leaves one
executable chunk on the stack without executing it. The domain calls that
chunk under `lua_pcall`, or uses `call(argument_count, result_count)`, which
resets the budget, protects execution, restores the caller's stack prefix on
failure and reports the origin. Binding installation and allocation-heavy
native API work also run inside a protected call. Lua headers stay at these
interpreter boundaries.

Tactical definitions keep their prepared chunk in the catalog. A world's policy
VM executes it once and retains the returned callable in its registry across
planning calls; it neither reopens the source file nor recompiles text. Manual
native definitions without a prepared chunk still compile bounded text through
the same helper. Deployment and combat-policy setup use this shared preparation
and protected VM as well. A bad tactical call discards its partial decision and
preserves the existing native fallback only in that legacy binding.

Combat and match bindings belong to their native domain owners. They stage
bounded typed requests while a prepared callable executes. A successful script
return alone does not authorize an outcome: the native owner revalidates the
complete transaction and commits it. A failed or rejected cast plan commits no
effects, resource costs or cooldowns. Physical integration, combat admission,
tick scheduling and result publication remain native.

## Tactical policy sandbox

Base/table/math and limited string libraries are available. No OS, I/O,
package/module loading, network, debug, coroutine, load/loadfile/dofile,
collectgarbage, print/warn, pcall/xpcall, string pattern matching/dump, or random
functions are exposed. Error-catching functions are removed so a script cannot
catch the instruction hook and continue indefinitely. Host data are copied
tables, not pointers/userdata. Standard C-library operations are constrained by
the memory/source/input limits; this is a prototype policy sandbox, not an
isolation boundary for adversarial native code.

The function receives self:

| Field | Meaning |
| --- | --- |
| ref | Live RefId, exact Lua integer; no storage index |
| health / max_health | Native current/effective maximum hit points |
| ignore_injured | Authored per-unit exception option |

Actual exposed functions:

| Function | Context, arguments and return | Failure and timing |
| --- | --- | --- |
| native.observe(radius) | Current policy actor; finite metres in [0,24]; returns up to 24 nearest observation tables | Invalid range/context raises a bounded error; snapshot from this planning phase |
| native.guard(ref) | Observed live allied healer RefId; actor must have guard capability; returns true | Invalid eligibility/lifetime/capability raises error; native owner revalidates before applying |
| native.advance() | No arguments; returns true and selects normal company behavior | Commits the native fallback/company plan after successful return |
| native.flank() | No arguments; returns true | Native owner chooses a legal offset/path; refuses to override a company retreat |
| native.cancel() | No arguments; returns true | Cancels movement intent for this plan; existing cooldowns/projectiles continue |

Observation fields: ref, distance (ambient H³ metres), health, max_health,
ally, enemy, healer. Neutral observations have ally=false and enemy=false.
The snapshot is bounded and sorted by intrinsic distance, then RefId. At most
four intent calls per policy invocation; last successful choice wins. The whole
choice is discarded if the call fails. A failed script is reported in the
native inspector and the actor keeps its native tactical plan. Requests resolve
through current native handles and diplomacy before movement/combat.

A working example, used by the enabled pack:

    return function(self)
        if self.ignore_injured then
            native.flank()
            return
        end
        local patient = nil
        for _, actor in ipairs(native.observe(24)) do
            if actor.ally and actor.healer and actor.health < actor.max_health * 0.8 then
                patient = actor.ref
                break
            end
        end
        if patient then native.guard(patient) else native.advance() end
    end

The checked-in guardian.lua additionally ranks patient urgency. Lua cannot
spawn arbitrary primitives, mutate health, override movement integration,
fire unchecked projectiles, read arbitrary filesystem data or transfer player
control.

## Scenario deployment

A scenario's optional `deployment_script` points to a pack-relative Lua file.
The file returns a function that receives the ordered roster as a copy of its
faction ID strings. It returns a table keyed by those IDs with integer initial
counts from 0 through 48. An omitted faction uses `starting_per_faction`.

```lua
return function(factions)
    return { [factions[1]] = 6, [factions[2]] = 10 }
end
```

The catalog runs the setup function during validation with the same memory,
source and instruction limits as actor policies. The setup environment exposes
the restricted Lua libraries. The native world consumes the resulting counts
through its existing spawn and population checks.

## Combat policy setup

`assets/core/combat_ai.lua` returns a setup function for the optional combat
learner. It calls `native.combat_policy(base_id, actions)` once per core class.
The action list starts with `route` and contains up to 28 unique intent names.
The older name `native` also resolves to `route`. The list defines the score
ordering saved in the checkpoint. Aim intents in the list can run alongside
the selected combat action. Output slot 28 is the native mount toggle. The
remaining three action slots are supplied by native code for
`right_bumper`, `left_bumper`, and `both_bumpers` abilities
configured on the unit. The setup uses
the same Lua memory and instruction limits. The function is scoped to combat
setup. Native code owns observation, inference, training and execution during
play. [Adaptive combat AI](COMBAT_AI.md)
