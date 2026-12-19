# Adaptive combat AI

The playtest includes **Field • Trained squad** in the model picker. Select
it in **Team settings** with **Bot mode** on **Frozen**. To watch its Archer,
open the console and enter `coc fieldrange`. See [Field policy](FIELD_POLICY.md)
for the other exhibitions, offline training and the private spectator launcher.
The bundled CPU roster is read-only and separate from the trainable models.

In the sandbox, open **War council → Armies**, or **Team settings** on the
deployment screen. In Coppermere, Rimegate Valley, and Timberline Gulch, open
**Team settings** on the deployment or pause screen. Each active faction
has its own **Bot mode**, **Bot model**, and **Spawn classes**. The title
screen's default bot mode and model apply to teams that use the profile
defaults. Choose a different model in a team's row to play models against one
another; choose **Use default model** to follow the default again. These
choices persist in the profile.

## Autonomous Complex

Select **Autonomous Complex** in a team's **Bot model** row. **Learn** samples
actions and updates the policy from game outcomes. **Frozen** runs the current
weights deterministically. The initial weights are seeded randomly. The family
uses a dedicated `autonomous-complex-v1.bin` checkpoint and a Windows
DirectCompute backend. The same class weights serve every bot of that class.
Each pilot has independent recurrent state and a retained objective.

Two additional selectable families retain the same complete architecture and
actor–critic/curriculum behavior:

| Selectable name | Model ID and checkpoint filename |
| --- | --- |
| Autonomous Complex (existing baseline) | `autonomous-complex-v1` / `autonomous-complex-v1.bin` |
| Autonomous Complex Independent | `autonomous-complex-independent-v1` / `autonomous-complex-independent-v1.bin` |
| Autonomous Complex Independent Grokfast | `autonomous-complex-independent-grokfast-v1` / `autonomous-complex-independent-grokfast-v1.bin` |

In both Independent families, each class owns every perception/fusion weight,
both recurrent blocks, all 1,408 gated channels, projection and every head.
No learned coefficients, target weights or optimizer averages propagate across
classes. Bots of the same class still use their class bank. Fixed recipes and
implementation code remain common. Every family has its own checkpoint header
identity and profile directory; importing another family's checkpoint is rejected.
Named copies and backups retain the source family. Battle, Test Cell and
Autonomous Training contexts remain separate within each family.

All three families use the baseline effective GPU update rate **0.0005**.
The legacy model scale remains 0.35 for all three, but autonomous replay does
not consume that scale. Independence therefore changes no effective learning
rate. Fresh default initialization uses seed 12371 for all three (including
Grokfast), with the original class seed offsets. Initial banks match the
baseline byte for byte: the baseline's originally shared portions are copied
once into independently owned class storage. Only subsequent learned sharing
is removed. Explicit initialization seeds use the same convention.

Independent Grokfast alone adds a gradient EMA on the actual DirectCompute
actor–critic and supervised replay update. After the existing per-coefficient
gradient normalization/clipping, the first accepted batch seeds `m = g`;
subsequent batches use `m = 0.98*m + 0.02*g`. The update is
`w -= 0.0005*(g + 2*m)`. Separate per-class averages cover the entire bank,
survive inference-bank eviction and commit only with accepted weights. Rejected
candidates leave persistent averages unchanged. Like the existing Grokfast
families, optimizer averages and replay are session state, not checkpoint
payloads; loading or duplicating a checkpoint retains weights/progress and
starts fresh averages. There is no Adam/momentum state in baseline autonomous
replay.

Use either new ID with `--ai-test-model ID --ai-test-seconds N`. Autonomous
Training follows the selected autonomous family or named copy in the profile.
Both native evaluators also accept `--model ID` (last in the curriculum
evaluator), including fresh initialization and Frozen evaluation. These variants
prepare controlled comparisons; short integration checks do not establish
improved learning or gameplay competence.

Build the comparison checks with `tools/build.ps1 -NoInstall -Jobs 4 -Target
curved_autonomous_independent_qualification`. The focused CTest entries include
`autonomous_independent_gpu`, `autonomous_independent_grokfast_gpu`,
`autonomous_model_library`, and both `autonomous_independent*_regimen` tests.
`autonomous_checkpoint` also covers matched initialization, exact independent
checkpoint payloads/identity rejection and full-bank learner isolation through
17 accepted updates. GPU checks hash all seven resident banks across a class
commit and verify nonzero learning, first/second analytical Grokfast updates,
class-local persistent averages and rejection rollback. These checks use
isolated fixtures under `out/`; they do not qualify policy skill.

### Autonomous Typed Clocked

**Autonomous Typed Clocked**, ID `autonomous-typed-clocked-v1`, is a separate
family with checkpoint `autonomous-typed-clocked-v1.bin`. Each of the seven
classes owns a complete, separately randomly initialized network and its own
Grokfast averages. Same-class bots share their class weights; each pilot owns
its own hidden/cell state and clock phases. Fresh default initialization uses
a new random seed with distinct class offsets. An explicit seed is reproducible.
No initial weights are copied between classes, and older model checkpoints
are rejected rather than reinterpreted.

The serial core is Dense 768 -> LSTM 384 -> Dense 512 -> LSTM 384 -> Dense 512
-> LSTM 384 -> Dense 384, followed by action/value and pointer readouts. Dense
widths count complex units; all three LSTMs have 384 complex cells. Each dense
stage contains 1/4 radial tanh, 1/4 split SiLU, 1/4 CReLU, 1/8 smooth cardioid,
and 1/8 linear units. LSTM candidates and exposed cell values use radial tanh;
real sigmoid gates read both components and scale them together. Input tokens
reach the first learned projection directly. There is no generic componentwise
compression after constructing a phase-bearing value, no unit normalization
that removes capacity/duration, and no rectification of raw signed flags.

Typed schema v1 has 534 self columns and 204 columns per object, retaining
25 actor and 39 scene slots (13,590 columns total). Angles use separate unit
phases; physical F/R vectors retain a common scale; pool capacity is compressed
radius and fullness is half-circle phase. Independent scalars have independent
real columns, and known Boolean/category components are -1/+1. Unknown values
are zero with explicit known/present state. Empty object rows are entirely
zero and cannot be selected. Lifetime-key slots persist across enumeration
changes, and two unit codes derive from the full permitted 64-bit identity.
Native commands retain the exact identity separately.

Timers use native interval durations when available. Unknown-duration intervals
retain observed remaining time as an independent scalar with duration-known
false; the encoder does not invent a total. Ability descriptors preserve actual
native resource kinds, costs, capacities/fullness, readiness, and opaque IDs.
Other actors' additional facts are cached only with a permitted sighting;
hidden health, capacities, or timers do not refresh through fog. Antipodal
direction ambiguity masks directional position, velocity, and yaw observations.
The inspector's **Typed inputs**, **Activations**, and **Memory** tabs expose
the actual packed values, activation groups, all three memories, and clocks.

LSTM 1 updates every policy decision (three native ticks, 0.1 simulated seconds).
LSTM 2 and LSTM 3 each learn one whole-layer period per class. Periods are
`2 + 30*sigmoid(theta)`, initialized to 4 and 16 decisions. Per-pilot phase
advances by `1/period`; the real gate is `0.1 + 0.9*(0.5*(1+cos(2*pi*phase)))^2`.
It blends candidate and previous hidden/cell arrays. Dense layers and heads
still evaluate every decision. This is differentiable timing, not hard compute
skipping. A leaky serial stack still needs reaction-latency evaluation.

For an isolated timing comparison, the native replay probe accepts
`--clock-mode every-decision` (default `learned`). The experimental mode takes
one full recurrent step in all three LSTMs every 0.1-second policy decision.
It retains learned input/forget/output gates and the same observations,
activations and checkpoint layout. The two phase slots are preserved as inert
memory; effective periods and openness report one. Inactive padded frames still
preserve state. Clock backward and optimizer dispatches are skipped, leaving the
stored clock coefficients byte-identical across accepted updates. CPU reference
observers use the same mode. This option is restricted to native validation;
ordinary game construction continues to use learned timing. Evaluate identical
saved weights both before and after matched training budgets to distinguish an
immediate inference effect from adaptation.

The heads provide signed look latents, a two-dimensional movement latent with
radial tanh squash, 21 independent real request logits with sigmoid sampling,
separate masked focus/goal pointers, and an unrestricted real value. Native
aliases merge before admission; the new head set retains healing, wards,
runes, stealth, bombardment, and thrust. There is no categorical weapon choice
in this family. Actor-critic replay logs the actual latent samples and request
bits; policy ratios are computed in latent space with the same fixed squash.
Supervised labels use the matching inverse radial squash and never train value
or contribute reinforcement rewards. Initial requests have about 2.5% probability
per eligible channel, with small random readout weights and no aim solution.

### Typed input and command checks

The native boundary uses [typed_io.hpp](../src/ai/typed_io.hpp). The pilot
class selects the role bank even when another body supplies the movement
and combat facts. Each present object needs a unique lifetime key. Actor
slots 0–24 and scene slots 25–63 stay separate. Both pointer heads require
presence and their own eligibility flag, with 64 reserved for None. Use
takes the eligible focus first, then the eligible goal. Simulation rechecks
the action when applying the command.

The 14 native buttons and seven extra intents use one request mask in
encoding, sampling, supervision, replay and diagnostics. An unavailable
secondary action stays masked during a Rune hold. Sneak and earned Vanish
require support to enter stealth and stay unavailable during a stagger.
Leaving stealth does not require support. A simultaneous explicit
Dismount takes precedence over the Mount toggle. A requested action can
still be refused or delayed by native admission. A held button can span
several decisions while yielding only one accepted edge.

Motion and acceptance feedback describe the **previous** command.
Until the first command has a measured interval, measured channels and
receipt bits are unknown. The encoder also applies this rule to historical
recordings. Pool and timer phases use the closed interval from zero to
positive pi. Use `typed_feature_phase` to decode the endpoint in diagnostics.
An FP32 sine can otherwise turn the final phase into negative pi. Signed
directional phases retain their sign. The inspector keeps the submitted revision, predicted value,
executed controls and teacher status separate. Typed reports use the signed
`request_logit` and `press_probability` on eligible rows. The categorical
weapon histogram and squared score apply only to older policies.

GPU callers must advance the model revision whenever a bank is changed in
place or its storage is recycled. A different backing allocation invalidates
the resident bank even at the same revision. Resolve a pending training
candidate by accepting or discarding it before reusing that slot. See the
[input and output audit](NN_TRAINING_DIAGNOSTICS.md#typed-input-and-output-audit)
for regression tests and replay compatibility.

For a masked categorical choice, keep one maximum separate from the sum
of the other exponentials. Compute the loss as the gap to that maximum
plus `log1p` of the remaining mass. Recover the maximum's gradient as the
negative sum of the other gradients, including the policy entropy term.
This also covers tied maxima and the case where only None is eligible.
The typed and legacy DirectCompute learners share
[`policy_loss_shaders.hpp`](../src/app/policy_loss_shaders.hpp).
Binary supervision evaluates the smaller sigmoid tail directly. The
exploration bounds on sampled actions and the request loss weights still
apply in their respective paths.

Combat replay holds hard choices. For a soft teacher, pass both sets of
original logits over the same eligible choices to
[`teacher_cross_entropy`](../src/ai/teacher_loss.hpp). This CPU reference
uses logit differences near agreement and returns a balanced gradient.
It requires no change to existing checkpoints or the replay layout.
See the [numerical checks](NN_TRAINING_DIAGNOSTICS.md#classification-loss-precision).

The native growth laboratory also supports an explicit, default-off body-control
contract. `TypedControlOptions::body_idle_radius` is finite and in `0..4`; zero
retains the exact legacy radial-tanh decode. A positive radius `d` maps a sampled
two-dimensional latent `z` to exactly zero motion when `length(z) <= d`.
Outside that disk it preserves direction and uses speed `tanh(length(z)-d)`.
The transformation happens **after** stochastic sampling. Stored Gaussian
latents, their log probabilities and random-number consumption retain their
original semantics; Frozen evaluation uses the deterministic model mean.

Supervised body targets use the matching inverse: zero physical motion maps to
zero latent, and nonzero motion has radius `d + atanh(min(speed, 0.98))` in the
same direction. Ordinary microarena and annotated corpus frames retain legacy
body-label encoding. The laboratory converts copied training targets in memory
and records the declared conversion; it never relabels retained data in place.
Changing the radius changes behavior even with identical weights and therefore
requires an explicit control-contract treatment. Positive-radius jobs and
checkpoints use growth schema v2 and bind the complete motor contract in the
graph. Legacy schema v1 remains radius zero. Generic player checkpoints cannot
carry this experimental contract and reject nonzero-radius use.

An idle disk lets a learned body command express exact rest despite a residual
latent or sampled exploration. It does not coordinate other command heads:
FollowRoute can still produce movement and interrupt a mount cast. Measure
actual riding, mounted distance and arrival separately from a Mount request.
Changing the decoder also changes existing walking commands, so compare matched
saved weights both before and after training with the converted targets. This
laboratory option does not change player defaults or native mounting admission.

Growth-job version3 can declare `training_options.look_loss_weight` for a
controlled training-objective comparison. The value must be finite, positive
and at most128, and reaches the actual DirectCompute shader options. The
historical growth default remains1 when the object is absent. Earlier successful
canonical-target activation trials used look weight4 and aim-only replay;
their nominal Adam rate does not make that objective equivalent to full-head,
mixed-task growth. Explicit objectives require version3 so older runtimes fail
before allocating a model instead of silently ignoring the treatment. Evaluation
jobs reject this option because they perform no training. Native training
receipts report the effective look weight and aim-only/bow-only flags.

Replay retains the same 16 burn-in, 32 learning decisions, and bootstrap layout,
with all three hidden/cell pairs and two clock phases at the sequence start.
The DirectCompute backward pass propagates real/complex activation derivatives,
state blending, phase recurrence, and period gradients. Padding frames preserve
state and phase. Typed training protocol 2 uses Adam after Grokfast (rate
0.0005, beta1 0.9, beta2 0.999, epsilon 1e-8; Grokfast decay 0.98, gain 2).
The seven core affine maps use centered optimizer coordinates: subtract the
bias gradient times the conjugate feature mean from complex weight gradients
(the corresponding real dot-product derivative for real gates). Feature means
use accepted-batch EMA decay 0.95, initialized from the first batch. After each
core matrix update, shift its raw bias by minus the weight change applied to
that mean. This separates common offsets from input-dependent slopes while
retaining the exact original `W*x + b` forward graph and all input encodings.
Core matrices and clocks warm up over 16 accepted class updates; heads use
the full rate. Supervised request BCE weights positive labels 1 and negative
labels 0.125. Pure supervised batches leave value weights and their moments
untouched. Accepted updates alone commit each class's moments, means, step
counters and Grokfast averages. These optimizer states and replay restart on
checkpoint reload; existing weight checkpoints remain compatible.

Guided Typed Clocked classes at lesson level 0 select supervised replay when
labels are available. Unaided Frozen results promote each class. Executed demonstrations
and counterfactual corrections from independently controlled practice keep
separate bounded pools, balanced by accepted updates. Level 1 retains one
supervised batch per four updates; levels 2 and above use one per ten. The
practice-only curriculum uses ordinary policy replay. Periodic transfer
exercises use their offered lesson level. Frozen/Evaluation phases
remain weight-preserving native trials, and only their outcomes promote levels.

The native replay probe can compare `--supervised-sampler events` (the current
game default) with experimental `steering` coverage. The candidate reserves
half of each class/source's accepted supervised selections for existing button
events. The other half cycles sizeable negative/positive yaw and pitch labels
(absolute normalized look latent at least 0.08), with bounded event fallback
when a direction is absent. Button-event samples retain 8–16 following decisions.
The correction path can cap its following context with `--steering-followup`
(3..16, default16), retaining the same contiguous sequence, true initial memory
and episode boundaries. The short-context trial emphasizes early corrective
frames while the event half continues to train complete bow sequences.
This exposes early corrective demonstrations without fabricating cold states
or discarding draw/hold/release context. Observer batch fields record the
selected direction, four direction counts and first-second label exposure.
This sampling experiment retains the ordinary Grokfast/Adam optimizer and is
not enabled in the player profile until native qualification supports it.

Foundation combat demonstrations begin with signed yaw errors of 0.25–1.1
radians and signed pitch errors of 0.35–1.05 radians. These native starting
poses provide actual corrective steering examples before the teacher settles
on its target. The model receives its ordinary physical observation packet.
For a lost target, the training teacher turns toward a permitted last-seen
bearing up to three seconds old, or levels pitch and searches when no such
bearing exists. An unseen actor stays ineligible as a live focus/attack target.
The native `curved_autonomous_replay_probe` compares an immutable learned bank
before and after a bounded replay budget on matched Frozen seeds; experimental
weights stay in memory. `curved_autonomous_policy_trace` records a Frozen
actor's real commands and an observer-only teacher reference over 32 seconds.
The probe's `--rolling` mode uses fresh native exercises up to the accepted-update
budget; an optional saved guided curriculum fixes the actual class levels and
replay periods. The trace's `--nodes` option captures offline dense/LSTM summaries
from the real incoming memory and checks CPU/native recurrent-state parity.
The typed fitting check also accepts a read-only `--checkpoint` and `--class`,
with `--feature pitch --fine` for a small-angle signed pitch response. Fitting
weights remain in memory and never replace a player bank.

An experimental native-tool option, `--gradient-filter fast`, compares the
complementary fast residual `g + gain*(g - EMA(g))` with the default Grokfast
`g + gain*EMA(g)` (`slow`) or plain Adam (`none`). This local "GrokSlow"
experiment filters changes across accepted training updates, not the phase or
magnitude encoded in observations. It keeps the same clipping, centered
coordinates, Adam, warmup, class ownership and accepted-only state commit.
On a class's first update, active EMA entries equal their first gradients, so
their fast residual starts at zero. Skipped supervised value entries retain
their existing zero state until an actor-critic update, as in the default filter.
`--filter-gain` is bounded to 0..4; decay stays 0.98. The probe also accepts
`--eval-count` 1..64 and `--eval-seed` for matched, weight-preserving Frozen
evaluation. These options do not change the ordinary game's default optimizer
or add a player-facing model variant. The fitting tool accepts
`--fast-gradients` and `--filter-gain` for conditional-learning comparisons.

Typed candidate and checkpoint validation cap coefficients, output-head biases
and clock parameters at magnitude 8 per stored component. The seven centered
core maps instead require finite raw bias components: their `-W*mean`
compensation can exceed 8 without enlarging the affine response near that mean.
Applying the coefficient cap to those compensated offsets can reject every
subsequent update for a class. NaN/infinite biases still fail validation, and
other model families retain their existing limits. Tests cover these boundaries
and a full seven-bank checkpoint round trip with compensated biases above 8.

The family uses 31,348,842 stored FP32 words per class,
including packed real-bias padding, and 219,441,894 across seven classes.

Build `curved_typed_qualification` through tools/build.ps1 with at most four jobs.
Focused tests are `typed_policy`, `typed_embodiment`, `typed_clocked_gpu`, and
the conditional flag, phase and magnitude learning tests,
alongside the existing autonomous checkpoint, model-library, embodiment,
learning, and curriculum regressions. Design rationale and the full input
crosswalk are in [NEXT_MODEL_ARCHITECTURE.md](NEXT_MODEL_ARCHITECTURE.md).
The learning tests require opposite controls and positive/negative requests
conditioned on one input distinction through the actual three-LSTM GPU graph;
constant always-on behavior fails. These checks qualify learning mechanics.
Useful combat and objective performance require separate native Frozen runs.

The GPU evaluates radial tanh's large-radius tail with a decaying exponential.
This is the same activation and derivative, with no input normalization or
checkpoint format change. It prevents the Direct3D intrinsic's overflow on
large finite cells during longer lessons. CPU/GPU checks reject nonfinite
values explicitly and include a 160-unit cell. `typed_navigation_policy` also
checks the complete native navigation episode's outputs and sampled action
probabilities; short combat rounds alone do not exercise this failure.

### Reduced activation laboratory

Read [Neural training diagnosis and evidence rules](NN_TRAINING_DIAGNOSTICS.md)
before interpreting training failures or changing this laboratory. It records
the controlled output-head rescue, actor-slot mismatch, movement-fixture and
action-admission failures, along with the required controls for future agents.

The separate validation target `curved_activation_lab_qualification` prepares
31 nonempty subsets of radial tanh, split SiLU, CReLU, smooth cardioid and linear
dense units. Its graph is Input 13,590 -> Dense 768 -> complex LSTM 384 ->
Dense 384 -> the existing action/value and pointer heads. Both dense layers
use the same subset. The selected original proportions 2:2:2:1:1 are
renormalized with canonical contiguous cumulative-floor row boundaries.
Sigmoid LSTM gates, radial candidate/exposure and output squashes stay fixed.
This graph has no learned timing parameters and takes one LSTM step per
0.1-second decision. It is a laboratory graph, separate from player checkpoints.

`curved_typed_activation_lab ROOT --prepare-only` writes 31 small configurations
and their exact neuron counts under `out/activation-lab-20261120/prepared`.
Every subset starts from identical raw coefficients for a given class seed;
the common initializer retains the original Mixed gains. This isolates routing
but does not optimize each activation's initialization variance. One actual
class span of 25,049,192 FP32 words is live per worker. The default does not
export weights. The collector `curved_typed_activation_dataset ROOT --class N`
records eight native teacher episodes: four training and four held-out,
80 decisions each. Separate output filenames are required for additional roles.

Training cycles learning starts 0,16,32,48 within each training episode, using
16 burn-in and 32 supervised decisions. Each window reconstructs its prefix
with current weights and its own recurrent state. Receipts retain available,
distinct exposed and total presented training rows. Held-out teacher trajectories
measure imitation with the evaluated network's own memory, not native success.
Yaw, pitch and both movement components have separate physical and latent errors.
Every eligible request has positive/negative counts, precision, recall, false
positive rate, BCE and Brier scores; absent opportunities remain explicit.
Focus and goal accuracy/cross-entropy are separate. All metrics retain episodes.

`--initial-probes --probe-samples 8` records before/after phase, independent pool
capacity/fullness, signed flags and temporal recall at 1,4,8,16 decisions.
External readouts use training-only centering and fixed ridge regularization.
Feature-removed, reset-state and shuffled-history controls expose nuisance
decoding and current-input shortcuts. Temporal conditions share the same final
encoded observation. Circular scores retain undefined/low decoded magnitudes;
no angle is assigned to zero. Layer/group scale, gate saturation, local control
sensitivity and yaw-wrap continuity accompany these readouts. These small
counterfactual probes measure accessibility to a particular decoder; hidden
neurons need not retain literal input phase. See the retained metric contract
at `out/activation-lab-20261120/METRICS.md` for costs and limitations.

The optional `--native` path runs four additional assistance-free Frozen
episodes through the validated native command path. It measures actual hits,
projectile resolution, healing, available class-action outcomes, ability
opportunities/casts, control statistics and resource snapshots. It rejects
teacher control, CPU fallback, missed decisions and training. Native comparisons
require one mask per fresh process so world identity creation order matches.
These level, stationary-target episodes are a foundation check; other terrain,
moving opponents, navigation, longer memory and battlefield transfer need their
own native evaluations. Archer results do not establish strengths for other roles.

The collector and runner also accept `--scenario contacts`: the existing level3
native scenario has moving targets, distracting contacts and injured allies for
capable healers. The dataset manifest's scenario and content digest must match
the requested run. This provides healing and target-selection opportunities;
it does not supply live enemy fire, dedicated extra-ability scenarios or general
navigation. `--eval-seed` and `--native-episodes` select fresh native confirmation
trials without reusing the teacher validation seeds. Every scenario retains its
coverage flags and raw counts, including unoffered actions.
Drill patrols issue explicit validated move commands, so a scripted controller
cannot clear their intended route. Native Tracking trials additionally record
actual target path length, peak speed and moving ticks, and reject a trial if
the target travels less than0.5metres. A requested moving-target setting alone
does not qualify observed motion.

The focused `combat_drill` CTest exercises the normal drill's geometry,
physical target speed/direction changes, pauses and outcomes. It preserves
legacy learned-controller tactical planning; only script-owned patrol actors
need explicit move-command ownership.

Isolated laboratory scenarios also separate `tracking` (moving target, no
extra contacts) from `distractors` (extra contacts, stationary primary target).
Both use the same level-three start distribution as combined `contacts`.
The stationary-target intervention applies a native zero-multiplier MoveSpeed
modifier, retaining the original base-speed/route schedule. It edits no
transform, observation or policy output. Its actual
target path must remain below0.05metres. Requested moving Tracking trials
still require at least0.5metres of physical target travel. The original
`foundation` level-zero case remains separate.

`tools/run-typed-activation-lab.py` provides bounded `benchmark` (1/2/4 workers)
and `screen` queues. Selecting among 31 masks uses the held-out episodes as
validation. Confirm shortlisted masks on fresh native seeds and additional
initializations; do not collapse the scorecard into an Archer-only ranking.

`--direct-lstm-output` selects the separate graph
Input 13,590 -> Dense 768 -> complex LSTM 384 -> existing heads. It removes
the entire post-LSTM dense matrix, including its biases, activation and
optimizer state. Only the input dense layer varies across the 31 subsets;
LSTM internals and fixed decision timing are unchanged. Its tool-only graph
identity and configuration IDs differ from the sandwich. All retained raw
matrices, including output heads, exactly match the sandwich initializer for
the same seed. This isolates the removed layer while holding the retained
initialization, data, update schedule and native seeds fixed. Diagnostics omit
Dense 2 rather than reporting a duplicate or phantom layer.

`--save-weights` optionally retains one final `final-weights.f32` per run, with
graph identity, FP32 count, byte count and FNV-1a digest in its JSON receipt.
These are laboratory artifacts, not player-compatible model checkpoints.
The Archer/Swordsman direct-output repeat uses 32 updates, the original frozen
teacher datasets and eight matched native episodes per subset. A runtime
snapshot and input hashes accompany the run; no player profile is modified.

`--lstm-only` prepares Input 13,590 -> complex LSTM 384 -> existing output
heads, with zero dense hidden layers and no dense activation mask. It has one
configuration per class, not 31 aliases. `--all` and nonzero `--mask` values
are rejected. Its four gate/candidate transforms consume the encoded inputs
directly; sigmoid gates, radial candidate/exposure and fixed decision timing
remain unchanged. The 43,266,920 real parameters exceed the 24,753,512 in the
Dense 768 -> LSTM 384 graph because the dense layer had compressed the inputs.

The LSTM-only initializer draws new raw-input coefficients with fan-in scaling,
and preserves the original-seed recurrent coefficients, gate biases and output
heads. It cannot preserve the removed nonlinear input projection. Phase and
memory probes report the raw controls and LSTM hidden state, with no phantom
dense layers. Native validation checks the distinct weight count before training.
The lightweight `typed_lstm_only_manifest` test allocates no model/GPU resources;
`typed_lstm_only_gpu` and native smoke checks belong to the later idle-GPU
qualification before starting this architecture's experiments.

The Archer input study keeps the Dense768 -> LSTM384 -> existing-head graph,
activation mask31, coefficient count, seed and optimizer identical across
`--input-view full` and `--input-view archer-minimal`. The minimal view zeroes
excluded encoded columns before inference and replay upload, including pointer
keys; it retains pitch/rate limits, bow/timing/stamina state, request availability
and actor contact geometry/visibility/relation. Native legality masks remain
authoritative. This tests information removal without changing tensor sizes.

`curved_typed_activation_dataset --balanced true` collects four training and
four held-out Archer teacher episodes with all four initial yaw/pitch correction
quadrants represented in each split. Starts require at least0.5rad/s correction
on both axes. Dataset version2 stores the actual episode seeds while retaining
the record ABI; old version1 files keep their fixed-seed validation. Candidate
starts are selected by initial state/teacher correction, never by learned native
success. Native evaluation seeds must be disjoint from all collected episodes.
The collector's optional `--seed-base` selects a fresh, bounded31-bit seed range
and writes version2 with the actual seed table, including for normal starts.
This permits additional independent training episodes without changing the
four-training/four-held-out record ABI. Without the option, existing fixed seed
schedules and output formats remain unchanged.
`--perturb-controls true` is an Archer data-collection experiment with no frozen
behavior bank. Five three-decision look pulses begin at decisions8,24,40,56,72,
using each component at0.6 of the native rate and cycling correction quadrants.
They pass through the ordinary validated command path; actor fields are never
edited. Expert labels remain the desired action at the actual observed state.
This produces steering corrections during bow phases as well as at spawn.
These exploratory teacher trajectories supply training data only and never
qualify autonomous skill. Without the flag, collection behavior is unchanged.

`--replay balanced` uses learning starts0,0,16,48 with the same 16-step burn-in,
32 learning rows and own-current-weight prefix reconstruction. It increases
opening exposure while still covering all80decisions and bow transitions.
Receipts count actual signed corrections and Primary/Release labels delivered.
`--objective aim-only` trains yaw/pitch and leaves other output heads unchanged;
the ordinary joint objective is the default. `--teacher-bow` supplies explicitly
marked bow/focus assistance for aiming diagnosis only. It never qualifies skill.
The final milestone uses joint learned controls and assistance-free native trials.
`--weights-in` loads only graph/class/mask/view-matched raw laboratory weights
whose receipt digest agrees. Optimizer state starts fresh and this boundary is
recorded; both comparison arms use the same curriculum and update budgets.

The laboratory also accepts `--replay opposed` and `--replay parallel` on the
quadrant-balanced data. Both submit two16-row sequences per update, retain
separate current-weight prefixes and burn-in, and deliver identical episode/row
counts. Opposed pairs episodes0/3 and1/2; parallel pairs0/1 and2/3. The former
combines opposite initial yaw/pitch signs in one optimizer step. Receipts record
actual per-step window identities and mean labels; no cancellation is assumed.

For corrective-state diagnosis, the collector accepts `--behavior-weights` and
`--input-view` for complete, hash-matched, direct-output mask31 laboratory banks.
The Frozen GPU model executes every action; the expert supplies labels only.
The collector performs no updates and its outcomes never qualify independent
skill. Initial pose selection and seed tables follow the same balanced protocol.
GPU readback waits keep latency out of simulated time. `--auxiliary-dataset` may
be repeated in the lab to retain expert trajectories alongside model-state
labels. Dataset pools cycle only after a complete replay-window schedule, which
preserves all four training episodes and all80decisions in every pool. All source
datasets are checked against native evaluation seeds and each has separate
teacher-trajectory validation metrics. Neither expert labels nor teacher actions
are supplied to the policy during independent assistance-free Frozen trials.
The read-only observer may query an expert reference to measure steering error.

`--full-stack` selects the original full complex graph in this isolated lab:
Dense768, LSTM384, Dense512, LSTM384, Dense512, LSTM384, Dense384, outputs.
All four dense layers retain the complete five-function mixture. Both clock
parameters are inert and all recurrent stages update at each decision. It is
separate from reduced-graph activation ablations and accepts only mask31;
reduced-only probes and graph flags are rejected. Receipts identify the full
graph, all four activation counts and its actual parameter count.

For Archer, `--full-stack --fit-readouts --updates 0` fits yaw, pitch, Primary
and Release on the full graph's final dense features. Opt-in GPU node readback
captures those features after completed inference; outgoing LSTM memory is
not used as a substitute. A separate numerical test compares the features
with the CPU graph, reconstructs GPU heads and verifies that enabling the
observer leaves default outputs exact. The fit uses training labels only and
checks that every other coefficient is unchanged. This is an experiment,
and does not establish other-role or siege competency. Ordinary native trials
reject siege. The explicit `--siege-experiment` uses the corrected, teacher-validated
Bombard-label corpus and committed hostile-damage fixture described in
[NN_TRAINING_DIAGNOSTICS.md](NN_TRAINING_DIAGNOSTICS.md); humanoid projectile-hit
counters are not siege outcome evidence.

Full-stack growth can use `--prefix-from` to copy the first Dense768 and
LSTM384 from a complete, hash/class/view-matched direct reduced bank. Later
stages keep fresh initialization; the source and exact parameter range are
recorded. `--final-dense-gain` is a separate fresh-full-graph initialization
intervention that scales only the final Dense384 coefficients before its
activations. It preserves the existing coefficient bounds and is not applied
to ordinary models. Readout fits report measured feature deviations, plus
their explicit normalization floor (`--readout-sd-floor`, default0.05) and
L2 penalty (`--readout-l2`, default0.01). These settings are laboratory controls,
not evidence of capability without fresh native trials.

`--bounded-readout-l2` independently increases each head's penalty along the
fixed training-only ladder lambda,3lambda,9lambda,…,10 until its raw FP32
coordinates meet the existing coefficient bound. It retains the original
penalty for heads already inside the bound and fails if the ladder cannot
admit a head. Penalty trials and the selected value are recorded per head;
validation labels and native outcomes do not select the value. Analytic ridge
fixtures test the ladder and rejection of an infeasible raw intercept.

The experimental `archer-contacts` view adds102 complex columns to the404-column
minimal view: current-focus flags and known target velocity for the same25
object slots, plus the actor's own velocity. `--expand-input-view` loads a
minimal-view bank and zeros only newly used input coefficients and the newly
used pointer-query rows. This makes the added cues neutral initially while
allowing subsequent GPU training to use them. A four-decision GPU test checks
byte-exact output/memory/pointer preservation and an unadapted negative control.
The full13590-column tensor and native legality masks stay unchanged.

The inference-only `--native-focus-canonical` experiment first evaluates the
saved network on the original observations to choose focus, then evaluates its
controls with that selected object in temporary slot0 and all other object rows
zeroed. Self facts and request admission stay unchanged. Both output pointers
retain their original native-slot scores; only control-pass recurrent memory
advances. `--native-focus-peek` repeats the original input and checks exact
equality of heads, requests, pointers and memory as a matched two-pass control.
These are tool-only architecture variants, not changes to ordinary game models.

`--canonical-training-inputs` projects only in-memory training and teacher-state
validation observations using their training labels. Saved physical datasets
remain unchanged. Autonomous evaluation must use either a separately frozen,
class/graph/view/hash-matched selector (`--native-selector-weights`), or a verified
state-independent same-bank query. In the separate-selector variant, the first
full network chooses focus from original candidates with its own recurrent
memory reset each episode; the second full network produces canonical controls.
Those two full banks store62,697,684 real coefficients, with distinct GPU revisions
on each switch.

The same-bank alternative admits only an exactly constant focus query: every
incoming real and imaginary feature weight, including the None row, must be
zero. Learned query biases still score each observed candidate's features.
The discarded original-packet pass cannot then change the query's function.
Only canonical control-pass memory advances. This stores one full bank
(31,348,842 real words), or one direct reduced bank (24,753,512), rather than
two banks. A tiny nonzero incoming weight is rejected; the guard is a functional
requirement, not an approximate sparsity test. Teacher labels never select
native evaluation actions.

`--fit-static-focus-query` fits that shared candidate scorer using training
episodes only, excludes identity and current-selection cues, verifies all other
parameter blocks unchanged, and records its argmax-preserving temperature scale.
It supports full-view full graphs for independent roles and contact-view Archer
full/direct graphs. Siege still needs its explicit experimental fixture. The
fit does not qualify stochastic sampling calibration or native control skill.
The lab rejects training and teacher-action flags in these frozen routing trials.
`--resident-selector-cache` keeps the two raw banks in distinct compute-bank
slots, using class+7 for the selector while preserving the physical class and
independent recurrent states. It is opt-in and requires separate selector
weights. Ordinary raw inference still rejects the secondary bank address.
The cache test compares exact heads, pointers, requests, memory and clocks
through alternating banks and an isolated revision change. A matched native
smoke also compares complete episode traces. This is an inference optimization,
not a change to the learned function or parameter count.
This supervised/Frozen prototype does not implement conditional online PPO.
Teacher-state validation in the projected training run is conditional on teacher
focus and must not be reported as autonomous performance.

`--mixed-scenario-data` explicitly permits training pools from different
laboratory scenarios. Each pool retains its own scenario, seeds and digest in
the receipt; native evaluation still uses its explicitly selected scenario.
This supports retaining foundation examples while learning extra contacts.

`--fit-all-offered-heads` extends the frozen fit to all four controls and21
semantic request heads, leaving value and pointer heads unchanged. Unoffered
request heads retain their coefficients. If an offered request has only one
label in training, an intercept-only classifier uses a half-count of each
class and the native coefficient bound; its report explicitly records the
missing contrast rather than claiming full feature-gradient convergence.

The corrective collector also accepts full fixed-clock banks. Full-model
collection requires explicit normal starts with no demonstration override,
executes only the frozen GPU policy and queries the expert for labels. It
checks all recurrent memory between native decisions. Such trajectories
augment training and never qualify independent performance. This tests the
learner-state distribution issue described by
[Ross, Gordon and Bagnell](https://arxiv.org/abs/1011.0686); it does not assume
that distribution shift is the only remaining cause in this prototype.

`--native-corrective-starts` additionally tests balanced yaw/body-pitch offsets
of0.55radians through public possession/player controls before releasing the
actor to the model. No Actor fields or observation tokens are edited. The native
pose must be admitted before evaluation. Preparation consumes18ticks of the
same240-tick drill round, leaving74 independent model decisions; this prevents
round reset/actor replacement from contaminating the trial. Ordinary evaluation
keeps its original80decisions. Neither path enables the teacher.
The bounded native preparation is admitted for Archer and Swordsman; each
trial must prove that its requested pose was actually reached.
Native first-hit/heal tick counters still start at the drill round's spawn.
For control-relative broad-start latency, subtract its18 preparation ticks
(0.6 seconds) per successful episode; retain the raw counters as well. Missed
rounds have no observed first-hit latency and must remain reported separately.

`--center-heads` is a separate opt-in optimizer-coordinate experiment. It extends
the existing accepted feature-mean centering to the real control/request/value
head matrix and applies the matching raw-bias compensation. Pointer heads,
forward activations, initial coefficients, core warmup and parameter count stay
unchanged. A small additional feature-mean buffer belongs to the optimizer, not
the checkpoint. The default retains the original uncentered real heads. Tests
compare every first-look coefficient gradient with independently accumulated
feature covariance, check the compensated mean function shift, and check a
centered-coordinate finite difference. Native efficacy remains experimental.

`--fit-readouts` is a separate training-only convex fit for the direct Archer
graph. It requires saved weights and zero GPU optimizer updates. The backbone
stays exact; yaw, pitch, Primary and Release real heads are fitted on its own
recurrent GPU features from training episodes only, including auxiliary pools.
Controls use squared latent error; eligible requests use the existing weighted
BCE. A fixed0.01 L2 penalty applies in training-standardized coordinates, with
a0.05 feature standard-deviation floor and an unpenalized intercept. The solver
must reach a maximum gradient below1e-7. Cached features must reproduce the
original GPU head outputs before fitting, and restoring the four original heads
must restore the entire source-bank hash. Held-out/native trials remain separate.

`--objective bow-only` trains request and pointer heads while keeping the entire
backbone and four continuous control heads bitwise fixed. It queries the same
ordinary teacher dataset, leaves critic weights unchanged and supplies no
teacher actions during native tests. Receipts hash the complete frozen prefix
before and after training and reject any changed coefficient. This isolates
whether joint updates damage an acquired aim function. Its numerical test checks
request/pointer derivatives and exact backbone/control/optimizer isolation.

`--calibrate-bow-biases` is a separate zero-GPU-update training-data-only fit.
It solves the convex one-dimensional weighted-BCE intercept optimum for the
Primary and Release real biases, using eligible labels from the four training
episodes only. All other coefficients remain exact; the helper restores the
two original biases and verifies the complete source-bank hash before retaining
the fitted values. Reports include eligible/positive counts, before/after bias,
weighted loss and derivative residual. Held-out labels and native results never
set these two values. Calibration does not qualify native reliability by itself.

### Continuous training with F8

Open **Battlefields → Autonomous Training**. The game starts a live exercise.
Press **F8** to train continuously at simulation speed, including between maps.
Press **F8** again to watch the same session in 3D. **Next fighter** changes the
spectator camera. **Free camera** or the saved free-flight key (**V** by default)
detaches the camera. Use the normal flight controls (WASD or arrows, R/C to
rise/descend, Shift/Ctrl for faster/slower travel), right-drag to look and the
wheel to zoom. Camera motion also works while paused. The button or key returns
to following a fighter; **Next fighter** also returns to following. Free-camera
mode survives F8 and exercise changes, with its position reset for a new world.
**Pause** saves the weights and stops time. **Save and return**
saves progress and opens the title. The fast-forward shortcut follows the saved
key binding. This mode now defaults to the selected Autonomous Complex model's
**AI Test Cell** checkpoint. A named copy uses that copy's Test Cell context.
The panel names the context; battle weights require the explicit
`--training-context battles` launch option. This change does not import a Test
Cell checkpoint into battles.

**Frozen results** shows each class's saved validation successes and trial count
at its current skill level, including zero successes. The window starts empty
again after promotion. Held-out match score comparisons appear separately once
those matches unlock. Demonstration hits and independent practice results belong
to their own phases and do not count toward these validation windows.

F8 uses a wider dashboard with separate Frozen and independent combat accuracy
plots, accepted updates per minute, and simulation speed. Demonstrations are
excluded from the accuracy plots. Each plot keeps at most 120 points from the
existing status cache; rate samples update once per second and the F8 dashboard
draws at four frames per second, without extra model passes or disk reads.
Recent exercise totals cover all classes, with an expandable named class
breakdown of level, native hits/attempts and success. Travel exercises show class
completion counts rather than match-score placeholders.

#### Guided curriculum

All six humanoid classes train concurrently, one lane per class. Each class
keeps its own skill level and validation window. Two initial demonstration
episodes precede blocks of one demonstration, three independent practice
episodes, a Frozen validation, and an easier rehearsal or harder probe. Once a
skill's classes reach level two, alternate demonstration episodes become
independent practice. Supervised replay similarly fades from every fourth to
every tenth accepted class batch at level two. These are explicit scheduling
settings, not evidence that the policy has learned the skill.

| Skill | Native exercise | Progress evidence |
| --- | --- | --- |
| Combat foundations | Small initial bearing errors and complete weapon timing, then wider bearings, moving targets, contacts, injured allies and elevation | A native damaging hit or effective ally heal within 6.5 simulation seconds in an eight-second Frozen episode; projectile accuracy and healing remain separate |
| Navigation and recovery | Choose a public destination, request Follow route, use sprint when useful, travel around physical cover, and use local motion when a route fails | Actual arrival and accepted interaction, remaining distance and route failure ticks |
| Useful riding | Complete a native cast, take a long journey and dismount at the destination; later mix short walks with long rides | Arrival time, native mounted metres and cancelled casts; toggles alone earn nothing |
| Water and breath | Cross a real pond, recover from an admitted low-breath submerged start, then dive and reach the far bank | Shore arrival, actual swimming, breathing recovery and a required native dive at the advanced level |

Promotion requires at least 32 successful **Frozen** trials in a rolling window
of 40 at that class's current level. Demonstration and exploratory practice
outcomes never promote a class. Combat levels are 0..4; travel skill levels
are 0..2. The next skill family opens after all active classes pass its
predecessor's first level. Periodic next-family probes can occur earlier.
Earlier skills remain in rotation.
Advanced contact lessons accept weapon hits on either observed hostile and
record actual healing of the staged injured ally. These explicit lesson
outcomes do not change the standalone Test Cell's scoring. Once the movement
and combat foundations advance, independent team/self-play and ordinary
objective exercises from the existing native regimen enter the rotation;
installed Saltwake exercises remain available there. Specialist extra-ability
and siege demonstrations are not supplied by this first curriculum.

Training seeds use bits 31..30 = `00`, promotion-validation seeds use `01`,
and final evaluation seeds use `10`. Once foundations have advanced, periodic
ordinary Arena/Waypost/Gulch Frozen checks play both sides of one seed with no
training between them. These results do not tune promotion. A horizon score
is distinguished from a completed native match result.

The teacher consumes the same physical contact/object rows and own-body state
as the learner, with public native weapon and geometry metadata. It does not
look up hidden target actors or future trajectories. It labels yaw/pitch,
movement, focus, goal, weapon and available physical buttons; goal cadence,
legal masks and native command admission still apply. In independent practice
the same teacher supplies counterfactual labels at states actually reached by
the learner, without executing them. Frozen phases install no teacher.

Labels and sampled experience use **separate bounded recurrent replay pools**.
Each class retains up to 512 executed-demonstration rows and another 512
counterfactual-recovery rows, in addition to its ordinary policy replay.
Recovery practice cannot overwrite executed demonstrations. At a supervised
turn, the class prefers whichever label source has fewer accepted updates,
falling back to its other source when necessary. This source balance is
independent for every class; rejected submissions do not advance it.
Within each source, selection prefers a weapon-action transition or newly
pressed physical button and follows 8..16 available decisions after that
event before constructing the ordinary recurrent sequence. This retains
draw/hold/release and subsequent waits, with up to 16 burn-in and 32 learning
decisions; sources without events still supply ordinary recovery sequences.
Actor, episode and label-source boundaries terminate links. Stored rows,
rather than fabricated actions or changed inference controls, supply all labels.
Supervised rows train control Huber loss and masked categorical/button losses
through the ordinary recurrent/attention network. Wait actions and negative
buttons receive less weight than action transitions. A supervised row has no
behavior probability, importance ratio, return target or value gradient. Only
learner-sampled transitions enter the existing actor-critic objective with the
probabilities of the controls actually sampled. Teacher hits are native
demonstration outcomes, never an independent accuracy claim.

This family has no adjustable world-search or legacy sensing-request heads.
Its attention reads are internal network operations. The curriculum teaches
the available observations and controls; it does not invent search controls,
aim/error inputs, a permanent teacher, or native aim correction.

Compatible episodes retain their small immutable catalog and terrain, replace
their native world/actors, and release the spectator renderer before reset.
Switching skill families releases the old episode. Native collision,
navigation and water remain active when needed. No lesson renderer or audio
mixer is created during F8. One learner/device survives episode changes;
inference buffers follow active batch capacity and inactive GPU banks are
reused or released. Logs report actual allocated D3D buffer bytes, capacity,
resident banks, construction time and simulation throughput. Buffer byte
counts are not a measurement of total driver VRAM use.

Automatic checkpoint and cursor saves run after **15 completed exercises** or
at the first exercise boundary after **90 wall seconds** since the last save,
whichever comes first. The timer never interrupts an exercise. Pause, normal
exit and **Save and return** save immediately. A crash can lose the exercises
since the last completed save. No background checkpoint worker is used.
Repeated model digests reuse the result for the current accepted weight
revision; accepted updates invalidate it. Checkpoint files retain their full
payload validation. The `episode_transition` log event reports the settle,
checkpoint, cursor and next-world costs and whether that boundary saved.

Progress lives in `training-curriculum-v1.json` beside the chosen checkpoint.
Replacing the progress JSON retries transient permission/busy errors for up to
1.022 seconds, preserving the previous file until the atomic rename succeeds.
A persistent failure remains visible and retains the complete `.tmp` snapshot;
it never deletes the previous cursor to force replacement. Regimen status
reports successful replacement retries under `persistence.atomic_replace_retries`.
The existing time ledger and bounded training log remain its owners. A reset
can replace weights and curriculum/replay state while retaining verified time
history. Pending GPU work settles before a save or episode transition. A
partial exercise resumes from its recorded seed, not transient actor state.

For bounded isolated comparisons, launch with `--training-regimen-episodes N`;
`--training-curriculum practice-only` uses the same schedule/initial conditions
with all demonstrations and labels disabled. Use separate profiles, identical
initialization seeds, equal simulated budgets and measured wall time.
`curved_autonomous_curriculum_eval ROOT initialize NEW_CHECKPOINT SEED` creates
and validates a fresh neutral bank at a new path; it refuses overwrites.
`inspect CHECKPOINT` validates and reports counters. `evaluate CHECKPOINT SEED
EPISODES LEVEL` runs assistance-free Frozen skill trials in the evaluation
seed domain and verifies the model digest is unchanged. Compare several
initialization seeds; keep selection/validation separate from the final test
bank. A brief comparison establishes integration and early behavior only.

Build the focused inventory with `tools/build.ps1 -NoInstall -Jobs 4 -Target
curved_guided_qualification`. `--training-regimen-diagnostic` verifies watched
play, F8 and return to rendering in an isolated bounded profile. Optional
`--training-diagnostic-lesson combat|navigation|riding|water` selects its scene;
forced lessons are rejected outside that bounded diagnostic.

#### Legacy rotation

`--training-curriculum legacy` retains the prior battle/objective rotation
described below. Choose its checkpoint context explicitly when comparing it.

| Practice | What the bots actually do | What to watch |
| --- | --- | --- |
| Stationary and moving combat drills | Six humanoid classes turn, track and use their own controls. Targets change position and elevation. | Attempts, hits and moving hits by class. |
| Team combat and self-play | Seven classes share a team, including cleric and catapult. Combat practice provides an injured ally. Self-play puts the learner on both teams. | Damage, healing, kills and deaths across both teams. |
| Waypost | Early practice starts near different native control posts. Later starts widen and the schedule keeps ordinary deployments in the rotation. | Actual captures, capture progress and score from ordinary deployments. |
| Timberline Gulch | Practice supplies flag and pickup opportunities. Ordinary matches require the entire trip from deployment. | Flag returns, captures, ground pickups and movement. |
| Saltwake Strait | Docks and Hangar practice supplies access to Glaives and airship cannons. Ordinary siege matches start with the map's regular ownership. | Boarding, actual weapon damage and team objectives. |
| Frozen checks | The trained team plays scripted opponents from ordinary starts on both sides of the same seed. The schedule alternates fixed comparison seeds with new held-out seeds. | Completed match results, and each team's score if an exercise reaches its time limit. |

The near-goal starts make it possible to experience a real capture early.
Every goal, route, shot and interaction still comes from the policy. The
staged exercises track native outcomes at each difficulty. Three successes
in the last six attempts can advance a level. Repeated misses bring an easier
start back, and occasional harder attempts test whether the policy can transfer.
Ordinary matches and Frozen checks always keep their regular starts. With
Saltwake installed, one full rotation has 30 exercises and takes up to 90
simulated minutes. Short exercises can finish on the native outcome. The basis for widening
the start distribution comes from reinforcement learning work on sparse goals.
[Reverse Curriculum Generation for Reinforcement Learning](https://proceedings.mlr.press/v78/florensa17a.html)

Combat drills run for up to 90 simulated seconds. Team combat runs for 120,
Waypost and specialist practice for 180, ordinary Gulch for 240 and ordinary
Saltwake for 300. Native lesson outcomes can finish an exercise earlier.
Saltwake lessons run when the executable and installed assets include the map.
When reopening a partially completed exercise, the game keeps saved weights
and restarts that exercise from its seed. The battle checkpoint and adjacent
`training-regimen-v1.json` belong to the selected model. The progress file
keeps recent exercise results and rolling statistics for each skill.

For a bounded legacy run, `curved_world --training-curriculum legacy --training-context battles --training-regimen-episodes 2`
completes two exercises and writes `regimen.json` to the selected output directory.

### Network and controls

| Block evaluated for one bot decision | Complex coefficients |
| --- | ---: |
| Self projection, four object queries and four object reads | 45,696 |
| Observation fusion, 512 → 768 → 384 | 689,280 |
| Fast 384-cell complex LSTM | 1,181,184 |
| Slow 256-cell complex LSTM, fed by perception and fast memory | 1,049,600 |
| Gated 1,408-wide decision branch and projection | 3,427,456 |
| Action, value, focus and goal heads | 44,275 |
| **Total per bot decision** | **6,437,491** |

A coefficient stores one FP32 real component and one FP32 imaginary
component. Of these coefficients, 5,458,560 are shared across classes and
978,931 belong to the acting class. Seven classes use 12,311,077 unique
coefficients. Each Independent family instead has **zero shared coefficients**,
**6,437,491 private coefficients per class**, and **45,062,437 unique complex
coefficients** across seven classes (**90,124,874 FP32 components**, 360,499,496
weight bytes before the checkpoint header). Grokfast adds one session-local EMA
bank per trained class and uses the same parameter count. Both recurrent blocks
in the original three Autonomous Complex families update on the normal
three-tick decision cadence. The goal selector can pick a new object every ten decisions.

The observation contains up to 25 actor slots and 39 battlefield objects.
Horizontal displacement and velocity use the body's forward and right axes.
The speed pair encodes base on-foot speed divided by eight in its real
component and the change from base to currently available propulsion divided
by eight in its imaginary component. Actual velocity, side speed and motion
of the supporting platform have separate channels. A bot can distinguish
standing still while mounted from having its movement disabled. Terrain
samples describe ground height and traversability. Last-seen contacts carry
age and visibility. Map landmarks and the public scoreboard use each mode's
knowledge rules.

The policy commands yaw and pitch rates, an independent forward/right
movement vector, class actions, a focus pointer, a goal pointer and physical
buttons. A button's score is its complex magnitude squared. Frozen presses an
enabled button when that score exceeds 4. Learn uses probability
`sigmoid(1.5 * (score - 4))`. Replay differentiates the same squared score.
Fresh look and movement heads start at zero mean; fresh button heads start at
a constant score of 2.5 (about 9.5% exploratory presses). This neutral start
supplies no target or steering direction, and all head weights remain trainable. Direct
aim uses perceived geometry, the bot's own pose, previous commands and their
measured results. Native projectile physics determines the hit. A separate
**Follow route** button can request travel toward the retained goal. Interaction
rechecks the specific object's identity and physical eligibility in the mode.
With the movement stick at rest, an accepted route uses the same physical
waypoints and traffic handling as a normal route. This limits each stride
to the remaining approach. Supplying a local movement vector mixes it with
the route heading and gives the pilot control of that step. Releasing
Follow route stops automatic progress, even if a previous route is ready.

During a long trip the follower and the queue can reuse a route if the
goal has moved less than 2.3 m and its height has changed by less than
0.3 m. Once within 3 m of the admitted end, a shift over 0.4 m can trigger
a fresh approach. Otherwise a moving goal could leave the pilot waiting
for a new route while the queue considered the existing one usable.

In Timberline Gulch the policy can seek stands, visible flags and ground
pickups. Touch applies native buffs, and the flag interaction uses the selected
flag. In Saltwake Strait the same pointers address banners, gates, charges,
vehicles, boarding portals and seats. A pilot retains its memory when it enters
a Glaive Thrower or an airship cannon. The controlled body supplies its pose
and weapon capabilities. Arena control posts and pack-authored flags, carts and
controls also enter the object set. The inspector shows the saved inputs and
selected controls for an individual pilot.

The recurrent actor–critic uses up to 16 burn-in decisions, 32 learning
decisions and a bootstrap observation. Replay preserves the pre-command
memory and probabilities of the controls actually sampled. Native combat and
objective events can credit an earlier choice. Archived objective outcomes get
every fourth accepted replay batch for each class independently; pausing or
omitting classes does not starve another class's archive. The headless AI Test Cell uses
`--ai-test-model autonomous-complex-v1` for a bounded practice run.

Autonomous Test Cell, battle and regimen sessions append structured training
evidence beside their own model checkpoint in `training-logs/<UTC-PID-session>/`.
The manifest records the native build, checkpoint header, model copy, class
order, seeds, environment and control law. JSONL events retain complete finished
practice rounds before their actors reset, episode transitions and benchmark
results, replay submission and acceptance, reward clipping, checkpoint saves and
errors. Thirty-second wall-time snapshots include per-class Learn/Frozen control
distributions. Submitted and completed replay batches retain the executed-demo
or counterfactual-recovery source, each source's bounded row count, and the
learning-window weapon/button label counts and action-transition count.
The completed batch's accepted flag distinguishes actual training from an
attempted submission. These label counts make demonstrated draw/release
coverage inspectable without confusing it with independent native shots.
Snapshots also include pitch-limit saturation, visible contacts and button
probabilities, requested controls and observed native acceptance. GPU replay supplies measured
importance ratios, value targets, value loss, policy surrogate and button entropy.
These are observers; they supply no aiming direction, demonstrations or rewards.

The session status and UI show cumulative real and simulated time played. The
`training-totals-v1.json` ledger beside that checkpoint persists real, active real
(excluding reported pauses), and native tick-based simulated seconds across
restarts, including fast-forward and Frozen exercises. Each log carries the
current session and cumulative totals with their historical scope. Verified old
session durations may be imported explicitly; unknown past sessions are not
estimated. A corrupt ledger is preserved and reported. A model reset can retain
this play history without retaining its old weights.

`training-logs/latest.json` identifies the writer PID, current session, context,
time totals and whether logging is running, closed or stopped. Each session uses
at most 64 files of 16 MiB (1 GiB total), checks a 512 MiB free-space reserve at
rotation, and never deletes earlier files. A capacity or I/O failure is visible
in the UI/status and stderr while native training continues. Files from multiple
sessions accumulate until the owner moves or deletes them. No full model tensors
or per-tick video are logged. A crash can lose the interval since the latest
flushed event or heartbeat; closed status distinguishes a clean end.
Atomic status/time replacement retries transient reader locks for at most 126 ms;
status also reports the number of recovered replacement retries.

`curved_autonomous_match_eval ROOT CHECKPOINT|fresh FIRST_SEED SEED_PAIRS ROUND_SECONDS`
runs matched pairs of frozen 3v3 Waypost games against the scripted team.
Each seed is played from both sides and reports score, kills, decision count
and winner. Use 100 seed pairs for a 200-game evaluation.
For objective practice, pass a dedicated checkpoint path and append
`--learn`. Each completed round saves that checkpoint. Evaluate the saved
policy in Frozen on different seeds to measure its win rate.

The evaluator's optional `--objective-curriculum` changes only its isolated
starting positions. Each team's three fighters begin near a different native
post; the paired seed rotates those posts across both sides. With the default
`--curriculum-pairs-per-stage 2`, consecutive seed pairs use start radii of
2, 9, 18 and 36 native metres, then ordinary Waypost deployments. Both matches
of a seed pair use the same stage and post allocation. Newly spawned bodies
receive the same treatment after death or round reset. Placement requires
native support, body clearance and a clear supported corridor to the post;
an unplaceable body stops the run with its seed, stage and post. The policy
keeps all of its normal controls, and native opponents, capture eligibility,
six-second capture timing, scoring and rewards remain active. This is a
separately labelled training environment; measure later performance with the
ordinary Frozen command. The CSV appends actual native captures and the best
capture-progress fraction for each side, followed by stage and placement data.
These distinguish approaching a yard from completing its capture.

Run the placement-only diagnostic before an experiment. It checks every stage,
a native respawn and a round reset without opening the GPU or a checkpoint:

```powershell
& .\out\build\curved_autonomous_match_eval.exe (Get-Location).Path fresh 51000 1 10 --objective-curriculum --check-curriculum-placement
```

For a seed-reproducible twenty-game curriculum with a dedicated checkpoint:

```powershell
& .\out\build\curved_autonomous_match_eval.exe (Get-Location).Path out/training/waypost-curriculum/autonomous-complex-v1.bin 51000 10 60 --learn --objective-curriculum --curriculum-pairs-per-stage 2
```

**Battlefields → Arena** opens the custom-game lobby. Combat Arena offers
mixed cover, Graveyard adds solid walls and tombs with open flanking lanes,
and Training Globe offers structure-free combat on a closed sphere. All
three use the same team settings and checkpoints. Start
with **Skirmish** for unlimited lives or **Elimination** for one life per
fighter and a five-minute round. **Game mode settings** edits the round limits,
roster size, respawn delay, scoring and description. **Save** updates the
selected preset in the profile, and **Save as** makes a named copy. The last
working draft returns with the lobby and is remembered in `arena-modes.json`.
The console commands `coc arena` and `coc elimination` launch the respective
saved presets on Combat Arena. `coc graveyard` and `coc globe` launch Skirmish
on the other maps. **Pause** in **Team settings** applies to that team's lineup
at the next round or match. [Arena rules](SIMULATION.md#arena-rounds)

In scored rounds, Learn teams receive round credit for confirmed damage and
effective ally healing, including contributions from bots that died during
the round. A loss adds a penalty to available learning decisions. Survival
alone grants no reward. Press **F8** after starting the rounds to keep
simulating, training, and saving the selected model with rendering suspended.

While Arena is running, the playtest profile publishes the current
score, elapsed simulation and wall time, and training update counts in
`arena-live.json`, including each team's model. Training counts are per model,
so teams sharing one model share its totals. From the repository, use the local PowerShell commands
below to read the active playtest or begin a fresh 12-vs-12 Learn match.

```powershell
.\tools\arena-session.ps1
.\tools\arena-session.ps1 -LearnVsLearn
.\tools\arena-session.ps1 -LearnVsLearn -Teams core:iron,core:ashen
```

The preset uses the first two currently deployed teams when no teams are
named, or the first two factions when fewer than two are deployed. It resets
the clock and scores in the current Arena mode and saves the active model
before carrying the selected teams' weights into the new match. An active F8 session returns
to fast-forward automatically.

- **Scripted** is the default. The native combat and objective policies run.
- **Learn** gathers experience and trains that team's selected model.
- **Frozen** uses a copy of its model's class weights taken when the team
  enters Frozen mode or starts a match. Other teams can train at the same time.

### Arena comparison rounds

In an Arena with a round-end rule, use **Team settings → Pause** to leave two
hostile teams deployed. Enter `arena alternate on` in the developer console and
close it. The next fresh round is Learn vs Learn, followed by Scripted vs Learn.
Enter during Arena deployment to start the sequence with round one. For Iron
Banner and Ashen Court, Iron becomes Scripted in each comparison and Ashen
continues to train its selected model. The first deployed faction in the team
table takes the Scripted role for other pairs.

Both models stay in memory across the cycle. The normal round reset keeps the
Arena map, roster size, rules and match standings. The sequence works in Watch
mode and F8 fast-forward. Press F8 to return to rendered play before opening
the console. `arena alternate` reports the phase and CSV location.
`arena alternate off` lets the current round finish, then restores the
configured bot modes. Changing the team setup or entering as a fighter ends
the sequence. A fresh match needs its own `arena alternate on`.

Each series writes one CSV in the profile's `arena-comparisons/` directory
(`out/playtest/profile/arena-comparisons/` for the desktop playtest). Each
completed Scripted vs Learn round adds its winner or draw, end reason, scores,
kills, deaths and survivors. Use `training_sim_seconds` for simulated seconds
at the start of that comparison since the series began, or
`self_play_sim_seconds` for only the preceding Learn vs Learn rounds. The
`model_updates_start` and `model_updates_end` columns count the Learn team's
cumulative accepted training batches, including counts carried in its
checkpoint. `model` and `model_copy` identify the weights for grouping plots.

### Models and checkpoints

The Windows client reuses compiled DirectCompute shaders within a launch.
A model used only by Frozen teams initializes its inference shaders. Its
training shaders are compiled the first time a team uses that model in Learn.

Open **Bot models** from the title screen to browse every family and any copies
saved in this profile. Select a model to see its architecture, training method,
description, and last checkpoint save in local time. **Use in game** selects it
as the default for Learn and Frozen teams. **Show in model pickers** controls whether it is
listed in title Settings, battlefield team settings, and the AI Test Cell.
You can give any entry a display name and notes.

The checkpoint menu lists **Battles**, **AI Test Cell**, and any saved trials
under that model's Test Cell folder. **Training updates by class** counts
accepted replay batches in the selected checkpoint. Each batch counts toward
the class that supplied it, including for models with shared weights. Earlier
checkpoints begin counting at zero. **Make backup** snapshots the selected
saved weights. **Restore backup** validates the snapshot and backs up the
current weights before replacing them. **Copy as model** and **Copy backup as
model** make a separate selectable model, starting its battle and practice
checkpoints from the same snapshot. **Import checkpoint** does the same for a
compatible `.bin` from another profile or experiment. Choose the source model
family for imports. A copy uses its family's normal learning method and keeps
independent weights when it trains. Use notes to record any overrides used
during an experiment. Model details and copies live under `combat-ai/models/`.

| Model | Recurrent cells | Parameters |
| --- | ---: | --- |
| Standard (35.3k/class) | 64 | 35,317 per class |
| Grokfast (35.3k/class) | 64 | 35,317 per class |
| Standard (64.1k/class) | 96 | 64,069 per class |
| Standard (101.5k/class) | 128 | 101,525 per class |
| Wide (699.2k/class) | 384 | 699,157 per class |
| Grokfast Shared (987.9k total) | 384 | 651,040 shared and 48,117 per class, for 987,859 unique parameters |
| Grokfast Shared Fourier Aim (988.4k total) | 384 | 651,040 shared and 48,197 per class, for 988,419 unique parameters |
| Grokfast Complex Cartesian (989.5k total) | 384 | 651,040 shared and 48,357 per class, for 989,539 unique parameters |
| Grokfast Complex Bearing (989.5k total) | 384 | 651,040 shared and 48,357 per class, for 989,539 unique parameters |
| Grokfast Full Complex (1.355M complex weights) | 384 complex | 846,016 shared and 72,719 per class, for 1,355,049 complex coefficients |
| Grokfast Full Complex Duel (12.3M complex weights) | 384 complex | 855,136 shared and 1,629,623 per class, for 12,262,497 complex coefficients |
| Grokfast Full Complex Gated (18.3M complex weights, experimental) | 384 complex | 1,045,920 shared and 2,466,743 per class, for 18,313,121 complex coefficients |

The two compact options load their existing checkpoints. Compact Grokfast
seeds its own random weights when first used on a fresh profile. The larger
options start from bundled copies of the 96- and 128-cell scaling runs, the
wide Arena warm start, and the final overnight Arena checkpoint. The 96- and
128-cell models use the scaling study's pooled contact inputs. Fourier Aim starts
with the overnight Arena weights and adds 80 weights per class for ranged aim.
The Full Complex models start from their own seeded random weights. Each model
saves its own learning progress in the profile.

Teams selecting the same model share its live class weights. A Frozen team
keeps its own snapshot while Learn teams train those weights. Different models,
including copies of the same family, have independent learners and checkpoints.
To train two independent versions of one family, use **Copy as model** first.
Changing a team's model during a match saves current weights and resets that
team's recurrent state; other teams keep their assignments and decisions.
Changing the default affects only teams using the default. Existing sight checks
keep their normal refresh schedule across a switch. Delayed outcomes are tied
to their original learner while it remains available in the match. A model that
cannot be loaded leaves the previous assignments in place and reports an error.
Models switched away stay resident until the match ends or that model is
reselected, so they can receive delayed credit. Using several models at once
requires memory and inference resources for each.

Grokfast adds twice the exponential moving average of the mean replay
gradient before clipping, with a decay of 0.98. The shared model carries the
average for its shared weights across class batches and uses the Arena run's
learning rate. On Windows, DirectCompute runs inference and replay for both
compact models, Wide, Grokfast Shared, both hybrid complex variants, and Full
Complex. Standard 57.5k and 92.9k and Shared Fourier Aim use the CPU. Full
Complex, Full Complex Duel, and Full Complex Gated require DirectCompute for neural inference and replay. The moving
average starts fresh whenever a Grokfast learner is loaded.

Choose **All classes**, an explicit checklist, or **None** per team. New field
actors use the allowed classes on initial deployment and reinforcement. Live
edits apply to future spawns. Restart a running battle for fresh rosters.

In Watch Battle, click a field bot to open **Bot decisions**. The panel
captures the bot's next neural decision and displays labeled inputs, layer
activations, action scores, target scores, and sensing scores. The **Target**
tab shows the actor used for the current decision and the choice for the next
one. All Full Complex models show the live **Complex aim** outputs and selected turn rate
in **Outputs**. The **Layers** tab shows both axes of the angular inputs.
Hover labels for help. GPU
decisions show live scores and recurrent state. Full Complex captures its
complex layer activations on the device. The other GPU models reconstruct the
intermediates from the same submitted input and weights on the CPU.

Battlefields with adaptive bots share the profile's compact Standard
`combat-ai/classes-v21.bin` and compact Grokfast
`combat-ai/grokfast/classes-v21.bin` checkpoints. Larger checkpoints have
subfolders under `combat-ai/` named `standard-57k`, `standard-93k`,
`wide-673k`, `grokfast-858k`, `grokfast-fourier-aim`, `grokfast-complex-cartesian`,
`grokfast-complex-bearing`, `grokfast-full-complex`, `grokfast-full-complex-duel`, and
`grokfast-full-complex-gated`. The standard and Valley desktop launchers
share the battle checkpoints. A custom `--user` path uses its own copies.
Larger filenames carry a `-v21` suffix, with fallback to v20, v19, v18, v17
and the previous filename. For compact models with no v21 file, the game looks for v20 through v4 in
descending order. Older checkpoints keep their weights and update counts,
with zero weights on combat inputs added since they were saved.
Checkpoints from before the life seed also initialize its weights at
zero. V12 and v11 also initialize the dedicated contact input weights at zero.
Earlier migrations also initialize the independent aim scores from angular correction.
For v9 and earlier, the new target-error weights in the shared encoder start
at zero. V8 also initializes the target scorer with a preference to keep focus,
and v7 initializes held-rune and ground-effect weights. Explicit older compact
files use an adjacent `.v21.bin` file for updates. Explicit older larger models
also save to an adjacent `.v21.bin`.
Original files remain available.
Search and retention heads and added observation columns start with zero
learned weights: a fresh or migrated policy searches the full 500 m circle
and retains contacts. Historical wrapped-angle columns and the former yaw
shortcut start neutral. Older complex yaw AimLock corrections start neutral
under the phase convention; their pitch correction is rotated into PitchLock.
The other steering and terrain heads are retained, including Duel's existing
unit-phase target-yaw input.
The first action continues the assigned route and leaves the weapon buttons idle.
Learn saves periodically, at match exits, and on mode changes. Replay and
actor memory live in the session. Possession resets the bot's local memory
and removes the player from its learning episode.

## Perception and combat

The compact models have 64 recurrent units split across three parallel LSTM blocks of
32, 16, and 16 units. The smaller blocks start with different forget-gate
biases. A 32-unit dense layer combines all three states before action and
request scoring. Bots share weights with their class. Replay uses six decisions
to reconstruct the recurrent state and trains over ten more, with one
additional observation for the value target.

Every model receives the actor's [native combat status](SIMULATION.md#combat-state)
and continuous duration through one learned encoder input. During an idle
interval of `t` seconds, it is `-t / (5 + t)`. It starts at zero and
approaches `-1`. In combat for `t` seconds, it is `0.1 + 0.9 × t / (5 + t)`.
Both curves give early changes more resolution. Full Complex networks receive
the value as a real component.

Every model also receives four native riding inputs: **Mounted**, **Mounting**,
**Mount cast remaining** (seconds divided by three), and **Mount available**.
Availability includes native support, combat, indoor and mode admission, plus
the neural retry rule and nearby on-foot captures. Each contact row has separate
**Mounted** and **Mounting** flags. Hidden contacts retain their last observed
flags until sight updates them, under the same rules as their other attributes.
The inspector shows the bot's saved mount state beside its selected action,
the observed target's mount state, a Mounting input group, and status on each
contact heading. A last-seen label distinguishes remembered contact state.
These inputs reach the real and complex encoders, CPU/GPU inference and replay.
V17 and older checkpoints retain their learned weights and counters while
new mount input, focus and retention coefficients start at zero.

Every model has 25 persistent contact slots: ten initially admitted friendly,
ten hostile, and five neutral. A shared encoder processes the contact rows,
then pools the three admission groups separately. A slot's explicit current
relation can change without moving the slot. Each row includes its exact
lifetime actor ID split across four components, and a known-dead flag.
Two additional eight-value inputs retain the encoded current visible enemy
and the nearest other visible enemy. Missing contacts leave their inputs at
zero. These inputs account for 512 weights per compact class model.
Rows contain relative right/up/forward position in native metres, velocity in
metres per second from the last simulation step,
visibility, time since last seen, facing, weapon state, class, capabilities,
whether the actor is human-controlled, a field bot, or an NPC, whether a summon
effect marks it, and current and effective maximum health, stamina, and ability
resource. Mana, Rage, Focus, and Energy share the existing ability resource
input positions. Each contact carries its class ID and its own signed combat
duration on the same scale. The bot's own class selects its policy weights.
Local positions use the shortest native arc projected into the observer's
frame, scaled by 45 metres and clamped. Contact range retains its 60-metre unit
without clamping at 1, so farther contacts have distinct distances. Existing
weights keep the same distance units and the checkpoint layout is unchanged. Velocity
is transported to the observer and scaled by 12 metres per second. The same
input geometry applies across longitude wraps and spherical frame switches.
An antipodal contact keeps its range and history with zero direction and
transported velocity. Antipodal objectives keep their distance and duty.
Projectile and Ward capabilities follow the native attack and secondary cast.
The bot also receives its own pools and faction index. Rimegate garrisons, officers, and stable
horses are NPCs and use their authored behavior.

**Life seed** is sampled from the map seed and actor's spawn serial. Full
Complex receives two pseudorandom components in `[-1, 1)` as one complex input.
The other models receive the real component. The seed stays fixed for the body
through target changes, possession, and recurrent resets. A respawn or Test
Cell round that creates a new body gets a fresh draw. Fresh real models and
older checkpoints start with zero weights on this input. Replay can learn to
use it to vary behavior consistently over a life.

Neutrals carry the same position, velocity, facing, class and capability
features. Nearby neutrals alone permit a route decision and a sense request.
Native diplomacy governs target and healing eligibility.

Every second of simulation (30 ticks), the model may update its search volume
and release any retained slots. Sweeps continue using the last valid controls
when a model decision is late. Isolated aim/class drills keep their broad
query while practicing weapon actions; Live fire uses the learned query.
The near and far arc outputs are complex:
their magnitude times 500 m gives their ground radius, capped at 500 m; their
phase gives a half-width of `pi - abs(arg(z))`. Zero phase and phases within
`1e-7` radians of zero mean a full circle. `0 + 0i` has zero radius and full
angular coverage. A third complex output gives the body's relative center
bearing; its magnitude is discarded, and a near-zero direction preserves the
previous valid direction. Two scalars give lower and upper normal heights,
scaled to +/-60 m from the scanning actor's feet. Bounds are ordered together
with their corresponding arc widths.

Reversing the two radius controls (the expected near radius greater than the
expected far radius) also requests farthest-first candidate admission. Native
bounds and their arc widths are swapped into a valid sector. Reversing Z-min and
Z-max favors higher altitude while ordering the height bounds for the same valid
volume; normal Z ordering favors lower altitude. Ground distance is primary.
Candidate priority is signed ground distance (negative for nearest, positive for
farthest) plus a height preference normalized inside the requested height band.
The height term spans at most `min(5 m, 0.05 * radial-band-width)`. Thus altitude
can choose between similarly distant actors but cannot overturn a larger radial
difference. Equal scores use distance, then the selected height order, then
lifetime actor ID. These
signals round-trip through the same eight controls and saved model observations;
no additional output heads or checkpoint migration are needed. Ordering affects
vacant-slot admission and refresh candidates; occupied retained slots never
reorder or evict themselves.
New candidates receive their first sight-check opportunities in this priority
order within the existing per-tick refresh budget. Previously unseen candidates
do not wait for a random refresh phase to claim a slot; retained sight proofs
continue using their normal staggered refresh schedule.

The footprint's side edges join corresponding arc endpoints with straight
native ground geodesics. Width combinations whose joins would leave the
radial interval are constrained toward the far arc's width. On spheres the
radius stops short of the antipode and height stays in the valid normal chart.
The executed sweep records its actual native origin and heading. Candidate
admission uses this recorded shape, current sensor range, and LOS for hostiles
and neutrals. Allied sensing stays available within 500 m of ground distance
and +/-60 m of normal height. Excluding an inner radius lets an archer reserve
admission capacity for distant actors even when a crowd is nearby.

The 500 m radius (about 547 yards), increased from 60 m, allows spotting groups
approaching distant battleground objectives. TrinityCore's reconstructed WoW server uses roughly
533 yards for BG/Arena visibility; that is a visibility reference, not a verified
Retail targeting or decision radius. See its
[native visibility constants](https://github.com/TrinityCore/TrinityCore/blob/master/src/server/game/Entities/Object/ObjectDefines.h#L32-L34).
The existing line-of-sight rules, 25 retained slots, refresh budgets, 60 m height
bounds, weapon reach and terrain-query limits remain separate. Learned search
outputs still select fractions of the maximum, so the same output now covers a
larger physical area without resetting model weights.
The executed footprint respects native numerical bounds on small spaces as well
as the spherical antipode. Broad spatial queries visit existing buckets, keeping
their candidate work bounded by the spatial index rather than empty chart cells.

Newly admitted contacts fill vacant slots. Slots never sort, shift, expire,
or free themselves because an actor leaves LOS/range or is confirmed dead.
Hidden records retain their last observed position, velocity, facing, pools,
and combat state. A hidden death remains unknown until observed. At each sweep
the policy has a keep/release output for every occupied slot. Release is bound
to the lifetime actor ID observed with that decision; a delayed result cannot
discard a different actor that subsequently occupies the same slot. Released
IDs are excluded from the immediately following sweep so another actor can
fill the vacancy. Search controls, sweep age, occupancy, admissions and capacity
flags are model inputs. Learn explores query controls on 10 percent of sweeps
and samples retention on each sweep. Replay trains their log probabilities with
bounded combat-return advantage; non-exploratory sweeps train retention only.

The policy scores visible hostile contacts that meet its combat orders and
can choose to keep the current target. All candidates use the same scorer.
A choice carries the actor ID into the next decision, about 100 ms later,
when the simulation checks eligibility again. New target selections also
use the same current geometric sight proof as the observation. The current
target keeps its contact row when other enemies get closer. If the selected
target becomes unavailable, the bot can fall back to an eligible retained
contact. Native routing also uses the retained list for policy-controlled actors.
Bots may switch focus while a weapon is prepared or in motion. The current
decision's action uses the target that was observed with that action. Focus
scores learn from combat return alongside action and inspection scores.
The AI Test Cell enables target choice in Live fire rounds.

Facing uses two floating-point values. The forward score is positive when the
contact faces the bot and negative when it faces away. The signed side score
is positive when the bot is to the contact's right (clockwise from its heading
when viewed from above), and negative on its left. The current enemy has a
dedicated horizontal pair alongside the contact rows. An enemy remembered
out of sight keeps its last observed orientation.

### Search-area census and inspector inputs (v21)

Three independent scalar inputs report friendly, visible hostile and visible
neutral actors inside the executed native search footprint. They exclude the
scanner itself, obey the current ground-range and height bounds, and count
before the 10/10/5 retained-slot limits. Previously released actors can still
count without being re-admitted in the immediately following sweep. Friendly
counts do not require LOS; enemy and neutral counts require a current geometric
sight proof. Hidden or unconfirmed actors do not count. Sight refreshes keep the
existing shared per-tick budget, so enemy/neutral counts can be lower bounds
while checks are pending. Each input is count / 384. Full Complex gives each its
own complex encoder column with zero imaginary component; the three counts are
not packed into unrelated imaginary components.

Current-target range now preserves distance / 60 m above one, matching retained
contact range. The former saturation at 60 m no longer collapses distinct distant
engagements. Existing weights keep their units below that distance.

Aim-cone ally/enemy flags use each visible contact's current relationship,
including actors retained in a formerly neutral slot. The cone angle comes
from its confirmed native point, avoiding angular distortion from the learned
position columns' 45 m saturation. Neutral, hidden and known-dead records do
not supply these ally/enemy flags.

V21 encoder migration preserves all existing input weights, including both water
components, and initializes the new census columns at zero. Other layers and
training counters are retained. Full Complex v19 and earlier also receive the
previous Fourier-removal migration when loaded directly.

Bot decisions displays complete model input channels: rectangular `a + bi` or
`a - bi` for paired quantities, magnitude and signed phase in degrees for polar
values, and scalars for scalar channels. Tooltips explain component meaning,
units, normalization, availability and stale-memory rules. Pitch error and
predicted pitch motion share one rectangular channel; the predicted yaw change
is a separate phase. The inspector follows the actual encoder packing, including
separate scalar copies retained by the existing architecture.

Contact choices appear in numerical S01-S25 order, including empty slots, with
Friendly/Enemy/Neutral descriptions. This is display order only: the trained
target-output indices are unchanged. Descriptions reflect current saved relation
and the number within the slot's original admission group. The debug retained
list includes an optional empty-slot filter. Every contact record keeps its
stable identity across visibility, distance and relation changes.

Each bot-contact pair gets a staggered sight refresh once per simulation second.
Current focus and close stealth glimpses can refresh at the decision cadence.
A tick processes at most 256 contact refreshes and defers excess work.
Range, height, footprint, duplicate and capacity filters precede LOS checks.
Unchanged endpoints and geometry reuse their proof; changed geometry must
have a current proof before live data is published. Unknown or deferred sight
leaves the retained snapshot stale. Current shared-table answers and GPU
batches avoid redundant native rays. Focus confirmation and sense replies reuse
the observation proof. Retained snapshots are projected into the observer's
current frame at inference without changing the saved world-space observation.

Hyperbolic maps share one sparse 3D visibility table per world. The Klein chart
indexes eye and chest volumes at two resolutions, including separate height
cells. Near the origin at a 48 m curvature radius, the fine cells measure about
0.38 m by 0.38 m by 0.09 m. The physical scale varies across the chart. Each
unordered volume pair stores bit-packed clear, blocked or unknown
flags for terrain and structures. A definitive result applies to every native
geodesic between the two volumes. The simulation compiles up to 12 requested
rows on ticks with spare time. Doors, ruins and other structure changes expire
the structure answers through the geometry revision. Static terrain bounds
remain valid during those changes.

On Windows, eligible unresolved rays are batched on DirectCompute on procedural
hyperbolic terrain. A ray near uncertain terrain uses native CPU sight. A ray
clear of terrain with possible structure cover uses native collider samples.
Authored terrain fields use native terrain checks, and spherical maps use the
native sight path. Stealth awareness, weapon collision and damage use the
current simulation state.

The bot gets the signed elevation change of each supported short step and an
estimate for the nearest visible airborne projectile approaching it. Threat
eligibility uses the launch faction's current hostility toward the bot, as
projectile damage does. Two body-height probes
estimate cover where the bot stands and at each candidate step. They can use
an incoming projectile, an observed ranged enemy, or a last-seen enemy
position. The model can distinguish exposed, partly sheltered and sheltered
positions. Cover probes may use any available row in the shared sight table.
Probes also reuse exact results while both endpoints and geometry stay fixed.
Native checks for unresolved pairs use a separate work allowance for incoming
fire. A result can be unknown until a check completes. The estimate uses
native sight lines, and arcing shots still follow their simulated paths.

The model sees up to four nearby ground effects within 16 metres, including
friendly and enemy runes and neutral supply pickups in Coppermere and Gulch.
Each row has an exact instance ID, a type ID, placement faction and its relation
to the observer, local right/up/forward position, arming and expiry times,
trigger and effect radii, and damage where applicable. The instance ID stays
the same when the effect changes slots. A rune replacement or pickup respawn
gets a new ID. A visible ground effect can give a bot a decision even without
an enemy contact. The shared sight table checks visible centers, with at most
24 exact ground-effect sight rays per tick when the table cannot answer.

Bots get a short-lived signal for an arrow striking their physical shield,
remaining damage absorption from Ward and Aegis, and remaining healing
absorption. Wind-up, recovery, draw and shield observations carry remaining
times or amounts. A separate shared encoder reads up to ten beneficial and ten
harmful effects per decision. Actors can carry any number of effects. Each
observed effect has an ID, duration, stack count and two
signed numeric values. A duration of `-1` represents an effect without expiry,
including the Sneak toggle. Vanish adds its own timed effect. Empty entries
are zero. Ward and Aegis report remaining shield points in the first data
value. Healing absorption has its own ID and reports remaining healing it
can intercept. A Cleric also sees the chosen patient's remaining healing
absorption. Built-in effects and healing absorption have priority when the
observation fills. [Native effect rules](ACTOR_VALUES.md)

A second output can request an effect inspection of one contact, inspect cover
against a hostile or neutral contact, or skip. Its shared request scorer
receives the relation as `1` for an ally, `-1` for a hostile, and `0` for a
neutral in real models or `i` in Full Complex. The scorer
uses the contact's features and the bot's current recurrent state. It selects
one request in parallel with the normal combat action. Replay trains both
choices against the resulting combat return.

The simulation binds the selected slot to its actor ID at the original decision.
At the next decision, about 100 ms later, the reply includes the exact ID in
four components and its stable slot if it is still listed. The reply also
reports the faction when available. Every model receives the reply's admission
group and its normalized slot within that group. An effect inspection returns
up to ten buffs and ten debuffs. Hostiles and neutrals have to pass a current
sight check. Hostile effects also require current stealth awareness.
Cover requests can use an explicitly aged last-known position, even when a
full effect inspection is unavailable. They check the current position and four
steps roughly 2.4 metres away. The shared sight table supplies any available
answer, and a separate budget limits exact ray and walking queries.

### Terrain context in Duel and Gated

These models receive the actor's Fermi X and Y, normal Z, heading, map and
battleground identities, and the map's closed-ground flag. Each identity is
encoded in four 16-bit fractions. The three curvature inputs are signed
sectional curvatures for the XY, XZ and YZ planes. The current metric supplies
the same value to each. Arena also supplies lives and time left, with `-1`
for an unlimited rule. The active native route contributes the next waypoint,
plus distances to the next sharp turn or substantial grade or floor change
within the route preview. [Native coordinates](GEOMETRY.md)

The sensing head can select Floor, Route or View for a point. Point candidates
include the next waypoint, objective, current or last-seen contact, three
nearby directions, and distinct lower and upper supports from the previous
reply. Each request binds the candidate's native position at decision time.
Bots can also make terrain decisions at a slower cadence while following an
out-of-combat route.

- **Floor** returns the nearest clear supports that bracket the requested Z.
  A single support repeats its height and carries a side flag. An exact
  height match fills an empty slot, leaving the adjacent floor visible.
  A missing support has an explicit status.
  Nearby replies also include the native direct-walk result when the start
  has footing.
- **Route** asks for the nearest supported height to the requested Z. Pick
  a returned floor to ask for that level explicitly. Searches use the native
  navigation graph and can report Pending, Unreachable or Stale. A completed
  reply has estimated length and travel time, up to five points at about 2,
  4, 8, 16 and 32 metres along the path, and separate turn and floor markers.
  The actor's existing movement route continues during a query.
- **View** reports sight and cover at the resolved floor against a current
  or remembered hostile contact. It shares the native cover query budget.

Local probes cover 24 metres and route requests cover 120 metres of native
ground distance. One route probe per actor can wait in the bounded queue.
Movement routes get first use of the per-tick search and sweep budgets.
Route previews use a capped share of the remainder, resume across ticks, and
reuse validated connector and route results at the same native points.
Geometry changes invalidate both caches.
The **Bot decisions** panel shows request scores, the map and navigation
inputs, and the last reply. Pre-existing Duel and Gated checkpoints retain
their weights and update counters. The added encoder and request weights
start at zero after migration. The new requests initially tie Skip, and Learn
can train them through exploration and replay.

### Aiming and weapon actions

An Arcanist's rune preview uses the native first-solid trace and full placement footprint.
The aim-alignment inputs use an estimate based on the nearest visible contact
in a narrow cone and report that contact's guard raise.
When a field bot engages, its existing facing is the starting direction. Every
100 ms, the policy chooses one combat action and can also steer or hold aim.
With Alignment, Fixed, or Fourier aim, the coarse and fine score pairs each
produce a complex rate. Right and up are the positive pair. Left and down
are the negative pair. The real component turns yaw and the imaginary component
turns pitch. The complex error magnitude locks aim within 0.17 degrees.
The coarse proposal can request up to the native turn speed. The fine proposal
can turn up to 0.018 radians in one decision and can specify smaller corrections.
The native simulator limits the combined turn every tick, including the slower
turn rate while holding a shield. Blade aim starts at body alignment, and
replay scores the predicted enemy pose one decision ahead. Bows and arcane
bolts use native flight, including arrow drop, launch motion and target velocity.
The Combat steering trial uses discrete learned nudges.
Combat return trains the combat action, target and sensing choices, including
when the ranged bot draws, charges and releases. Held rune placement uses the
existing aim policy.
The Fourier Aim model adds a parallel correction to native bow and arcane aim
in battles and Live fire. It projects sine and cosine of target bearing, pitch
error, range and local horizontal velocity through eight learned frequencies. Sine and centered
cosine features feed a zero-initialized yaw and pitch projection. Replay trains
it against the change in native aim predicted one decision ahead. The resulting
correction is capped at 0.10 radians per axis.
A focus choice takes effect for the following decision. Primary and Secondary
use that direction, including the Oathkeeper's hammer and Judgment and the
Arcanist's rune placement. Radiance can heal an ally in aim or fire a bolt along
the current aim. Guard, Ward, Sneak and Vanish are policy decisions as well.
A bow draw, catapult load or charged bolt waits for the policy's release.
The rune action starts a held preview. The model receives its remaining hold
time, can adjust aim while holding, and chooses Release to place it when the
native footprint is valid. An uncompleted hold expires after three seconds.
Neural bots receive decisions every 100 ms, including outside combat. Their
action choices use native readiness, resources, capabilities and physical
movement checks. They can sprint, guard, sneak, aim and prepare attacks before
spotting an enemy. Tactical distance thresholds and class-ability opportunity
heuristics are handled by the learned policy. Native turning, cooldowns, sight,
weapon timing and collision resolve these inputs. A missing decision leaves the
weapon buttons idle.

All three Full Complex models use **Complex** steering by default for guided aim on visible
targets. The encoder gets three complex inputs: unit phase for native yaw
error, pitch error paired with its predicted change over 100 ms, and unit
phase for the predicted yaw change. These estimates use observed actor and
target velocities in the native geometry. All models also encode circular
target and held-look yaw as cosine/sine pairs. Bounded pitch and angular
speeds remain scalar quantities. The GPU returns six complex steering values:
coarse sensitivity, fine sensitivity, positive direction, negative direction,
yaw phase and pitch lock. Yaw phase discards magnitude, with a near-zero value
falling back to the native estimate. Pitch lock uses its real component.
Sensitivities and opposing direction outputs retain yaw/pitch components.
The coarse and fine turns compete on predicted error reduction within the
legal aim mask and native turn budget. A hold error within 0.17 degrees
requests zero turn. Replay trains toward the short-horizon aim estimate;
yaw phase uses a normalized chordal error with a small norm regularizer.
Weapon actions and focus still pass their usual
legality checks.

Older Full Complex checkpoints, including saved model copies, load their
retained weights and training counters. V20 removes the dedicated Fourier aim
neurons, their projection, the Duel/Gated Fourier context head and its two GPU
output components. Duel and Gated preserve their learned complex steering.
The original Full Complex model gains the same six complex steering heads and
three input columns, starting at zero learned correction on migration. Its aim
outputs start from the native angular error and Learn can refine them. The
separate real-valued **Grokfast Shared Fourier Aim** model retains its Fourier
branch; `fourier` is no longer a valid aim objective for Full Complex models.

The 32-output action layer includes a fixed **mount** action at slot 28 and
three fixed slots for extra abilities
corresponding to RB, LB, and RB+LB. Each configured slot reports its reach,
resource cost and cooldown, and the policy can select it independently.
Native targets, resources, footing and cover validate each cast. The six
playable classes author their loadouts in the unit definitions. The scripted
combat policy may use the same actions when a tactical opportunity is present.

The neural mount action stops the actor and requests the same validated native
mount cast used by player input. The actor holds position during the three-second
cast, including gaps between decisions, then resumes its route at mounted speed. Movement,
jump and combat choices can interrupt casting. Choosing mount while riding
dismounts; a combat choice consumes that decision as a dismount before a later
decision can attack. The siege chassis has no mount action. Mounting follows
the rules in [Simulation](SIMULATION.md#riding), including objective restrictions.
An available action does not imply an older policy has learned when to use it.

### Medium Arena objective practice

Choose **Battlefields → Arena → Waypost Commons → Domination**, or enter
`coc waypost` in the console. Choosing Waypost from an unchanged Skirmish preset
selects Domination. Team settings still choose participating teams, classes,
models, and Scripted/Learn/Frozen. F8 retains the same native objectives and
learning while fast-forwarding. The desktop launcher picks up these changes
on its next build; existing running sessions retain their frozen runtime.

Orchard, Quarry and Watch have six-second on-foot captures and two-second
resource pulses. Their connecting terrain routes are deliberately long enough
for a completed three-second mount cast to be useful. Native orders distribute
fighters among the posts; learned actions decide local movement, fighting,
mounting, and dismounting. Captures share a fixed reward pool of 2 among learned
contributors. Interruptions deduct up to .20 in proportion to capture progress
lost; clearing an assault shares up to .45 on the same basis. Actual defenders
share .06 per scoring pulse. Empty posts give team score but no personal reward.

## Objectives and learning

Assigned native objectives across modes now provide bounded travel feedback.
Only new closest positions in native ground distance earn progress credit
(.003 per metre, at most .35 per assignment). This distance is a ground-geodesic
potential, not an induced terrain route-length estimate. Retracing ground,
circling, airborne shortcuts, and administrative teleports do not pay it again.
A retained mount decision can earn up to .18 per assignment, only after useful
mounted progress repays the full elapsed cast/travel time at ordinary foot speed.
There is no reward just for pressing Mount or completing a cast.

A voluntary cancellation or a dismount within four ground metres of the cast
start delays the next neural cast until the bot is four ground metres from
where it ended the attempt. The decision that causes an unnecessary cancellation
or short dismount costs .025, including outside objective modes. Combat,
on-foot capture, effective support opportunities and forced endings are exempt.
Learn and Frozen both use the retry rule. A bot inside its assigned on-foot
capture area can dismount and cannot start a new cast there.

Safe unfinished objective travel has a small .0006 opportunity cost per
decision after a three-second grace period. During a cast it goes to the
retained mount decision. Combat, nearby defenders and active support are
exempt. Arena live status and bounded reports include separate
`neural_mounts` totals for cast starts, completions, cancellations, dismounts
and the costs of unnecessary endings.
During a quiet mount cast or a mounted objective approach, random action exploration falls to 1% per decision
from the normal 24%/10%. The model can still choose any admitted cancellation
action. Nearby threats and arrival restore ordinary exploration. This gives
completed casts and useful rides a chance to produce learning examples.
No observation/output layout or checkpoint migration is required.

Mode rules provide the active duty, objective position, ownership, contest
and capture timers, allied channeler when known, and score or reinforcement
progress. Gulch supplies the flag team and drop timer for the assigned goal.
Sandbox outposts provide their current owner. Learn and Frozen fighters can
fight and move across the radius used by scripted sentries. Their inputs still
include the assigned duty and objective position. Contact and attack ranges
apply, and leaving the post carries no separate learning penalty. The combat
policy can protect a capture, fight from a post, and support a carrier.
Morale and relative squad strength are observations for the policy. Companies
with members controlled by a neural policy use learned withdrawal decisions, and native
low-morale retreat and automatic retreat sprinting apply to scripted bots.
Damage and healing rewards taper as a recipient repeatedly
loses or regains health within one fight. A kill shares a fixed bonus with up to
four recent damage contributors. An arrow that hits a physical shield costs
0.004, a complete arrow miss costs 0.035, and a magic miss or range expiry costs
0.040. A melee swing that completes its strike without contact costs 0.003.
An ordinary arrow has no flat launch fee. A valid hit that spends an
absorption shield still counts as a hit. Delayed projectiles, wards and runes
retain decision credit.

Deaths caused by `kill`, `killall` or a fatal hit while seated at a garrison post
end the victim's learning episode without charging it for the fatal damage or
the death. Seated eating and drinking count. Replay skips the unfinished final
transition and retains the earlier decisions. The simulation records the casualty.

A melee bot can lose 0.008 for waiting or jumping through a ready, aligned
opening, or 0.003 for standing idle within reach while it could be aiming or
moving. Moving away from the same nearby enemy costs 0.04 per metre, capped
at 0.006 per tick. Both costs require at least 55% health, a ready weapon and
a visible enemy. They pause during recent damage, incoming projectiles, the
target's active blade action, Vanish cover, ordered retreats and objective
duties. The Test Cell applies them in Live fire.

Use `tmisspenalty off` to disable learning penalties for empty melee swings,
missed arrows, non-siege spell projectiles and Judgment misses in the current battlefield.
`tmisspenalty on` restores them. The setting is read when an attack resolves
and stays in effect when switching weight sets in that battlefield. It applies
to new rewards. Existing replay and the current moving average keep their
history.

Objectives share fixed pools among actors that contribute to admitted events.
A channel stop pays for progress actually lost or for a lethal interruption.
Gulch credits the first pickup in a flag run and retains the carrier's decision
through the scoring event. Actual aid can share an escort pool. Sight, range,
capture and route rules still govern execution.

Coppermere offers idle soldiers a slower rotation choice when a validated
incoming call or a contested base needs relief. The match presents one
reachable destination at a time, with travel time estimated from the terrain
route graph, remaining time, report age, outgoing reserves, and defenders
present or already responding. The match admits volunteers against current
coverage and availability, keeps at least two posted defenders when they are
present, and retains the last healer in a small garrison. An unstaffed
contested base can get a native first responder. Committed volunteers earn
credit for arriving and defending the position, and can lose credit for
failed movement or a lost base. While adaptive combat is off, the previous
Coppermere relief policy applies. The team-chat interpreter supplies
structured reports and keeps its other request types.

The sandbox company planner, Rimegate army orders, and Timberline flag
assignments set long-range movement. A local learned step borrows the movement
goal for that step. Flag carriers and active channelers follow their objective
rules and pause adaptive combat inputs. Short combat steps and objective rotations
use the same class models and separate replay records for their different
reward delays.

Windows prefers the high-performance hardware adapter for DirectCompute.
During rendered play, a CPU-capable model can use CPU inference when its GPU
result misses the one-tick deadline. Late GPU results are discarded. The Full
Complex models require a timely GPU result to issue a neural decision.

F8 and bounded unrendered runs use native sight queries. The supported wide
models submit batched inference and replay to DirectCompute. The compact
models use CPU inference and continue sending replay updates to the GPU.
CPU replay updates can share their independent sequences across up to eight threads. The learner
reduces results in replay order and retains its six-tick minimum between
updates. Practice lanes reuse any existing sight proofs and spend their
unrendered ticks on live sight queries. Fast-forward also reuses static
footing and clearance checks at the same position and heading. Current
orders and nearby bodies are still checked on every probe.

Bounded runs can select `--combat-ai learn|frozen|off` or force CPU with
`--combat-ai-cpu`. Use `--combat-ai-cpu-los` to compare CPU sight with GPU
inference and training in rendered profiles.
Reports contain sight batch and fallback counters, table hits and compiled rows,
peak refreshes per tick, the checkpoint digest, class updates, aim and movement
actions, admitted rotations, and objective credits.
Sandbox profiles with `--native-cpu-profile` also time contact sight,
environment probes, and learner work separately.

## AI Test Cell

Open **Battlefields → AI Test Cell** or enter `coc aitest`. The cell starts
learning as soon as it opens. Each class has independent lanes with fresh
actors every eight simulation seconds. The default roster has twelve lanes for
Archers, Arcanists, Swordsmen, Infiltrators, Oathkeepers and Clerics. Select a row to
watch that lane up close or **Overview** to see the room. The drill panel
stays available during character play.

Open **Time** to choose a speed from 0.5× to 20× with graphics and audio
still active. This setting is saved for the AI Test Cell. Press **F8** to
run the simulation at full throughput. The window shows progress once a second
while battlefield graphics and audio are suspended.
Press **F8** again to return to the selected speed.

- **Ranged aim** varies target range and the trainee's starting yaw.
- **Moving target** changes direction and speed on native footing. The dummy
  can cross the lane, close or open the distance, and pause before moving again.
- **Radiance** gives Clerics a hostile target for their staff attack.
- **Turn and strike** starts the opponent inside melee reach at a randomized
  bearing. Swordsmen, Infiltrators and Oathkeepers practice their native
  sword, blade and hammer attacks.
- **Judgment** gives the Oathkeeper a target beyond hammer reach and within
  spell range. The cell counts successful native casts.
- **Sneak and Vanish** gives the Infiltrator a weakened target facing away.
  The bot can enter Sneak, land a surprise hit, finish the target, and spend
  the earned Vanish. Hover the lane's hits to see each ability count.

**Target setup** takes effect when the next round starts. **Mixed** shuffles
all four setups every eight rounds. Each lane gets each setup twice in
consecutive rounds so guided and independent practice cover the same setups.
**Behind** starts targets about 154–178° off the bot's heading. **Above** and
**Below** put the target uphill or downhill at varying compass bearings on
walkable terrain and include pitch adjustments for melee weapons. **Level**
starts both actors at the same elevation. Starting positions and aim angles
vary across rounds.
Hover the lane's target setup for the actual starting bearing and height
difference in the current round.

With **Practice environment** set to **Off**, a trainee sees one target and
gets the legal aim and weapon actions for its drill.

Autonomous Complex also restricts Off and Contacts to the displayed skill's
weapon actions. Turn and strike cannot earn hits from extra area abilities,
and Judgment practices its own cast. Analog look and movement remain learned.
Live fire, Mirror duels, Class abilities and ordinary battles keep the body's
full controls. Standalone AI Test Cell practice uses no Autonomous Complex
guided demonstrations, aim targets, alignment input or turn-improvement
reward. Explicit Autonomous Training curriculum episodes label demonstrations
separately as described above; ordinary play retains policy autonomy.

- **Contacts** adds a friendly fighter and a roaming hostile. Crossing depth,
  angle and width vary across rounds. Contacts follow native routes and
  appear in the trainee's normal contact list.
  The trainee can request effect or cover information about contacts while
  continuing the aim drill.
- **Live fire** replaces the dummy with a fighting opponent, adds a supporting
  archer or arcanist and enables stone cover. Trainees use their full legal
  combat actions, active sensing and ordinary combat rewards. Every round is
  independent.
- **Mirror duels** puts two bots of the same class and selected model in each
  lane for 20 simulation seconds. Both sides use the full legal actions and
  native combat rewards. Hits and attempts count both sides. **Decisive duels**
  counts completed rounds with one survivor. The scenario records a draw when
  both survive or both die. Each round starts with fresh actors.
- **Class abilities** rotates through each class's three abilities. Each round
  stages a situation for the displayed ability, such as a nearby enemy winding
  up a swing, a wounded ally under fire, or a moving enemy near an armed rune.
  Approach bearings, starting distances, ally injuries and attack timing vary.
  Trainees choose from their full legal actions. The scoreboard counts legal
  offers, successful casts and observed outcomes separately. With reward
  shaping enabled, a verified outcome can earn a small bonus once per round.

The setting takes effect at the next reset. The scoreboard counts independent
rounds for the current target setup and distractions setting. Off and
Contacts in Learn alternate guided demonstrations and independent rounds.
Replay scores the demonstrated actions alongside the outcome rewards and
makes room for draws and releases in each practice batch. Shaped practice
credits turns that reduce angular error and confirmed hits. The first hit on
a moving dummy in a round earns an extra 0.08. In independent Off and Contacts
rounds, recent resolved projectile accuracy scales the ordinary practice hit
bonus from 85% to 100%. Each completed projectile contributes one observation.
An unfinished projectile at reset is excluded. The first damaging hit can
also earn up to 0.06 for early alignment, with an allowance based on the
initial angular error and native turn speed. Off and Contacts use a tenth of
the usual projectile miss penalty with shaping enabled. `tmisspenalty off`
disables the ordinary miss penalties.

**Aim time** shows time from first sight to alignment among successful
acquisitions. Hover it for the acquisition count. Hover **Attempts** to see
how many resolved projectiles reached a target the lane scores. The JSON report
also records the time from first alignment to the first damaging hit.
Hits count damaging events on scored targets, including periodic effects in
full combat; hits divided by attempts is not a common accuracy measure across
classes. Judgment attempts count native admitted attempts, including misses,
for both categorical and independent-button controls. Autonomous Complex does
not compute the geometric alignment metrics, so its Aim time is unavailable.
**Frozen** uses the checkpoint's own choices with exploration disabled.
`--ai-test-unshaped` runs Learn with the same setups and ordinary rewards and
exploration for comparison.

The test cell opens with the model selected in title Settings. Change it
with **Bot model** in the cell panel to switch checkpoints during practice.
It writes its checkpoints in a `test-cell` subfolder of each model's
checkpoint directory, including on exit through `coc`. Select **Use
checkpoint in battles this launch** in the cell panel to use that cell
checkpoint with the matching model in battles.
`--combat-ai-checkpoint` also accepts an explicit file for Standard. Set the
teams to Frozen to compare a checkpoint before further learning.

Run a bounded, unrendered training session from the repository with the
agent playtest, or pass the same game arguments to a native build.

```powershell
& .\tools\playtest.ps1 -Agent -GameArguments @(
    '--ai-test-seconds','600','--ai-test-classes','infiltrator,oathkeeper',
    '--ai-test-setup','behind','--combat-ai-cpu')
```

`--ai-test-classes` accepts Archer, Arcanist, Swordsman, Oathkeeper,
Infiltrator and Cleric IDs such as `core:archer` or `archer`. Choose one to four copies
per class and up to 16 total lanes. `--ai-test-targets` selects `stationary`,
`moving`, or `mixed` for ranged lanes. Every second Infiltrator and Oathkeeper
lane practices its class ability. `--ai-test-setup` selects `mixed`, `level`,
`behind`, `above`, or `below`. Set `--ai-test-distractions off|contacts|live-fire|abilities`
or `--ai-test-distractions mirror-duels` to select the practice environment. The same settings work with
`--session core:aitest` to watch the drills. Each opening picks a fresh seed.
Hover the round number to see it, or supply `--ai-test-seed` to repeat a
scenario. `restart` keeps the seed. Headless runs default to seed 17431.
`--ai-test-seconds` advances a bounded number of simulation ticks as fast as
the engine can run. Its `ai-test-cell.json` records ticks and completed updates per wall-clock second,
the checkpoint path, decisions, actual attacks,
hits, rounds with a hit, mean time to first hit in those rounds, and class
updates. Each lane includes results by
target setup, counts of hits on moving dummies, acquisition time, projectile accuracy,
counts of decisions that saw allies, multiple enemies or incoming projectiles,
and native counts for Judgment, Sneak entries, surprise
hits, and Vanish. Class ability results are grouped by ability ID under
`abilities` and include rounds, legal decisions, choices, casts and outcomes.
The `scoreboard` field contains the independent combat results shown in the aim
and live fire HUD. The lane and setup totals include demonstrations. Evaluate a
Frozen checkpoint with a different seed and in a sandbox battle to measure
what carries over.

For a matched aiming trial, `--ai-test-single-action` restores the former
one-choice controls and observation for a headless run. Use copies of the same
starting checkpoint and evaluate both arms with `--combat-ai frozen` on seeds
held out from training.

`--ai-test-aim-objective alignment|fixed|combat|fourier|complex` compares steering
objectives with independent actions. All Full Complex models default to Complex
for blades and ranged attacks. Fourier is available only for Grokfast Shared
Fourier Aim. Other models' aim drills default to Alignment. Their Live fire
uses Alignment for blades and Fixed or Fourier for ranged attacks. Fixed uses geometric steering and gives
replay no aim gradient at guided decisions. Combat uses the previous shared
combat return for steering. Named trials use separate checkpoint folders
unless an explicit file is supplied.

### Complex LSTM trial

Both models pair the 96 cells of the third LSTM branch into 48 complex pairs.
Real gates control the two components. A learned unit complex multiplier
rotates the retained state, and two complex weights per pair project the
geometry inputs into its write candidate. Policy scores stay real. The phase
multiplier uses rational arithmetic and the Cartesian path uses only the
existing tangent components. Bearing adds one length normalization per observation.
The GPU caches dense weight transposes and target weights, prepares replay
observations in parallel, and rolls out the three LSTM branches independently.
Recurrent history and Grokfast averages live in VRAM. The GPU reduces dense
gradients in parallel. After the learner accepts an update, the GPU updates
its cached live models and averages.

- **Cartesian** uses `forward + i*right` for horizontal position and velocity.
- **Bearing** uses the normalized horizontal position and rotates velocity
  into the along-bearing and across-bearing axes. Zero horizontal position
  supplies zero for both complex inputs.

Use the visible focus when available, then the nearest visible hostile. With
neither, both inputs are zero. The normal observation still supplies height,
range and other scalar features. Both models seed from the bundled overnight
checkpoint with zero added weights, so its initial recurrent policy carries over.

Choose either variant from **Bot model**, or use `--ai-test-model
grokfast-complex-cartesian` or `grokfast-complex-bearing` with
`--ai-test-seconds`. Add `--ai-test-fresh` to start the base weights from the
seeded random initializer in a separate `test-cell/fresh` folder. Later runs
with the same arguments resume that folder's checkpoint. Use the same model and
optimizer flags with `--combat-ai frozen` and a held-out seed for evaluation.

### Full Complex

Choose **Grokfast Full Complex** in **Bot models** or run an AI Test Cell with
`--ai-test-model grokfast-full-complex`. The model uses FP32 real and imaginary
components throughout its encoders, 192/96/96 LSTM blocks, and scoring heads.
Complex multiplication couples the components. The LSTM gates learn a
sigmoid magnitude and a phase, so the forget multiplier stays inside the unit
disk. The final action, focus and sensing scores project to real values for
the existing decisions. Its checkpoint stores 2,710,098 FP32 components.

A 288-unit parallel branch takes the current observation encoding and the new
hidden state before the heads. The extra capacity gives immediately changing
contact and movement cues a direct path into decisions alongside recurrent
memory. The first 32 units have per-class connections. The shared contact
encoder sees the second harmonics of bearing and facing and the contact's
motion along and across its bearing.

The six complex steering heads learn from the native aim estimate one decision
ahead. Unit complex yaw phases meet continuously across the angle wrap, while
pitch and sensitivity outputs retain their native interpretation. There is no
dedicated Fourier aiming branch. Inference, gradients and the Grokfast weight
update run on DirectCompute.

### Full Complex Duel

Choose **Grokfast Full Complex Duel (12.3M complex)** in **Bot model**. Its
2,304-channel decision branch processes fresh observations and recurrent state.
Each class owns 2,048 of those channels for its own action timing and ability
combinations. Each decision evaluates 2,484,759 complex coefficients for its
class. The standard battle and Test Cell checkpoints use separate files in the
`grokfast-full-complex-duel` model folder. This model starts with seeded random
weights and requires a hardware DirectCompute device for inference and replay.

The contact pools use eight attention heads with complex query, key and value
projections. Real scores use normalized Hermitian similarity, and each contact's
sigmoid weight can vary even in a one-opponent duel. Activations bound the
modulus without changing phase. Activation tiling keeps GPU shared memory
bounded as the decision branch grows. [Complex-valued Phase-Coherent Transformers](https://arxiv.org/abs/2609.22415)

The 96-cell third recurrent branch starts with retention times between four
and sixteen decisions. The forget gate rotates and decays the carried state.
It also scales each new write by the square root of the remaining variance.
The input includes visible weapon recovery, guard breaks, recoil and disable
times. Local movement, aim, projectiles, objectives and ground effects use
complex tangent-plane pairs. Yaw uses phase across the angle wrap. The ranged
complex steering also reads the current decision activation and learns from
the native one-decision-ahead aim target. [Resurrecting Recurrent Neural Networks for Long Sequences](https://arxiv.org/abs/2303.06349)

In the AI Test Cell, select **Practice environment → Mirror duels** and press
**F8** for unrendered training. The next round starts with the requested
environment. The cell saves progress periodically and on a clean exit.
For a bounded run, use `--ai-test-model grokfast-full-complex-duel` with
`--ai-test-seconds` and `--ai-test-distractions mirror-duels`.

### Full Complex Gated experiment

Choose **Grokfast Full Complex Gated (18.3M complex)** in **Bot models** or use
`--ai-test-model grokfast-full-complex-gated`. This separate family has
18,313,121 unique complex coefficients (36,626,242 FP32 components), or
about 1.5 times Full Complex Duel. A decision evaluates 3,512,663 complex
coefficients for its class. Its checkpoint version and filename are separate
from every existing family; it starts from seeded random weights.

The decision branch has 2,080 channels: 1,792 class-specific and 288 shared.
Each channel now has two complex projections of the concatenated new hidden
state and current observation encoding. One produces the value, and the other
learns an input-dependent complex gate. For complex projection results `v` and
`g`, the channel is

```
(v / sqrt(1 + |v|^2)) * sigmoid(real(g)) * (1 + i*imag(g)) / sqrt(1 + imag(g)^2)
```

The gate can suppress or rotate a feature before the output projection. Its
magnitude stays below one; it uses both real and imaginary trainable
components. This spends the added parameter budget on multiplicative feature
interactions. It is a complex adaptation of the gated feed-forward idea,
not an implementation of SwiGLU or evidence of the same performance gains.
[GLU Variants Improve Transformer](https://arxiv.org/abs/2002.05202)

The slow 96-cell recurrent branch starts with logarithmically spaced retention
times from 4 to 48 decisions, approximately 0.4 to 4.8 seconds at the nominal
decision cadence. Its learned forget gates and variance-scaled writes retain
the Duel equations. The range keeps initial forget logits within the existing
checkpoint weight limit. This is an initialization prior; the six-step burn-in and
ten-step training suffix are unchanged and do not establish long-horizon
learning. Phase-aware attention, timing inputs, complex steering, bounded complex
activations, and the 192/96/96 recurrent blocks carry over from Duel.

GPU replay differentiates both gated projections through observation encoding
and recurrent state, and keeps their shared/class partitions in the resident
Grokfast average. Grokfast remains decay 0.98, gain 2, with the shared family's
0.35 learning-rate scale. Inference traces show each channel after gating.
The final partial tile is supported without rounding the parameter count.

This is an architecture experiment, not a trained replacement or a demonstrated
combat improvement. Compare against Duel with matched seeds, environments and
training budgets, then evaluate Frozen on held-out seeds. It needs more GPU
memory and computation. The compact checkpoint payload is about 139.7 MiB,
while live banks, targets, optimizer state and scratch use substantially more.

### Grokfast trial

Use `--ai-test-optimizer baseline`, `higher-rate`, or `grokfast` in a bounded
AI Test Cell run. All three apply each replay update synchronously,
at the regular simulation tick cadence. `baseline` uses the standard gradient
and step size. `higher-rate` triples the step size as a control for amplification.
`grokfast` adds twice the exponential moving average of the mean replay
gradient to the current gradient before gradient clipping. The average uses a
decay of 0.98 and starts from the first batch for each class. Checkpoints retain
the class weights. The moving averages start fresh each launch.

Each optimizer has its own default checkpoint under
`combat-ai/test-cell/<optimizer>/` within the selected model's checkpoint
directory. With `--ai-test-model`, all three optimizers also work on the larger
models. Use `--ai-test-fresh` in a fresh profile to compare from random weights.
Keep classes, lanes, seed and training
duration matched. Evaluate with `--combat-ai frozen` and a new drill seed.
`ai-test-cell.json` includes the optimizer, applied update counts, elapsed time,
and per-lane outcomes. Use the Frozen `rounds_with_hit` and `rounds` counts to
compare the policies across training budgets.

In Watch Battle, select an AI and press **Debug** in **Bot decisions** to draw
targeting diagnostics. Selection alone draws nothing, and changing selection
resets the toggle. Stable S01-S25 labels identify retained slots. Relationship
colors follow current diplomacy and gold accents show current focus. Foot rings
follow actual physical actors, including retained actors the AI currently cannot
see. Smaller **last seen** markers show stale observations; a removed actor has
only its retained marker. The wireframe shows the last executed sweep at its
recorded origin and heading, with independent near/far arcs and normal-height
bounds. The panel reports scan/sample ages, visibility at the latest observation,
occupancy, known dead contacts, and admission/defer counts. Saved model Inputs,
Target choices and search/release outputs are available in the same inspector.

The same Debug view draws the most recent native Route reply as an orange curve
through its retained solver vertices and supported surface trace. The resolved
endpoint is a large diamond; a different requested endpoint is labeled
separately. Fixed screen-size P1-P5 dots identify the actual logarithmic reply
samples around 2, 4, 8, 16 and 32 metres, with separate turn and floor-change
markers. Pending or stale geometry replies retain their endpoint/status without
inventing a current connecting path. These diagnostics are separate from the
actor's movement route and the saved model input snapshot.

The latest applied buff/debuff inspection uses a magenta outer ring with four
notches. It surrounds the ordinary relationship/focus rings so both requests
remain visible on the same unit. Its age and reply availability describe the
recorded Effects request; the UI does not make another inspection or visibility
query. The native route trace is bounded and cached in presentation while Debug
is enabled, and none of these diagnostics changes policy observations or replay
outcomes.

## Water and breath input (v19)

Models receive one polar water/breath value: magnitude .5 dry, 1 wet/surface,
and 1.5 with the mouth submerged; phase is remaining breath fraction times pi/2.
The full-complex families use one complex encoder column. Real models store
its two components. Older checkpoints migrate with this column's weights set
to zero, preserving their learned policy. [Water mechanics and timing](SWIMMING.md)
documents the implementation and source research.

## Staged activation laboratory: fixed output rows

`typed-growth-job-v4` training jobs may declare
`training_options: {"look_loss_weight": 1, "frozen_real_head_rows": [0, 1]}`.
Rows0/1 are LOOK, rows2/3 body movement, rows4..24 semantic requests and row25
the critic. The array must contain unique integer row indices. This option is
restricted to the staged laboratory GPU factory and is fixed for its lifetime;
ordinary production and legacy reduced factories reject it.

Each selected row retains its complete complex coefficients, bias words,
Adam first/second moments and Grokfast average. Centered-bias compensation also
honors the mask. Loss and backward gradients through the row remain active,
so earlier trainable layers can still learn. Shared head-matrix clocks and
feature means retain their existing semantics; no per-row clocks or dynamic
unfreezing are provided. A separate CPU readout fit is rejected if its selected
action rows overlap frozen rows. An empty fit selection means all action rows.

The native result binds the actual mask into `real_head_row_freeze` and the
training objective, and records each phase's selected-row weight/moment/average
hashes before and after. A nonzero-mask final checkpoint records the objective
in provenance. This is an optimizer constraint, not a graph change: trainable
Dense4 inputs can still change a frozen LOOK row's function. Always measure
native aiming retention and a zero-update activation-intervention baseline.

Default0 emits the original shader text. The v10 numeric, legacy, codec and
native Teacher qualification passed, including actual GPU gradient passage,
unchanged frozen row state, active other rows and matrix-phase transitions.
Only the LOOK mask on the first growth graph is the initial scientific use;
numeric qualification alone does not establish an activation optimum or learned
policy competence.

