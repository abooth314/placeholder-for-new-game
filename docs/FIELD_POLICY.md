# Field policy

Field is an opt-in frozen combat policy for the six active neural classes.
It keeps the existing three-tick pilot, typed request semantics, identity
bindings, observation permissions, fixed simulation step and native action
validation. It has independent weights, an offline trainer and a small CPU
inference path. It does not load or update the earlier GPU checkpoints.
The game needs no Python installation to run these banks.

For an identical-initialization AdamW and Grokfast comparison, see
[Paired optimizer experiment](FIELD_OPTIMIZER.md). The comparison keeps
both optimizers out of the running game.
See [Field results](FIELD_RESULTS.md) for the matched range, combat and
route measurements and their limits.

## Watch a roster

To fight the trained team, launch the normal playtest. Open the console
with the backtick key, enter `coc fieldmere` and close the console. This
starts Coppermere as a spectator. Press **Esc**, open **Character and team**,
choose a class and click **Join Red Company**. Blue Watch keeps the six
trained classes. The other Red soldiers stay scripted. Use `coc title`
to leave the exhibition.

The normal playtest includes the six banks. Open **Team settings**, pick
**Field • Trained squad** under **Bot model** and set **Bot mode** to **Frozen**.
Keep the opposing team on **Off** to fight its scripted bots. Teams assigned
Field also use frozen inference if their requested mode is Learn. Switching
back to a trainable model restores the team's requested mode. The AI Test
Cell and the default model picker offer the same trained roster.

Open the console with the backtick key. These commands open temporary
exhibitions without changing the saved model, teams or arena presets.

| Command | Watch |
| --- | --- |
| `coc fieldrange` | One Archer leading a moving target among distractions |
| `coc fieldlong` | A fixed shooting line with a runner starting 32–36 metres away |
| `coc fieldskills` | Class skills on six practice lanes |
| `coc fieldduels` | Opponents of the same class using the same frozen model |
| `coc fieldarena` | Six trained fighters against six scripted fighters in the Combat Arena |
| `coc fieldposts` | Six per side fighting over control sites on Waypost Commons |
| `coc fieldmere` | Watch trained Blue against scripted Red in a full 15 vs 15 Coppermere battle |
| `coc fieldgulch` | Watch the trained Moonwood team play 10 vs 10 capture the flag in Timberline Gulch |

`coc title` returns to the hub. For a private profile open
[Watch.cmd](../tools/field/Watch.cmd). From PowerShell the same launcher
accepts a test mode, a repeatable seed and an optional external roster.

```powershell
.\tools\field\play.ps1 -VerifyOnly
.\tools\field\play.ps1 -Mode Archers -Seed 761202
.\tools\field\play.ps1 -Mode Longbow -Seed 761202
.\tools\field\play.ps1 -Mode Mixed
.\tools\field\play.ps1 -Mode Live
.\tools\field\play.ps1 -Mode Abilities
.\tools\field\play.ps1 -Mode Duels
.\tools\field\play.ps1 -Mode Arena
.\tools\field\play.ps1 -Mode Posts
.\tools\field\play.ps1 -Mode Coppermere
.\tools\field\play.ps1 -Mode Timberline
```

The last four modes open the same two-team exhibitions as their console
commands. The optional `-Seed` applies to drills. For unattended captures
use `-Agent` with `-ProfileSeconds` on the two battlegrounds or
`-Frames` on the other modes.

The launcher uses a private playtest tree and profile. The default roster
ships in `assets/core/combat-models/field`. The launcher checks these files
against the SHA-256 values in `roster.json`. The native loader verifies each
header and payload and checks that the whole roster matches its manifest.
This prevents an accidental mix of two valid sets of files. Use
`-Models <path>` to supply your own six banks. With a custom path the native
loader still checks the exact format, length, class, payload digest and
finite coefficient bounds. Keep model state on C as described in
[output storage](OUTPUT_STORAGE.md).

`--field-policy <path>` fixes the external bank for the process. Factions
using neural pilots run frozen. A scripted faction stays scripted. An
unsupported unit has no Field profile. The native lab also supports a separate
frozen opponent in the opposing faction.

## What the network actually sees

A slot means the actor or scene object bound when the observation was made.
The raw ID is used to route the answer and never goes into the network.
A candidate scorer shares its weights across the rows. The controller masks
ineligible choices and includes a separate no-target action. An aimed
command requests a turn and a button. It cannot snap the camera to an actor,
move a projectile, supply damage or bypass cooldown checks.

The network sees local tangent coordinates, known velocity, health, resources,
action readiness, motion feedback and compact summaries of visible groups.
Last-known sensory evidence uses the saved pose and age of an unexpired
awareness record. It never looks up a hidden actor's current transform.
A rune owner can use its placement and arming state. An unseen unit in the
blast radius contributes no input.

The sweep head chooses between close, forward, regional and wide volumes
when the ordinary search cooldown allows. A separate head can skip a probe,
inspect effects or cover, or ask about floor, route or view. A probe has its
own cooldown. The next observation binds any actor answer to the current row
by identity. A vanished subject cannot donate its answer to a replacement.
The terrain channel distinguishes pending, ready and unsuccessful queries.
The inspector separates requests made now from information already available
at the last decision. A requested query, a returned measurement and a useful
change in behavior are three distinct diagnostics.

The route result has two independent sources of turn information. Nearby
routes can receive an explicit straight-line test. The path solver can
also return a corner beyond that test's distance limit. Either a rejected
straight segment or a reported turn sets the detour feature. A route can
have a turn in open terrain. That bit alone cannot prove an obstacle.

The planner distinguishes the identity of a retained goal from a trip still
in progress. A previous successful Use on the same focused object completes
that trip for planning. Control posts retain their commitment while the
mode resolves the channel. The previous command's focus binds the receipt,
so a new object occupying the old slot has no credit for the interaction.

Version 14 adds four learned corrections for flag play. The shared row
scorer reads available flags, home stands, visible or public carriers,
the pilot's carrying indicator and potential return points. Its corrections
affect goal rank, willingness to travel, mounting and Use. A pilot pressing
Use on its own carried flag can drop it. The mode owns those consequences.
The same buttons, collision checks and movement limits apply on both legs.

Version 15 adds an escort readout for opposed flag play. It can change
attention, destination and the decision to engage or continue a trip.
Visible allies closer to a pickup can affect who commits. A carrier link
requires a fresh visible body and a fresh visible carried objective, with
matching identity and team relation. Numeric IDs never become features.
An old sighting cannot identify a currently visible actor as the carrier.
Version 15 had 69,667 FP32 parameters per class. An explicit `--extend-v14`
adds the new readout with zero weights. `--mode escort` trains it on actual
deliveries in two orientations, including games against a fixed roster.

Version 16 learns deployment from a public friendly gate and its outward
road. A route request selects native path following. Local movement on
departure uses the two continuous body coordinates when the pilot chooses
to steer directly. Version 17 adds dispatch to public control posts on large
maps. The coordinate frame uses the friendly gate and the relative geometry
of the posts. Distance, ownership, alarms and visible contacts can change
both a destination bid and the choice between traveling and fighting.

Version 18 has 70,404 FP32 parameters per class. Two new learned heads
ask teammates about their plans and interpret the reply. A request can
return the number of participating peers and how many have recently
announced a particular post, already arrived, share a role or rank ahead
by their life preference. The observation contains bounded aggregates.
It does not identify a teammate or reveal an opponent's position.
The request cooldown is 36 to 60 simulation ticks. A reply arrives on a
later observation and lasts at most 90 ticks. Announcements expire after
105 ticks. Pilots that stop participating expire after 150 ticks.
Only living, participating friendly pilots can contribute. A reply
does not issue an order. The diagnostic samples a second inference
from the same pre-decision memory with the reply removed and counts
changed goals and plans. Only the original choice enters the game.

Version 20 contains 71,165 FP32 weights and biases per class. On a large
deployment the pilot remembers unsuccessful movement attempts separately
from the recurrent cells. An accepted request, measured displacement,
disabled state, queued route and current plan determine whether an attempt
counts. Once a queue has persisted for 32 decisions, a learned readout
can adjust both stick axes, jump, follow route, mount, dismount, sprint
and ask for a floor measurement. It acts for at most eight consecutive
decisions. Every request still passes the ordinary eligibility check.
The `--extend-v18 --copy-only` conversion leaves those 392 coefficients
at zero. This provides a control for the fitted detour readout.

Version 20 adds 369 coefficients for choosing a way around an obstacle.
The `--extend-v19 --copy-only` conversion leaves this addition silent.
With `--modules footing`, 60 blocked travel decisions can prompt a
floor request when the sensor budget allows. During a flag trip or
after deployment, a fresh floor reply samples eight directions around
the body at 0.32 m and 1.65 m. Each test uses the unit's own radius,
walkable support and static clearance. A moving actor can still block
that path. Denied or stale surveys cannot start a turn.

One shared readout scores the eight directions, predicts a correction
to both movement axes and adjusts jump, route, mount, dismount and
sprint bids. It can hold a heading for 14 decisions, accounting for
measured camera rotation. Casting, winding up and interaction take
precedence. Keep the shorter detour readout silent when comparing
this behavior to the original movement controller.

Version 21 adds 82 weights for recovering a stolen flag. A pilot can
use both known stands and the public flag states to pick an interception
point. It needs a current visual contact to pursue the thief directly.
Carriers have their own delivery bids and cannot mount. The `recovery`
lesson samples the two independent life preferences across their full
square, including the corners. Use `--flag-practice split`, `guard` or
`rush` to vary the example assignments.

Version 22 contains 71,418 FP32 coefficients per class. Its 171 additional
weights can change the goal, commitment to travel and decision to request
a team report. Both public stands must be available. The question can
be asked immediately. The collective travel and goal adjustments require
a fresh reply reporting at least one other participant. A solo runner keeps
its independent goal and travel bids. Carriers retain their
delivery controller. A volunteer can announce the intended stand and
arrival within 24 m. Only participating teammates contribute to the
counts. A reply arrives on a later observation and expires after 90
ticks. It gives counts and relative priority without identifying or
locating enemies. `--extend-v21 --copy-only` leaves all three outputs at
zero. The `patrol` lessons include assigning guards, escorts, and runners
when one or both flags are away. Compare `--patrol-practice sentry`,
`rear` and `support` to vary the guard fraction and escort preference.
The `runner`, `rally` and `press` variants also practice leaving a post for
a short flag trip. A collective assignment requires a reply from at least
one other live participant. Asking for a report still works while alone.
`--modules relay --long-trips --courier run` increases the delivery
priority for a carrier heading to its own stand.

Version 23 contains 71,484 FP32 coefficients per class. The last 66
connect the pilot's movement to both look controls in ordinary combat.
The inputs distinguish the previous movement command, measured displacement,
current velocity and proposed stick. They use the same dead zone and
radial decoding as the action sent to the body. A change of direction can
then influence aim before it appears in a velocity sample. None of these
inputs reads the future movement or result of a shot. A selected class
skill still has its own controls.

Version 24 contains 71,614 FP32 coefficients per class. A pair of linear
outputs adjusts yaw and pitch in a release window. A held look command
normally lasts three ticks, but a shot can leave after only the first
turn increment. The inputs describe the aim and proposed look, the
shooter’s motion, the target’s motion and its visible history. A visible
focus, an ordinary weapon decision, an active draw or charge, and the
release button or the last tick of a quick cast are required. The
simulation still validates the shot. `--extend-v23 --copy-only` adds 130
zeros, preserving the earlier decisions.

Version 25 has 79,105 FP32 coefficients per class. On an eligible sweep,
the pilot can adjust the inner and outer radii, the near and far angles,
the height limits, the bearing and the order of admission. Contact memory
holds ten friends, ten enemies and five neutral actors. A separate scorer
can make one opening in each full group. A nonpositive best score keeps
the group intact. Current and intended targets, goals, inspected subjects
and skill recipients have protection. Releases bind by identity before
the next search. The six-metre passive search remains available.

Version 26 has 87,935 FP32 coefficients per class. The bearing scorer
chooses among nine local directions and ignores unavailable axes. A
separate movement correction can angle an approach toward nearby allies.
In g316 all six classes use the original sweep choices. The Archer and
Cleric also use the fine search and contact controls. Only the Swordsman
uses the new approach correction. The other classes retain their earlier
behavior where these changes did not pass comparison. The practice labels
in `tools/field/attention_lessons.py` teach examples. Measure actual
contact acquisition, healing, movement and damage in the native game.

Use `--extend-v22 --copy-only` to retain every original parameter with
both new outputs at zero. The native `--mode stabilize` search varies
only connections to yaw. It scores bolts against stationary, running and
evasive targets. Some practices include a teammate, a forced side step
or an immobile caster. An immobile caster can still request movement.
The lab measures actual displacement separately.

Use `--modules skill --skill-practice steady` to train through a rejected
rune detonation or practice timing a blade strike from concealment.
For the Arcanist, `hillside` practices placement on slopes and ordinary
attacks outside placement range. The Archer's `opening` lesson practices
evasion when threatened while preserving an opening shot against an idle
opponent. The `--mode cast` outcome search can adjust horizontal lead
using the same clock and velocity features as the caster's own footwork.
It compares the same initial poses with and without a teammate.
`--mode opener` in the native outcome trainer varies fighting and movement
weights and compares both orientations, other loadouts and fixed rivals.
The generators see the same local features available at inference.

`--mode salvo` trains attention to vulnerable opponents, firing cadence
and relative positioning during team fights. Its paired trials cover
open and obstructed approaches, ranged starts, longer rounds, control
sites and a frozen opposing roster. The training panel is separate
from the selection and final test lineups.

## Route guidance

At load time Coppermere constructs a reverse shortest-path table per
public flag and body radius. In the Timberline exhibition the static
landmarks are the two flag stands, two graveyards and two tunnel mouths.
Moving carriers and dropped flags never enter the table. The graph uses native directed links and
positive integer costs in units of 1/64 metre. On Windows, DirectCompute
can solve the tables together while the renderer initializes. The game
checks the shortest-path conditions for every entry, including unreachable
components, and uses a CPU solver if the accelerator fails. A launch with
`CURVED_CPU_ROUTES=1` forces CPU preparation.

The tables prioritize nodes for long, budgeted searches on the matching
graph. The CPU still checks endpoints, clearance, swept movement, terrain
support and live obstructions. Unbudgeted searches retain their previous
heuristic. Invalidating the graph discards its tables. This optimization
can change which valid path a bounded search finds first. A change in
the number of searches or in match outcomes by itself is not a timing
comparison. Compare CPU and GPU with identical tables, then compare
guidance on and off separately.

For an off-table destination the same distance columns provide a directed
lower bound on the cost to an admitted finish. For each landmark reachable
from every finish, subtract the largest finish-to-landmark cost from the
node-to-landmark cost. Take the largest positive result or zero. A
destination can move without changing the saved topology. The CPU still
connects it to the graph. Set `CURVED_FIXED_ROUTE_GOALS=1` to compare with
guidance only for the precomputed destinations.

High-degree vertices distribute their incoming links across cooperating
GPU lanes. `CURVED_SERIAL_ROUTE_KERNEL=1` selects the single-lane variant
for comparison. The game validates all final costs before using them.
The GPU never approves a physical move. Once five optimistic paths have
failed, a guided search can defer a sweep until the candidate reaches
the front of the priority queue. Each offer comes from an already
expanded node. A rejected edge leaves competing offers available. Only
a confirmed path can publish parents or reachability. If the per-tick
sweep budget runs out, the same offer stays on top for the next tick.
This can change when a route arrives and therefore alter the battle.

For a paired run, `CURVED_EAGER_SWEEPS=1` checks outgoing edges during
expansion. `CURVED_DISABLE_SEGMENT_CACHE=1` disables reuse of identical
directed static sweeps. Cache entries require identical endpoints, body
radius, world identity and geometry revision. `CURVED_SHARE_ROUTES=1`
enables an experimental shortcut through a previously validated sequence
of nodes to an admitted finish connector. It remains off by default.
Use the same settings across all runs in a roster comparison.

## Activations and memory

The real dense paths use SiLU. A real scalar has no complex phase to preserve.
Feeding the real and imaginary components separately through SiLU can rotate a
pair. Field uses real-valued features for those dense paths and a separate
stack of three recurrent stages with eight complex cells each. The candidate
and exposed cell use a radial tanh, multiplying both components by the same
positive factor. A nonzero pair keeps its angle at that operation. Zero has
no defined phase. Real input, forget, output and clock gates also scale both
components together.

Learned linear mixing, summing a memory with a different candidate, and
interpolating the clocked updates can all rotate or cancel a vector. The
network as a whole has no phase-invariance guarantee. The two slow clocks
have learned periods in the range of two to 32 decisions and a 0.1 minimum
update. Clock phase is measured in cycles and differs from the angle of
a complex hidden pair. Test retention with matched current observations,
a memory reset and a swap of the two histories.

## How learning works

The first stage fits separate modules to randomized lessons with explicit
targets. These include relative motion, imprecise bearings, wounded allies,
objective choices, delayed cues and legal ability windows. These lessons
encode judgment about useful behavior. A strong fit on them cannot certify
real gameplay. The second stage measures the result of playing native games
with perturbed weights. Paired candidates share seeds and opponents. It
adjusts the residual connections for target preference, movement, turning
and request logits. Each candidate plays with its own bank and memory, and
a separate comparison includes the unchanged parent.

Do not compare a roster to the same tests used to select it and report those
as independent results. Native seeds reserve the upper two bits for training,
selection and final evaluation. Inspect the full seed and starting conditions
as well as the identifier. Preserve raw episode results, the SHA-256 roster
and executable identifiers, and assess at least both sides of each matchup.
Keep a draw separate from a win, even when the surviving side has more
health at the time limit.

## Reproduce a run

Run from the repository root. The following example trains a new roster.
Its random initialization and short search budget are independent of the
selected roster. The native machine needs the standard
[C++ build](BUILD_WORKFLOW.md). Training here used 64-bit CPython 3.13,
the pinned Windows packages and CUDA. CPU fitting accepts `--device cpu`.
The game, lab and report reader have no PyTorch dependency. The two
native experiment slots are shared across all shells, tests and collectors.
Use one worker for these examples and leave a player session alone.

Prepare separate state and evidence locations. Use a new tag on each run.

```powershell
. .\tools\output-storage.ps1
Initialize-ProjectOutputStorage -RepositoryRoot (Get-Location).Path
$tag = 'field-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
$project = 'placeholder-for-new-game'
$state = Register-ProjectLocalState -Project $project -RelativePath "out/$tag-banks"
$out = New-ProjectOutputStoragePath -Project $project -RelativePath "out/$tag"
$env:TEMP = $env:TMP = (New-Item -ItemType Directory "$out/work").FullName
$env:PYTHONNOUSERSITE = '1'
$env:PYTHONPATH = "$out/work/py"
$env:TORCH_HOME = "$out/work/torch"
$env:CUDA_CACHE_PATH = "$out/work/cuda"
python -B -m pip install --require-hashes --no-deps --no-compile --no-cache-dir --target $env:PYTHONPATH -r tools/field/requirements-win-py313.txt
python -B tools/field/test_losses.py
python -B tools/field/test_training.py
python -B tools/field/test_battlegrounds.py
```

With an existing, compatible Release build and no other writer, build the
lab and tests. Use the compiler and CMake from the build environment. Stop on
any nonzero exit or new failure. The training lab is an explicit target.

```powershell
cmake --build out/build --parallel 4 --target curved_field_lab curved_field_policy_tests curved_field_coppermere
$lab = (Get-Item out/build/curved_field_lab.exe).FullName
& .\out\build\curved_field_policy_tests.exe (Get-Location).Path
python -B tools/field/fit.py --models "$state/base" --evidence "$out/base" --device cuda
& $lab (Get-Location).Path "$state/base" verify all 1 1 0 "$out/base"
```

The verifier compares independently evaluated dense and residual layers,
52 successive recurrent updates and the terminal memory. The native action
path still needs physical tests. Inspect each `fit-*.json` for the signs,
label counts and realized predictions of individual heads. A button that
has no eligible examples has no evidence of mastery.

Run outcome training with immutable inputs. The search perturbs only the
declared skip connections. Every candidate uses the same starts in a given
generation. A second training panel also includes the original model.
Export to a fresh directory and validate again.

The simulator allocates a fresh world epoch for each episode in a worker.
The training comparison verifies a common epoch within a world and compares
exact spawn serials, loadouts, teams and poses between worlds. The high word
of each actor handle is local to the process. For a fresh-process panel the
matching checks retain the full handle. Replay repeats the process prefix
to reproduce those exact identifiers even for a later case.

```powershell
python -B tools/field/evolve.py --source "$state/base" --models "$state/course" --evidence "$out/course" --exe $lab --mode evasion --workers 1
python -B tools/field/assemble.py --source "$state/base" --evolution "$state/course" --history "$out/course" --models "$state/next" --evidence "$out/next" --roles 1
& $lab (Get-Location).Path "$state/next" verify all 1 1 0 "$out/next"
python -B tools/field/checks.py --source "$state/next" --opponent "$state/base" --partition selection --seed 12718001 --count 6 --workers 1 --groups all --references "$state/pairs" --evidence "$out/eval" --exe $lab
python -B tools/field/report.py "$out/eval" --models "$state/next" --output "$out/scorecard.html"
python -B tools/field/replay.py "$out/eval" --models "$state/next" --exe $lab --output "$out/replay.html" --case squad 0 --case contest-reverse 0
```

For a team search use `--roles 0` on assembly. That index identifies a shared
panel containing patches to multiple roles. A duel search stores one panel
per trained role. `compose.py --base ... --take <folder> <all|1,2,...>`
combines compatible changes from common ancestors and rejects conflicting
edits. Explicit `--extend-vN` flags on `fit.py` only handle older Field files.
Use `--source` and `--copy-only` to migrate and emit fresh references.
Preserve the originals, scripts and native executable identities. Any changed
input, sensor semantics or command handling needs fresh native checks.

For competitive searches use `--objective victory`. This objective places
more weight on wins and checks that the selected finalist preserves the
unchanged parent's win count across the training panel and separately
against scripted opponents. It rewards entering weapon range and penalizes
zero-damage timeouts against a visible, equipped opponent. The earlier
`margin` objective remains available to reproduce older experiments.
Increasing the score under that objective can trade wins for draws. Always
compare wins, draws and losses on the independent selection split too.

`--workers 1 --case-threads 4` is available for compact competitive training
or bow range cases in the same candidate. The native process assigns world IDs
in serial order. Each simulation owns its own mutable state. Helper threads
use the serial floating-point environment, preserve opponent rotation across
batch boundaries and return records in the original order. The default is
one thread. To audit this optimization, run
`python -B tools/field/benchmark.py --exe $lab --source $models --evidence <new-folder>`.
This compares all non-timing fields, including exact handles and final
digests, between fresh serial and parallel runs. Observe the two-process
aggregate limit across all jobs. Full battlegrounds and the playtest run
outside this training batch.

For frozen evaluation `checks.py --case-threads 4` parallelizes independent
skirmishes and range starts. The ordinary invocation remains serial. Each process reads the
same frozen roster for every episode. It rejects weight patches and keeps
the selection and test seed partitions intact. Add `--validation` to the
benchmark command to compare every simulation field on selection episodes.
The counterfactual memory checks, capture lenses, drills and full
battleground remain serial.

To add flag lessons to a version 13 roster, use a fresh model and evidence
directory with `fit.py --source <old> --extend-v13 --modules relay`. Preserve
the original initialization seed with `--seed` when composing residual
updates. `--copy-only` instead leaves the flag projection exactly zero.

Use `--partition train --groups memory` for the controlled reset and history
swap. In selection and final testing only normal memory runs are allowed.
Keep the final `test` partition sealed until choosing the roster. Checks use
the high bits of the world seed and verify the case list, split, roster,
continuity and interventions. No score is a substitute for those checks.
To stop dispatching work, create `STOP_NEW_JOBS` directly in `$out`. Let
the active episode batch or class finish. Retain its logs and resume in a
fresh folder. The viewer re-runs the chosen native battles, checks the
original digest and outcomes and displays a sampled ground projection. It
is a spectator view with both teams visible, separate from the pilot input.

## Coppermere evaluation

Use the ordinary roster, rules, physics, scripting and scoring. The
headless runner defaults to CPU tables because it has no rendering work
to overlap. A paired evaluation uses one native process. Each thread
owns a separate match, controller, Lua state and recurrent memory.
Threads share the read-only field and open worlds in input order.
The per-case reports retain simulation ticks, bank identity, native
world digests, route counters, control coverage and final scores.

```powershell
$mere = (Get-Item out/build/curved_field_coppermere.exe).FullName
$roster = (Get-Item assets/core/combat-models/field).FullName
& $mere (Get-Location).Path $roster blue 120 fast detail verify > "$out/route-check.jsonl"
python -B tools/field/battlegrounds.py --exe $mere --models $roster --threads 4 --lineups 0 375 --evidence "$out/paired"
```

In single-game mode the last argument can be `basic`, `cpu`, `gpu` or
`verify`. The last two require the accelerator to succeed. Verification
also solves the same graph on CPU and compares every integer.
For paired runs, zero selects the normal opening. A positive seed shuffles
the starting class order identically for each side within the test only.
It preserves composition. These are lineup variants of one map.
Use `--duration 310` to screen openings. The audit marks every stopped
game unfinished, even if one side is far ahead. Use `--detail` for
five-second samples and `--collect` for sampled planner inputs on training
runs. Each row records its sampling stride. Keep evaluation lineups out
of the training and selection process.

Run `python -B tools/field/mobility.py <detailed-run-folder>` once per
completed detailed run. The tool verifies the match log against its
receipt. It lists continuous spells of at least 30 seconds away from
the posts with less than 5 cm/s of travel. Inspect action, route and
water samples before drawing a conclusion. A guard or ranged attacker
can remain still intentionally. The optional `--positions` diagnostic in
the native Coppermere runner reads a JSON array of native four-coordinate
points from stdin. It reports water level, column bed, height, contact
and terrain component without placing or moving actors.

## Timberline evaluation

Build `curved_field_gulch` and run it with the repository root, frozen
roster directory, side, and number of simulated seconds. The optional
last three arguments select guidance, opening shuffle seed and sampling
interval in seconds. Use the same lineup and duration for each comparison.

```powershell
& "$build/curved_field_gulch.exe" $PWD $models blue 150 cpu 0 5
& "$build/curved_field_gulch.exe" $PWD $models blue 150 verify 0 5
& "$build/curved_field_gulch.exe" $PWD $models blue 150 basic 0 5
```

`verify` requires an accelerator and compares every return value with CPU
Dijkstra. `basic` omits the table. Compare gameplay digests at equal ticks
and inspect how many requests actually used guidance. Check both controller
types in the receipts, including fallback to native orders. A clock cutoff,
a flag pickup or a kill lead alone cannot establish a win.

For repeated lineups, use `battlegrounds.py --mode gulch` with the
Gulch executable. Scores in the match stream use world team order.
The results file puts the learned roster first on both sides. The
`consult` counters separate accepted requests, delivered answers and
decisions with an answer. On one in 61 advised decisions the lab
repeats inference with the same memory and only the reply fields
cleared. `redirected` counts changed objective choices and `replanned`
counts changed modes in these pairs. Neither metric measures the
effect of suppressing reports throughout a game.

For flag training, compare a solo runner with an actual group. The
patrol module can ask for volunteers at a public stand. Its assignment
scores require an up-to-date reply with at least one other participant.
The recovery and relay modules remain available to a solo runner.
`--flag-practice deny` reduces the incentive to chase a public stand
when a free flag is nearby. The patrol lessons `counter`, `rescue` and
`sortie` vary the fraction of guards. All three teach an approaching
runner to value the flag itself when the team has lost its own. A stand
and the flag it holds have different identities and interaction rules.
The `cover` and `relief` lessons offer nearby escorts a chance to defend
the initial return trip. The latter also rewards retaining a guard when
few defenders have reported in. To test a whole battle without requests,
use `compose.py --base <roster> --silence-row consult 0 --silence-row patrol 2 --models <control> --evidence <new-folder>`.
This clears 74 coefficients per role including the two biases. Verify
native parity, match lineups and check the recorded request counts.

Run `python -B tools/field/match_report.py <batch> --models <roster> --output <new.html>`
for an offline interactive report. The reader validates the raw stream,
its SHA-256, the six supplied banks, both colors on each opening, complete
controller coverage and the original result summary. Totals include the
observed actions of unfinished matches, which never count as wins.

The control-post comparisons can also train one module at a time using
the same source and data seeds. With `--modules balance`, compare
`--field-practice sortie` (advance into contact), `spread` (ordinary
dispatch response) and `relief` (reinforce one other volunteer and send
surplus specialists elsewhere). With `--modules consult --field-practice renewal`,
ask for a new roll call as a report ages and ask earlier during an alarm.
Confirm the resulting request frequency and survival in actual matches.
The public information, three-second report lifetime, minimum interval
and one outstanding question limit remain the same.

## Reading projectile results

### Learning from physical misses

Use a new evidence folder for each native collection and a new pinned
local model folder for each fit. For example, starting with a v24 roster
and the native lab and Python environment described above, run

```powershell
python -B tools/field/release_data.py --exe "$build/curved_field_lab.exe" --source $models --role 1 --seed 307801971 --count 48 --evidence "$log/arrows"
python -B tools/field/release_fit.py --source $models --role 1 --data "$log/arrows" --models $next --evidence "$log/fit"
& "$build/curved_field_lab.exe" $PWD $next verify all 1 1 0 "$log/fit"
```

Use role 3 and a separate collection for bolts. Collection uses partition
zero only. It binds the visible target, actual projectile and look inputs
at the same tick. The label uses the east and up errors of the closest
30 Hz sample relative to the target at chest height. For each axis, adjust
the original normalized turn by `-atan2(error, range) * 30 / look_rate`
and undo the tanh before fitting the residual. The robust linear fit uses
separate Huber weights for the two axes. Forced sidesteps have zero
training weight unless explicitly enabled with `--forced`. By default a
fixed shooter has weight 0.7. The optional `--aim-height` sets the
vertical target in metres above the feet, relative to the recorded
one-metre reference. Training excludes shield contacts, very
short or truncated flights, invisible targets and saturated turns.

The closest sample is a teaching signal. The native swept collision
determines whether the shot hit. Future movement and the result of the
flight never enter an observation. The training errors in `release.json`
describe the recorded states only. Re-run matched free, anchored and
forced-motion trials as well as combat with live opponents before judging
the new weights. The same look can influence the two ticks after release.

### Flight outcomes

The range, Timberline and Coppermere runners track each non-siege release
through impact, shield, miss or expiry, including releases by actors who
die before impact. A live flight stays out of the resolved denominator.
The final `flights` arrays use physical team order. Within each weapon
group the bands cover under 6 m, 6–14 m, 14–22 m, 22–32 m, 32 m and up,
then unknown focus. Distances use actor positions at launch. Some scripts
aim without setting a focus. Never compare their missing distances with
the trained team's measured distances as if both sampled the same ranges.

`hit` records an effective hostile impact, including on an incidental target.
`on_focus` also requires contact with the actual original focus. A moving
target exceeds 0.25 m/s at launch. The range score measures movement at
impact separately. With detailed logging each `releases` row records launch
tick, team, weapon, range, rise, shooter and target speeds, flight age,
endpoint distance, outcome and whether the original focus was the contact.
These are retrospective evaluation data. A controller never receives them.

With `CURVED_AIM_AUDIT=1`, `arrow_trace` also records line of sight,
the estimated launch speed after removing shooter motion, and lateral
and vertical errors at the closest sampled approach to the original
target's chest. These 30 Hz samples are diagnostic. Native swept contact
determines the outcome even between observations or after a focus change.
For ballistic arrows, `release_fraction` records the physical charge passed
to the projectile. `draw` is that fraction times the full draw duration.
`weapon_clock` is the later pose time, which includes the interpolation
step. Older logs without `release_fraction` recorded the latter as `draw`.

`CURVED_BOLT_AUDIT=1` collects the equivalent measurements for magical
projectiles in `bolt_trace`. The Arcanist's charge can be limited by available
mana. Its power alone cannot recover the length of the windup. The
`--mode bolt` search varies connections to the two look axes and scores
projectile hits separately from area damage.

* `--groups longbow` allows the archer to approach. Check the distance
  at release separately from the starting distance.
* `--groups perch` holds the archer on the line. Each moving target gets
  a matched run with the velocity connections for leading disconnected.
* `--groups equipment` includes targets with the six actual equipment sets,
  extra health and no control policy. The scenario moves them physically
  or verifies they stay still. A `watch` trial anchors both participants.
  A shield interception counts as a resolved arrow and earns no hit.
  In the `draw` search, only connections to the Release button can change.
  The aim, movement, draw and skill weights stay fixed. On a traced run
  the release audit separates the base score and learned adjustments.
  `CURVED_RELEASE_AUDIT=1` samples long positive release decisions on
  Coppermere. This includes attempts that the bow may reject.
* `--groups footwork` tests the shooter's own motion. The `drift` lanes
  impose lateral stick input through the native controller and require
  over 8 m of travel and more than 60 ticks of lateral motion. The
  network retains aim, draw, release and memory. The `post` targets
  must stay still. Other targets must travel over 8 m. Matched
  `-nocarry` tests disconnect the aim connections for the shooter's
  velocity. Keep these interventions separate from free play.
  Lanes ending in `-motionaudit` record `sidestep_qualified` instead of
  discarding or halting on a weak start. Count every start in that comparison
  and report how many met the same movement threshold.
* An armed lane can include `-wing`. This adds a nearby passive teammate
  while preserving the two starting poses and the target's equipment.
  `team_decisions` counts decisions with an active formation readout.
  A teammate can leave view, so check the count for each trial.
* `--groups march` alternates forward and backward input and requires over
  8 m of motion and more than 45 ticks above 1 m/s in each direction.
  The command can change forward speed without changing yaw, pitch or
  weapon decisions. The range records those decisions as usual.
* The offline `--bow-practice steady` training examples include extended
  intercepts, elapsed draw times at real decision instants and aligned
  releases. The `loft`, `juke`, `stride` and `weave` searches tune the resulting
  aim against physical outcomes. Their scores include ordinary free
  movement trials. None of these controls runs during play.

## What to measure

* **Aim** uses real releases and resolved impacts. Record misses, arrows
  still in flight, speed and distance actually traveled. Remove velocity
  lead and motion-history corrections separately on the same starts.
* **Abilities** distinguish legal opportunities, choices, accepted casts
  and observed outcomes. The scripted exercises cover three slots per role.
* **Information** separates sweep volume, probe type and subject. Accepted
  effect and cover checks age independently by actor identity. A Cleric can
  ask about a different ally while healing the original target. Compare
  untreated, left-patient and right-patient scenes with identical starts.
  Disabling probes, hiding replies and removing independent subject selection
  test three different dependencies.
  In the broad search drill `scans` counts the pilot's selections,
  `sweep_requests` counts commands after interventions and
  `executed_sweeps` counts confirmed game requests. `footprint_cost`
  sums the squared radius divided by 160² at that last boundary.
  `predicted_footprint_cost` is the hypothetical sum before intervention.
  Only newer receipts containing both values separate the two. Candidate
  checks, visible results, hit counts and elapsed times are independent.
* **Flag runs** use the normal pack match session and a real scoreboard.
  `--groups relay` pairs each run with the same roster with its flag
  weights disconnected. The wall lane checks blocked sight and measures
  separate outbound and inbound crossings in the wall's tangent frame.
  The friendly return exercise starts after a rival drops a flag. Its
  reset timer is longer than the episode. `--groups flags` adds opposed
  squad, wall and trio matches with the scripted roster on both orientations.
  The `-noescort` control retains the individual flag readout. The
  `-norelay` control disconnects relay, escort, recovery and patrol.
  A pickup has no value on the scoreboard until the carrier delivers.
* **Combat** distinguishes full elimination, points won, living advantage at
  timeout and draws. Measure both spawn orientations, varied team subsets,
  cover, distances, ordinary visibility and battleground stealth. The group
  layer can weight spacing, flanking, target vulnerability and the decision
  to keep channeling under pressure. It sees visible neighbors and the
  pilot's previous plan. It cannot read other pilots' pending commands.
  When the pilot sees a lone armed opponent and no teammate, a separate
  readout can condition movement, aim and buttons on observed equipment.
  A hybrid has a normalized mixture of its active signals. `--mode vs-bow`
  trains the bow connections on randomized duels with a visible bow as the
  conditioning signal. The other five search modes are listed in
  [exchange.py](../tools/field/exchange.py). `--groups exchange` disconnects
  these weights in a second set of duels using the same starts.
* **Numerics** use a separate winning logit, a sum over the other exponentials
  and `log1p` for hard categorical targets. Binary training uses signed
  margins. These avoid subtracting a nearly certain prediction from one.
  `test_losses.py` compares losses and gradients to independent high-precision
  expressions on CPU and, when present, CUDA. Tiny correct gradients can
  still be lost to FP32 underflow or an update smaller than a weight's
  spacing. Gradient correctness alone does not establish gameplay skill.
