# Neural training diagnosis and evidence rules

This is the agent entry point for diagnosing combat-network training failures.
Read it with [COMBAT_AI.md](COMBAT_AI.md) and [ARCHITECTURE.md](ARCHITECTURE.md)
before changing activations, clocks, observation routing, losses or optimizers.
The incidents below were investigated on 2026-11-20/21. They establish specific
causes and useful controls; they do not establish universal combat competency.

The current owner-authorized goal covers six roles: Swordsman, Archer, Cleric,
Arcanist, Oathkeeper and Infiltrator. On2026-11-21 the owner excluded Catapult
from further neural experiments and success criteria. Its earlier evidence
and checkpoints remain historical; this exclusion does not renumber class IDs.
Siege-specific lessons below document past findings rather than queued work.

## External Field experiments

See [Field policy](FIELD_POLICY.md) for the separate frozen CPU path, training
procedure and interpretation of diagnostic results. The baseline studies
below use their own weight formats and observation encoders. Keep those
studies separate when comparing results.

## Typed input and output audit

On 2026-12-16 the live policy and replay encoders were checked against
62,720 TRAIN records from 40 saved files across the six roles. The
[local report](../out/typed-io-audit-20261216/REPORT.md) includes file hashes,
role and action coverage, repeatable checks and matched physical trials.
Counts describe these files. They include repeated scenarios and seeds.

Of those rows, 352 reported motion before the first valid command and 589
offered Secondary during an unavailable Rune hold. The current encoder
corrects these facts when reading the old records. We kept the recordings,
weights and layout unchanged. For comparisons, rebuild both arms with the
same encoder and masks. Keep older pinned binaries paired with their original
receipts. Re-encoding a file can change recurrent trajectories even if its
bytes and the checkpoint hash are the same.

1. Start with `typed_policy`, `typed_embodiment`, `typed_paired_replay`,
   `typed_clocked_gpu` and `combat_debug`. Check all 13,590 feature positions,
   role and bank identity, the 25 actor and 39 scene slots, both pointers
   including None, and all 21 request masks. Reject broken rows before they
   become replay targets. The inspector's Typed inputs and Controls tabs
   should describe the same submitted decision.
2. Compare the output at decision *t* to the previous-command fields on the
   next observation. Check commands, admitted actions and physical results
   separately. A held Use request may produce a single receipt. For corrective
   records compare to the declared controller, which can deliberately differ
   from the expert label. All 240 observed Archer look overrides matched
   the saved pulse schedules.
3. Count offered and positive decisions per action, both steering signs and
   active goal opportunities. Only nine request channels had any positive
   examples in this snapshot. An easy phase or magnitude probe establishes
   learnability on that pair of inputs only. Repeat the physical test with
   the same seeds, native motion, model bank and uninterrupted recurrent state.
4. Keep the raw navigation diagnostic outside TRAIN. Its teacher reversed
   sideways steering over 200 times per case on the tested layout. A missing
   defense event can also follow a successful early interruption. Check the
   assault and interruption timeline before interpreting that metric.

## What the failed Archer actually demonstrated

The decisive reduced-Archer failure was in its output mapping. Its existing
recurrent features could support successful aiming and firing. GPU training
had not produced a useful mapping from those features to the four relevant
outputs. Fitting only those output heads rescued the same banks.

| Controlled property | Retained value |
| --- | --- |
| Independent initialization lineages | 486031 and 586031 |
| Training data in both conditions | The same four balanced episodes, 320 decisions |
| Changed coefficients | 3,076 FP32 values: 769 each for yaw, pitch, Primary and Release |
| Other coefficients | All 24,750,436 bitwise identical |
| Activation mixture | All five Dense activation types retained |
| Lab timing | One recurrent update per 0.1 simulated seconds |
| Normal native starts | Each bank changed from 0/32 to 32/32 hit rounds |
| Broad native starts | Each bank changed from 0/32 to 32/32 hit rounds |
| Evaluation assistance/updates | No teacher actions and zero native training updates |

The aggregate is 0/128 before and 128/128 after. These are paired
model/pose-condition trials, **not 128 distinct world seeds**: both lineages
used the same 32 seeds under normal and broad pose protocols. A successful
round means at least one physical hit, not perfect shot accuracy.

The graph, input mask, critic, movement, pointers, other requests and backbone
were unchanged. Measured phase probes were also unchanged. This rules out
insufficient existing features as the cause of these particular failures.
It does not prove that every phase-sensitive task is solved.

**The exact reason the GPU optimizer failed to reach a successful output
mapping remains unresolved.** Numerical gradient checks passed. Do not describe
this incident as a proven broken gradient, incompatible activations, inherently
untrainable LSTM, or proved loss of phase information. The successful CPU fit
also used standardized features and explicit L2 regularization; its success
alone does not identify a specific bug in the original optimizer or objective.

Evidence under the repository root:

- [Reduced controlled report](../out/archer-input-lab-20261120/study/RESULT.md)
- [Independent small-fit causal audit](../out/archer-input-lab-20261120/study/readout-small-causal-checks.json)
- [Executable identity](../out/archer-input-lab-20261120/study/readout-evaluation-build-identity.json)
- [Retained rerun commands](../out/archer-input-lab-20261120/study/RERUN.ps1)
- [Current generic fitter reproduces the original bytes](../out/archer-moving-lab-20261121/default-fit-regression-receipt.json)

The current default-fit regression reproduces FNV-1a64 `ac1c2c09aafdb0ff` from
the retained four-episode data. Its receipt identifies the exact bank and run.

## A separate problem: actor slots change their meaning

The original single-enemy data had the enemy in object slot0. In the contact
scenario an ally occupied slot0, the primary enemy slot1 and another enemy
slot2. **Self is not object slot0**; self has its own observation block.
The simulation's retained slot identities are valid. A flattened Dense input
does not automatically learn equivalent behavior under actor permutations.

Frozen reduced banks reached 63/64 hit rounds against genuinely moving targets
without extra contacts, but 0/64 with extra contacts and a physically stationary
primary target. Motion alone therefore does not explain that failure.

An isolated full-network intervention used the model's own target choice,
placed that actor in a temporary control-input slot0, and retained original-slot
output pointers. On matched fresh seeds, unchanged single banks improved from
5/64 to 21/64 hit rounds. After separately training canonical-input controls,
a frozen learned selector plus a full control network reached 25/64 versus
0/64 with the same banks and uncanonicalized control inputs. This latter
prototype contains **two** full banks, 62,697,684 real coefficients total.
These results support routing as part of the problem; neither result proves
that routing is the only cause or that the resulting Archer is reliable.
The control pass omits other actors; the selector still observes the original
contacts. This ablation is not a qualified general-purpose team-combat policy.
Offline validation in a native routing run uses the original teacher packet,
whereas a canonical training run projects teacher focus. Do not compare those
steering losses as if they measured the same input execution. Native episode
steering observers and committed outcomes describe the executed policy.

When a control network is conditioned on its selected actor, supervision must
describe that same actor. A nearest-target teacher can switch to another legal
enemy. The experimental collector accepts `--behavior-selector-weights` with a
canonical-trained full Archer body and contact input view. Both frozen networks
execute; the teacher supplies labels for the model-selected actor only. Raw
recorded observations remain original, and training projects the recorded
selection. Separate selector/body memory is retained and reset per episode.
Label target traces, training/held-out request coverage and executed-output
signatures support comparison with ordinary assistance-free native evaluation.
Do not claim this supervision change improves performance before its matched
tests pass. If learner states contain no positive firing labels, that dataset
alone cannot identify the positive firing boundary; retain successful examples
and report the missing contrast.

The selected-target learner-state test is retained in
[conditional-data-stage-progress.json](../out/archer-moving-lab-20261121/conditional-data-stage-progress.json).
Adding these trajectories and refitting the four frozen control heads changed
39/64 paired native hit rounds to 33/64: one initialization improved from
20/32 to 23/32 and the other regressed from 19/32 to 10/32. This intervention
did not establish a general fix. The four learner-state pools contained no
positive Release training labels. Complete executed-output traces matched
320 decisions from native reference worlds; label queries did not execute
teacher controls.

A separate frozen ablation removed only the selector's current-focus marker.
Both conditions reached 39/64 hit rounds; hits changed from 66 to 64. It does
not support this marker as the cause of the observed poor target choices.
See [selector-marker-proof.json](../out/archer-moving-lab-20261121/selector-marker-proof.json).

The opt-in lab flag `--fit-static-focus-query` tests a simpler learned focus
head while preserving the complete control network. It fits a shared linear
candidate classifier on teacher-selected training labels, excluding identity
and current-selection markers. It stores the learned scorer as constant
complex query biases and zeros only that query's incoming weights. The goal
query, real action heads and backbone stay unchanged. This is an explicit
target-head architecture intervention; the nominal full-bank size does not
mean every retained coefficient contributes to its focus choice.

Training-only standardization is folded into the query. A discarded common
intercept does not affect argmax; a recorded positive scaling admits the final
query under the existing coefficient bounds while preserving its ranking.
The scaling changes sampling probabilities, so this experiment qualifies only
the deterministic Frozen argmax path. Verify FP32 score reconstruction and
fresh native outcomes; high held-out teacher focus accuracy alone is insufficient.
Model-conditioned target labels are rejected for this fit because they would
teach the selector to reproduce its own existing choices.

This focus-head intervention improved both full Archer initialization lineages
with every control-network coefficient unchanged. The paired screening result
was 39/64 to 59/64 hit rounds and 66/658 to 147/676 projectile hits/resolutions.
On untouched seeds it repeated at 38/64 to 58/64 normal hit rounds and 40/64 to
52/64 broad hit rounds. Normal fresh precision changed from 55/645 to 130/666;
broad fresh precision changed from 54/617 to 107/643. The old selector chose
the farther enemy throughout the screening trajectories; the learned shared
scorer chose the nearer one. This establishes target-head behavior as a
contributing cause under these conditions, not complete combat reliability or
the reason the earlier optimizer failed.

Receipts: [screening comparison](../out/archer-moving-lab-20261121/static-focus-proof.json),
[untouched-seed confirmation](../out/archer-moving-lab-20261121/static-confirm-proof.json)
and [independent parameter-block audit](../out/archer-moving-lab-20261121/static-focus-byte-audit.json).
Only the focus-query block changed; 19 real query biases were nonzero after
fitting. The full control body still has 31,348,842 real coefficients per role.
The retained selector bank has the same nominal size, but its focus choice no
longer uses the deep feature path. Its separate goal query was preserved.

## Classification loss precision

The regression cases follow [A Fix for Softmax and Cross-Entropy](https://jonbarron.info/softmaxfix/).
Run CTest `typed_policy` and `policy_loss_gpu` after changing the loss
functions. The latter reads the real DirectCompute `ActorCritic` gradients
before an optimizer step, isolating one loss at a time. With scores
`[9, -9, -9]` and label 0, expect a loss around `3.046e-8` and gradients
`[-3.046e-8, 1.523e-8, 1.523e-8]`. Use a relative error check here.
A small absolute tolerance can accept the exact zero this test guards against.
Masked classes get exactly zero. Only one eligible class gives zero loss.
For a soft teacher, equality and a common shift must give zero gradients,
while small differences must retain their signs.

The December 16 Archer check replayed 9,920 training observations across
52 complete episodes at each of updates 0, 256 and 512. The previous
shader lost 0, 174 and 88 nonzero request gradients respectively, all
on Primary or Release. The revised shader lost zero in each snapshot.
Neither version showed target-gradient collapse on the recorded focus or
active goal choices. These are fixed-weight evaluations on the same rows.
They do not reconstruct intermediate updates or establish a cause of lost
aim. Keep the [before](../out/softmax-review-20261216/snapshots.json) and
[after](../out/softmax-review-20261216/snapshots-stable.json) receipts together.

## Output conditioning, decision costs and coefficient bounds

The default request loss weights positive labels1 and negative labels0.125.
That is a decision-cost choice, not an arithmetic error. The lab's explicit
`--readout-negative-weight` comparison can change this for frozen head fitting;
ordinary game training retains its default. `--fit-bow-readouts` fits only the
Archer Primary/Release rows and leaves steering and all other bank words intact.

Keep regularization matched when comparing error costs. The training-only
bound-admission pilot found that one equal-error head needed L2=0.81. Both
cost arms were therefore repeated at that common penalty. The equal-error
models fired no shots (0/64 hit rounds); the original-cost controls reached
32/64 at that same penalty. This does not establish equal-error weights as a
repair. See [matched comparison](../out/archer-moving-lab-20261121/bow-cost-proof.json)
and [training-only shared penalty](../out/archer-moving-lab-20261121/bow-cost-shared-penalty.json).
Direct whole-file comparisons reproduced both previous default-fit banks;
[independent byte checks](../out/archer-moving-lab-20261121/head-refinement-byte-audit.json)
also verify all words outside the selected real heads in ten refinements.

The separate `--fit-standardized-readouts` experiment retains an explicit fixed
normalization layer at the output. It stores its learned FP32 heads and
training-only FP32 means/scales in the JSON receipt, leaving the underlying
GPU bank unchanged. It rejects raw-bank saving and raw-bound penalty adaptation
for this variant. Native use requires `--native-standardized-readouts FILE`
with the exact source-bank hash, graph, role and input view. The GPU evaluates
the backbone; CPU double accumulation evaluates the replacement real heads
over captured outgoing GPU features. This is an explicit architecture and
execution change, not the original all-GPU bank or a silent coefficient-bound
relaxation. Stored learned coefficients still obey the existing bound8.

For two bow heads the extra mapping has1,538 learned real coefficients and
1,536 fixed normalization constants. Original raw bow rows remain present but
their outputs are replaced. The critic, pointers, memory and clocks are never
replaced by this helper. Report these counts and CPU execution explicitly.
Raw validation without the sidecar is not validation of the normalized model.

Validate a same-function coordinate control first: express the existing raw
heads in the new coordinates and compare actual native firing decisions,
steering, recurrence and physics. Also compare the ordinary default native
trace with the prior executable. New fits must use training-only statistics and
report FP32 reconstruction error, unchanged bank identity and fresh outcomes.
If normalization helps, distinguish a more useful bounded function class from
a proof of an optimizer bug. Algebraically equivalent unbounded affine maps
need not have equivalent feasible coefficients under a per-word bound.

The first normalized bow-head study retained the exact underlying banks and
passed both execution controls across two initialization lineages and32 worlds.
Ordinary default native output signatures were byte-exact against the prior
run. Converting the old heads into standardized coordinates produced identical
native physics; maximum logit differences were1.44e-6 and1.20e-6. The fitted
original-cost normalized heads improved screening hit rounds57/64 to62/64,
but precision stayed near25%. Equal-error normalized heads again fired no
shots. See [controlled study](../out/archer-moving-lab-20261121/standardized-head-proof.json).

Untouched-seed confirmation was mixed: normal hit rounds58/64 to61/64 and
broad54/64 to54/64. Normal projectile precision changed141/525 to150/625;
broad changed109/509 to126/535. Therefore this is not a consistent accuracy
repair. Do not install it as the selected policy on the strength of its
screening round count. The
[confirmation receipt](../out/archer-moving-lab-20261121/standardized-confirm-proof.json)
records each initialization separately. These are32 unique world seeds reused
under paired model/pose conditions, not128 independent world samples.

Early normalized native receipts report raw-bank counts in their legacy
`total_real_parameters` field and list extra readout parameters separately.
Add the explicit extra1,538 learned bow coefficients when interpreting those
receipts. The current writer includes them in the total and also identifies
the underlying raw-bank count. Fixed normalization constants remain separate.

See [paired initial-state audit](../out/archer-moving-lab-20261121/focus-paired-audit.json),
[single-bank trials](../out/archer-moving-lab-20261121/focus-stage-progress.json)
and [separate-selector trials](../out/archer-moving-lab-20261121/conditional-stage-progress.json).

For routing experiments:

The earlier direct-LSTM Archer was also tested with the same learned shared
scorer. Its old steering/firing coefficients were retained; input expansion
neutralized the added102 body columns. On paired contact worlds, unchanged
banks reached0/64 normal hit rounds without routing and59/64 with canonical
routing. Broad routed starts reached61/64. Precision was198/646 normal and
191/567 broad. This is another controlled routing result, not proof that depth
causes the full model's remaining failure: the training histories differ.
See [reduced routing proof](../out/archer-moving-lab-20261121/reduced-focus-proof.json).

A canonical-trained body can use its own learned actor query only when the
native route is explicitly canonical and every incoming coefficient of the
focus query is verified zero. The query still scores original actor keys;
its learned biases provide the shared scorer. This makes selection independent
of the discarded first pass's recurrent features. Only the control pass advances
memory. Otherwise canonical-trained controls require a separate selector.
The current warm-start guard checks actual coefficients, not just metadata.
Do not treat a zero-query-input check as a target-quality qualification.

For model-trajectory collection, the tool-only
`--behavior-focus-canonical true` mode accepts a canonical-trained full/direct
Archer contact-view bank with explicit normal starts and no separate selector.
It checks every real and imaginary incoming focus-query coefficient, including
the None row, for exact zero. Selection runs on the original observation;
controls run on the model-selected canonical observation; original pointer
scores are restored and only control-pass memory advances. Teacher actions
remain labels only. Match complete executed-output signatures against native
Frozen evaluation on the same held-out worlds before training on that data.
The separate learned-selector collector remains available with its original
guards. Do not relax topology, input-view, source-hash or route checks to admit
a dataset. Labels from an executing reduced model without its canonical route
would describe different trajectories and cannot stand in for this experiment.

Contact-only canonical head fitting improved this reduced body's normal screen
59/64 to63/64 but regressed broad starts61/64 to49/64. A later mix retained
the original balanced data and added corrective teacher trajectories: normal
reached64/64 and broad61/64, with242/636 and209/559 projectile hits/resolutions.
This is a measured joint training-mix improvement, not an isolated causal test
of any one added pool. It used48 distinct training seeds across12 datasets.
The32 native screening seeds were reused across model/pose conditions.
Untouched confirmation seeds11414101 onward then gave63/64 normal and62/64
broad hit rounds, compared with61/64 in each paired old-head control. Normal
resolved-shot precision rose209/656 to267/645 (31.9% to41.4%); broad precision
rose173/565 to210/565 (30.6% to37.2%). These are32 unique world seeds reused
across two lineages, two pose conditions and paired mappings, not256 independent
worlds. This confirms a useful improvement, with remaining misses and a large
precision gap; it does not yet qualify the queued activation sweep.
See [mixed-data proof](../out/nn-output-head-evidence-20261121/reduced-mixed-proof.json)
and [fresh paired confirmation](../out/nn-output-head-evidence-20261121/reduced-fresh-proof.json),
plus the [independent reduced-head audit](../out/nn-output-head-evidence-20261121/reduced-head-byte-audit.json).

Saved confirmation traces show that both the control and mixed learned scorer
matched the demonstrator's focus on every visible decision. The mixed mapping
reduced pitch-rate error at eligible positive Release requests from roughly
0.19–0.20 to0.12–0.14 rad/s, while substantial errors remained. This descriptive
evidence motivates checking steering and firing timing; it is not a causal
separation of those failures. A positive eligible Release logit is a request,
not proof of a launch or its later hit. The observer's alignment threshold
measures demonstrator look rates, not projectile interception error.
See the [saved-trace analysis](../out/nn-output-head-evidence-20261121/reduced-fresh-stage-steering-analysis.json).

A later controlled continuation trained the reduced Dense/LSTM core for192
aim-only GPU updates per lineage on the same48 teacher episodes, then refit the
same four heads. The selector/query coefficients remained exact; the new core
learned selected-actor velocity and current-focus input weights. On fresh paired
seeds12414101 onward, normal hit rounds stayed64/64 while resolved-shot precision
rose233/640 to367/623 (36.4% to58.9%). Broad hit rounds stayed62/64 while precision
rose215/572 to305/516 (37.6% to59.1%). The intervention combines continued core
training and newly available cues; it does not isolate velocity as the sole cause.
See [motion refinement proof](../out/nn-output-head-evidence-20261121/motion-refinement-proof.json),
[independent core/query byte audit](../out/nn-output-head-evidence-20261121/motion-training-byte-audit.json),
and [executed steering traces](../out/nn-output-head-evidence-20261121/reduced-velocity-native-stage-steering-analysis.json).
The old output mappings temporarily worsened after core training; the refit was
necessary before judging native behavior. Exact request/movement coefficients
during core training do not mean their outputs stay exact when their input
features change. The constant query's state-independent scores do retain their
function on the same original observation.

The reduced same-bank collector then reproduced320/320 held-out complete output
signatures and physical counters per lineage, with unchanged banks and zero
executed teacher actions. Its two new training pools contained two and one
positive Release labels respectively; keep that sparse coverage visible. This
qualifies collection fidelity, not the benefit of adding its labels. The following
four-arm data/core comparison is a separate experiment. See
[collector replay proof](../out/nn-output-head-evidence-20261121/reduced-learner-route-proof.json).

Pure query fitting or frozen copying must retain a previously canonical-trained
body's route declaration. The writer now inherits that declaration when no
control training occurs and records `current_pass_canonical_target_inputs`
separately. Bow-only refitting cannot silently change the unchanged steering
heads' input route. Both inheritance and wrong-route rejection were checked
without executing native worlds; see
[route provenance proof](../out/nn-output-head-evidence-20261121/route-provenance-proof.json).

1. Trace original slot, stable identity, relation, eligibility and selected
   pointer together. Inspect both raw object values and typed object facts.
2. Keep ordinary retained-slot semantics intact. A temporary permutation must
   move both fact arrays consistently and preserve/remap native output indices.
3. Obtain autonomous target selection from the model. Teacher selection may
   project training examples, but it must not choose evaluation actions.
4. Treat a separate selector as a separate network: record its parameters,
   checkpoint identity and own recurrent state. Reset both states per episode.
5. Include a matched repeated-inference control. With an unchanged packet and
   incoming memory, repeated heads, requests, pointers and memory must agree
   exactly. Do not advance the discarded control peek's memory.
6. A changed input or execution route is an architecture intervention even when
   every coefficient is unchanged. Label its result accordingly.

## A third problem: a scenario can fail to test what its name promises

### Scheduled movement was not actual movement

The moving-target fixture initially set tactical patrol intentions on actors
owned by the scripted controller. That controller cleared those intentions,
so metadata described moving targets while physical target speed was zero.
The fixture now uses the admitted explicit move command when the actor is
externally controlled, while preserving the legacy controller path.

Measure actual displacement with the authoritative world metric, sampled
velocity, moving ticks and peak speed. For the isolated tracking harness,
the evaluator rejects tracking episodes with less than 0.5 metres of target
travel. A stationary-target intervention also verifies that actual travel
stays below its tolerance. A scheduled speed or route is insufficient evidence.
Setting base speed to zero was an invalid stationary intervention because the
drill's route schedule set it again. The validated experiment uses a public
zero-multiplier movement modifier and measures the result.

### Setup time and evaluation time are different

The historical broad-pose native screen uses18 ticks of public player control
inside the fixed240-tick drill round. It therefore evaluates222 ticks (74
decisions), while normal starts evaluate240 ticks (80 decisions). Paired banks
within each pose condition have the same horizon, so those before/after effects
remain matched. Report the actual horizon when comparing rates or pose difficulty;
do not describe both as eight seconds of policy control. Crossing tick240 starts
a new round and replaces lane actors, so simply extending the evaluator to258
would invalidate same-actor and score assumptions. A future equal-duration
protocol needs an explicit fixture contract and fresh identity/outcome checks.

### An action can disappear before the network sees it

The initial opt-in Catapult fixture produced no damage even under teacher
control. Inspection found no eligible Bombard labels: the basic humanoid
lesson's action whitelist removed Bombard after native body admission had
offered it. A network cannot learn a useful eligible action from that dataset.
The experimental siege path explicitly retains the native-admitted Bombard
bit. Its teacher uses siege launch height, arc and load/release semantics.
Ordinary Test Cell admission remains unchanged.

Siege must pass a teacher-controlled **physical damage** check before a neural
training run is admitted. The humanoid projectile hit counters exclude siege;
use committed trainee-origin hostile health damage for this experiment.
Keep the authored minimum range, spawn distances, actual shots and damage
receipts. A teacher-controlled pass qualifies the fixture, not a neural policy.
The first failed fixture is retained under
`out/archer-moving-lab-20261121/siege-runtime`, with
`siege-teacher-qualification.json`; later attempts have distinct names.
The corrected v2 teacher produced physical damage in 8/8 rounds (868 health)
in `siege-v2-teacher-qualification.json`. Initial siege training preflight
requires eligible positive Bombard/Release labels and physical damage in every
primary source teacher episode, so the original failed dataset cannot be silently
reused for training. Neural Catapult performance is qualified separately.
The negative preflight check and exact rejection are retained in
[siege-rejection-receipt.json](../out/archer-moving-lab-20261121/siege-rejection-receipt.json).
Auxiliary corrective trajectories may deliberately include unsuccessful states;
they do not replace the qualified primary fixture. The collector's opt-in
`--experimental-corrective-controls true` extends physical look pulses beyond
Archer, requires normal starts and explicit perturbation, and excludes frozen
behavior banks. Teacher labels stay unchanged; only admitted physical controls
perturb the trajectory. Check actual pulse counts and label coverage per role.

For every role, log offered-request counts, positive/negative labels and
native accepted requests. Check those before blaming activations or adding
training time. Zero opportunities mean unmeasured skill. An unoffered action
must not be reported as a learned-policy failure or success.

## Expert imitation is not the same objective as combat effectiveness

The tool-only `--native-head-diagnostic aim|requests|both` explicitly replaces
selected output families while preserving neural weights, recurrent evaluations
and learned target selection. It requires a frozen canonical Archer bank and
a verified constant same-bank query. The default path reproduced320 complete
decisions and physical counters exactly; invalid modes and missing canonical
routes were rejected before creating output or running a world. See
[default parity](../out/nn-output-head-evidence-20261121/head-diagnostic-default-parity-proof.json)
and [negative controls](../out/nn-output-head-evidence-20261121/head-diagnostic-rejection-proof.json).
Assisted modes set `teacher_enabled=true` and `competency_qualification=false`.
The observer's model error is measured before the intervention; executed rates
and the original neural predictions are recorded separately in decision traces.

The completed2026-11-21 factorial screen used32 fresh world seeds reused across
two lineages, two poses and four output interventions:
on matched32 seeds across two lineages, the unaided model dealt about155 hostile
health damage per round. Expert aim plus requests dealt about98, despite much
higher shot precision. Replacing requests alone gave about84. These finite,
eight-second non-return-fire trials do not establish long-engagement superiority,
but they reject the assumption that closer expert firing imitation necessarily
improves native damage. The demonstration policy's0.035-radian alignment gate
precedes both preparatory Primary and committed Release. Saved traces show the
neural policy often begins drawing before that gate is met. Keep damage, shot
frequency, first-hit latency, stamina/resource use and collateral outcomes beside
precision. Do not promote an assisted arm, use teacher imitation as an optimality
ceiling, or silently alter the game's default demonstration policy.

Broad starts showed the same tradeoff: unaided damage was125.3 per round at
62.5% resolved-shot precision; replacing requests yielded73.0 at94.0%, and
replacing both aim and requests yielded79.7 at91.9%. The normal unaided arm hit
64/64 model-condition rounds, as did the broad arm. Assisted outcomes remain
excluded from competency qualification. These are closed-loop interventions;
they do not separately isolate the alignment gate from charge/release rules.
See the complete [factorial results](../out/nn-output-head-evidence-20261121/HEAD_DIAGNOSTIC_RESULTS.md).

## Target-reference agreement does not establish directional weapon control

A three-role query-only experiment changed only the full bank's focus-query
block; independent hashes verified every body, action/value head, goal pointer
and clock word unchanged. On32 fresh seeds, Arcanist, Oathkeeper and Infiltrator
each matched the reference target in2560/2560 decisions per scenario with the
new scorer. Contact hit rounds nevertheless changed6/32 to5/32,13/32 to13/32,
and4/32 to4/32 respectively. Foundation hit rounds changed11/32 to10/32,
32/32 to32/32 and32/32 to32/32. Do not promote this as a combat improvement.
The selected Infiltrator already had complete reference agreement and serves
as a selection-correct negative control. See the [query-only proof](../out/nn-output-head-evidence-20261121/role-selection-proof.json).

This is consistent with the native command contract in
`World::apply_autonomous_action`: Primary/Quick/Heal/Bombard/Thrust invoke the
directional attack path without supplying the focus actor; explicit extra
ability casts can use `focus_id`. A pointer's None choice therefore does not
automatically mean that a directional weapon cannot hit. Learned aim, action
timing and physical hit admission still decide the outcome. Do not wire the
pointer into automatic aiming to improve a diagnostic score.

Selected-actor input routing is a separate architectural intervention: it lets
the control network condition on the model-selected actor while native aiming
remains entirely neural. Compare original inputs, selected-actor inputs with
the same weights, and selected-actor inputs with independently refit heads.
Use repeated original-route fits as a regression control and verify a fresh
native confirmation after selecting a candidate.

## Growing a successful prefix does not preserve the control function

The2026-11-21 growth control copied all24,417,792 real words of the reduced
first Dense/LSTM prefix and the complete157,850-word learned focus query into
the full graph exactly. The two added LSTMs and intervening Dense layers kept
fresh frozen initialization. Fitting four output heads on the same48 training
episodes did not make this a trained deep model. On32 new world seeds reused
across two lineages, the reduced control hit64/64 normal and64/64 broad rounds;
the raw full readout hit11/64 and0/64. A normalized readout reached53/64 and
13/64, still well below the reduced control. The normalized alternative also
changes regularization and adds3076 learned coefficients and1536 fixed feature
constants with explicit CPU head execution; it is not a pure conditioning test.

The prefix/query byte proof excludes accidental transfer changes, but it does
not show that fresh later stages transmit the useful representation. Compare
all-stage training against both frozen-growth and reduced controls on fresh
matched worlds. Inspect recurrent responses before attributing a depth effect
to an activation type or a particular gate. The controlled all-stage comparison
trains all seven core matrices while keeping the query, request/value heads and
fixed timing unchanged during GPU updates, then refits the four control heads.
Require native confirmation and retain the reduced reference before promoting
a larger bank.
See [growth proof](../out/nn-output-head-evidence-20261121/full-growth-proof.json)
and [transfer byte proof](../out/nn-output-head-evidence-20261121/full-growth-prefix-query-proof.json).

Both all-stage lineages subsequently saved192 accepted aim updates. Fresh
matched confirmation found64/64 normal and62/64 broad hit rounds with raw
heads, versus11/64 and0/64 for frozen-growth raw heads. The normalized trained
heads reached63/64 in each pose, with better precision/damage than raw full
heads; the reduced control still reached64/64 in each pose and dealt more
damage. Thus all-stage learning was useful, while full-model superiority remains
unproved. See the complete [full-network comparison](../out/nn-output-head-evidence-20261121/FULL_NETWORK_RESULTS.md).

An independent streaming coefficient audit found relative L2 updates of roughly
0.50-0.65 in the recurrent matrices; this is not a case where later matrices
never change. The median training-feature standard deviation at the final
readout increased from about0.0006 to0.0024-0.0026, versus0.0088-0.0097 in the
reduced control. These are the same training corpus and canonical input route,
but different feature coordinates. They identify a scale difference, not proof
of lost information or the cause of native failure. Very few first-Dense words
change because its masked/canonical inputs leave most columns inactive; that
fraction is not a failure score. See the [matrix/gate-bias audit](../out/nn-output-head-evidence-20261121/full-training-matrix-update-audit.json).

The tool-only `--step-response-probe` replays a fixed selected-actor context
through two recurrent branches with identical64-decision histories, then steps
only own pitch by0.2 radians in one branch. It carries every returned memory
component independently, checks finite outputs and exact pre-step agreement,
and records all stages' hidden/cell response norms and state signatures for128
decisions. A known CPU recurrence checks stage offsets, timing, state carry,
nonfinite rejection and divergent-history rejection in
[the probe qualification](../out/nn-output-head-evidence-20261121/step-probe-qualification.xml).
The finite last sample is not an asserted steady state; half-last-sample
crossings need not describe a monotone response. This counterfactual probe has
no physical World and cannot establish combat competence, causal responsibility
for a failure, or an activation ranking by itself.
The saved-bank probe verified all retained first-stage hidden/cell signatures
exactly across reduced and frozen-growth graphs. On this one background, the
last-stage half-last-sample response offset was11-12 decisions before training
and4-5 afterward. See the [response proof](../out/nn-output-head-evidence-20261121/step-response-proof.json).
Update cadence remains fixed at0.1 seconds. Learned input/forget/output gates
can still change information integration within that cadence; response speed
and the update clock are different quantities.

Native `sum_first_hit_ticks` and `sum_first_heal_ticks` start at the drill
round's spawn clock, not at the first model-controlled decision. Broad pose
preparation takes18 ticks before control starts, so its historical mean first
hit includes0.6 seconds of preparation. Derive control-relative latency per
hit episode by subtracting `pose_preparation.ticks` before dividing by30; never
subtract preparation for missed rounds as if they had an observed first hit.
Keep the raw clock and elapsed evaluation ticks in receipts. Normal and broad
damage windows remain8.0 and7.4 seconds; paired within-pose comparisons are
unchanged. This distinction prevents a preparation-time artifact from being
reported as neural response delay.

## Resource failures are not policy failures

Four reduced contact-head native validations raised `std::bad_alloc` before
their first episode while system commit was near60GB of66GB. The preceding
CPU fits completed and their checkpoint banks were saved. These failed runs
have no combat score; they must not be recorded as0/32 policy performance.
The original logs and failed progress entries remain intact.

The reduced lab previously allocated GPU training buffers even with zero GPU
updates. It now requests training resources only when updates are planned.
An80-decision native comparison reproduced the complete prior output signatures
and physical outcomes exactly, while declared GPU buffers changed from620,461,888
to101,739,632 bytes. This is GPU buffer accounting, not total process memory;
the native learner shell still allocates its normal model banks.
See [inference-only proof](../out/nn-output-head-evidence-20261121/inference-only-parity-proof.json).

That historical retry used one worker and a4GiB commit-headroom launch gate.
Its then-current two-process cap was a maximum, not a guarantee that two fit
the available RAM/commit. The active shared study below has a later,
explicitly authorized three-process cap.
The optional runner `minimum_commit_headroom_bytes` gate checks Windows commit
availability before launch, records it, waits when low, and respects
`STOP_NEW_JOBS`. Do not close or modify the player's running applications to
make an experiment fit. Verify parity before attributing a resource change to
learning quality.

Follow [OUTPUT_STORAGE.md](OUTPUT_STORAGE.md): register a new active model/save
directory with `Register-ProjectLocalState` before creating it. Active study
state remains in its registered ordinary-C pin. New scripts and completed
evidence use an adapter-provisioned managed output directory; this study uses
`out/nn-output-head-evidence-20261121` on the verified SSK SSD. Preserve C sources
and independent copy hashes. Do not hardlink C checkpoints onto exFAT or create
persistent state inside an external evidence alias. Do not bypass the coordinator's
mutation lock when another transfer is active.

## Required diagnosis sequence for agents

1. **Establish identity and execution.** Record source/executable hashes,
   checkpoint hash, role, graph, input view, widths, parameter count, clock
   mode, effective learning rate, accepted updates and device. A changed seed,
   class bank, coupled rate or observation mask invalidates a claimed matched
   comparison. Prefix transfer must record source/destination classes and
   confirm independent runtime banks.
2. **Verify the physical task and observations.** Prove that the target moves
   when required, actions are offered and labels include the intended behavior.
   Inspect actual actor-slot meanings. Verify admitted commands and native
   outcomes through the common simulation path.
3. **Verify recurrence and gradients.** Reset memory per episode; feed every
   returned recurrent component into the next decision and check continuity.
   A bank revision switch must actually upload the selected bank. Test numerical
   gradients at useful finite inputs and reconstruction of the actual GPU head
   from captured outgoing features. Outgoing LSTM memory is not the final Dense
   feature vector in the full graph.
4. **Separate representation from output fitting.** Freeze a failed backbone,
   fit the smallest relevant output mapping to convergence on the same data,
   and independently verify unchanged bytes outside those heads. Test controls
   with squared latent error and eligible requests with their stated BCE
   weighting. Use training-only normalization/regularization and record solver
   convergence. If this succeeds, investigate conditioning, objective and
   optimization before replacing the backbone or activation mixture.
5. **Evaluate the closed loop.** Compare fresh, disjoint native seeds with
   matched initial health/poses and zero evaluation updates. Teacher-trajectory
   loss is a diagnostic, not autonomous performance. Keep normal, broad-angle,
   moving-only and extra-contact conditions distinct. Report counterexamples
   and unsuccessful replications as well as improvements.
6. **Grow the task gradually.** Retain successful models and test their skills
   after further training. Measure damage and shot precision for attackers,
   effective healing and patient health for healers, and actual ability outcomes
   against offered opportunities. Basic aiming or healing does not qualify
   navigation, defenses, live fire, abilities, team combat or every role.

The frozen fitter standardizes using training rows only, folds its coordinates
back into the existing raw coefficients, checks FP32 prediction agreement and
keeps the existing finite coefficient bounds. Do not silently relax bounds to
make a fit pass. The optional penalty ladder records each attempted penalty.
Single-label offered requests use an explicitly reported intercept-only prior;
that is not evidence of a learned feature-dependent decision boundary.

The owner explicitly limited experiments to two at a time while also playing a
game. Use at most two native experiment processes across all runners, including
collectors and validation helpers; this is not two per runner. Preserve the
player's independently running game. A previous four-process overlap exhausted host
commit despite spare CPU cores and a 4090. Inspect RAM/commit and actual process
liveness as well as VRAM. Preserve active checkpoints, source snapshots and
failure logs. Respect `STOP_NEW_JOBS` and finish active jobs at a saved boundary
when wrapping an authorized usage-limited run.

## Checks and qualification limits

The focused native suite is `combat_drill`, `typed_input_views`,
`typed_readout_fit`, `typed_readout_features`, `typed_selector_cache`,
`typed_standardized_readout` and `bot_policies`. Follow
[BUILD_WORKFLOW.md](BUILD_WORKFLOW.md), coordinate one build writer and use
separate agent outputs. Numerical tests cover analytic regression/logistic
solutions, finite differences, coefficient bounds, full-GPU feature capture,
exact default output preservation and actor-permutation input projection.
Run additional checks when the changed behavior requires them.

The normalized projection's hand-calculated control/request outputs, untouched
state and pointers, critic/duplicate-row rejection, dimensions and coefficient
bounds are checked in
[standardized-readout-qualification.xml](../out/archer-moving-lab-20261121/standardized-readout-qualification.xml).

The 2026-11-21 five-test receipt is
[siege-and-routing-qualification.xml](../out/archer-moving-lab-20261121/siege-and-routing-qualification.xml).
The isolated native frame and its scope receipt are under
`out/archer-moving-lab-20261121/native-render` and `render-smoke.json`.
That frame used the preview's Standard model; it does not display or qualify
the raw experimental banks. Physical audio listening and controller behavior
remain separate qualifications.

`typed_selector_cache` additionally checks the opt-in second resident raw bank:
exact outputs/state, distinct bank revisions, and ordinary-factory rejection.
The matched native proof is
[selector-native-cache-proof.json](../out/archer-moving-lab-20261121/selector-native-cache-proof.json),
which checks complete two-world episode traces and unchanged weights. Its timing
numbers include setup and offline validation and are a small smoke measurement,
not a general gameplay performance claim. Caching must never change the physical
role, pointer coordinates, or independent recurrent state of either network.

Each result write-up must distinguish **proved cause**, **measured improvement**,
**plausible explanation**, and **unresolved mechanism**. Leave an exact replay
command or manifest and the qualifying receipt, not just a successful score.

## Active shared activation study and later growth

The owner's latest2026-11-21/22 instruction supersedes the earlier wait below:
study **Input -> Dense768 -> LSTM384 -> Output** now, using one shared architecture
and activation distribution across Swordsman, Archer, Cleric, Arcanist,
Oathkeeper and Infiltrator. Weights and checkpoints remain independent by class.
Catapult is excluded. Stop new three-LSTM work at its completed evaluation
boundary; retain its evidence. The prior reliability gate is historical,
not a reason to postpone this newly authorized study.

Screen the31 nonempty Dense activation subsets with matched raw initial
coefficients, fixed0.1-second cadence, common full input layout, fixed learned
class-specific target scorers and the same training/fitting schedule. Assess
both foundation and contact cases, using effective healing for Cleric's injured
ally case and committed hostile damage for attacking cases. Retain phase and
feature-scale diagnostics alongside native success, precision, collateral and
resource snapshots. Data/fixture/resource failures are not zero policy scores.
The owner's later authorization while away permits at most **three concurrent
native experiment processes in aggregate**, including collectors and validation
helpers. This supersedes the earlier two-process limit for this active study;
historical two-process descriptions below retain their original scope. Resource
and stop gates still apply, and active player sessions remain protected.

### Current single-Dense protocol and corpus

This screen initializes fresh control-policy coefficients independently for
roles 0 Swordsman, 1 Archer, 2 Cleric, 3 Arcanist, 5 Oathkeeper and 6 Infiltrator.
It does not warm-start the single-Dense control body from the historical reduced
rescue or full three-LSTM networks. A training-only, class-specific static focus
query is fitted using the original Full source bank and transferred as a
capsule of 410 real biases; the control bank and action/value heads are initialized
fresh. All candidates for a class retain the same learned query, raw initial
coefficients, input layout and data order. The historical Full bank is query-fit
provenance, not the architecture being ranked.

| Protocol item | Active screen |
| --- | --- |
| Policy graph | 13,590 complex input columns -> Dense768 -> LSTM384 -> Output; 24,753,512 real parameters per class; no post-LSTM Dense or learned clock parameters |
| Activation candidates | 31 nonempty subsets of radial tanh, split SiLU, CReLU, cardioid and linear; original 2:2:2:1:1 proportions renormalized with cumulative-floor boundaries; mask 31 counts 192/192/192/96/96 |
| Initialization and training | Seed 836031 with class seed 836031+983*role; 64 accepted GPU updates per class/candidate; fixed 0.1-second cadence, full inputs, look loss 4 and balanced replay |
| Output fitting and diagnostics | Training-only converged frozen readout fit for all offered heads after GPU training; post-training phase/feature probes with 8 samples; held-out labels excluded from fitting |
| Teacher corpus | Four pools per class, each 4 training plus 4 held-out episodes of 80 decisions: 16 training and 16 held-out per class, 96 role-specific episodes in each split across six classes |
| Native screening | Foundation then contacts, 8 unaided episodes per case on paired seeds 25414101..25414108; 12 class/case outcomes per complete candidate |
| Unique policy jobs | 31 subsets x 6 classes = 186; the six mask 31 baseline jobs are reused by the screen, not counted again |

Repeated native world seeds across roles, cases and candidates are paired
conditions, not independent world-seed counts. Held-out teacher trajectories
measure evaluation-only imitation; unaided native physical outcomes separately
measure closed-loop performance. All new source pools require positive
role-specific physical success in **all four training episodes**: committed
primary-target applied damage for attacking cases, or effective healing for
Cleric contacts. **All four held-out episodes stay included even if the teacher
misses.** Their labels are used only for evaluation, never GPU training, static
query fitting or frozen readout fitting. Record each held-out teacher miss as
a warning; do not replace seeds or treat the teacher as an optimality ceiling.
Retained legacy receipts may lack applied-damage fields; keep that evidence
limit explicit rather than retroactively asserting new physical measurements.

The Arcanist contacts pool collected with seed base 6348100 is retained unchanged.
Its held-out episode 4, seed 2153831752 (normalized physical seed 6348104), had one
attempt and zero primary-target damage. All four training episodes passed, as
did the other three held-out episodes. The initial all-eight-success gate failure
and its log remain historical evidence; the updated training-only gate admits
the unchanged pool and keeps that held-out counterexample in evaluation.

Current manifests, corpus/query audits and ranking evidence are under
`out/shared-activation-study-20261122`; `all-corpus-ready.json` records the 96
role-specific training episodes and retained held-out warning. Dataset binaries,
query results and selected persistent state remain in the registered ordinary-C
LAB returned by the storage coordinator. Scripts, logs and independently hashed
JSON evidence copies use the managed SSD study alias. Screening exports no
policy-weight checkpoints. `ranking.json` reports only complete six-class
candidates; partial coverage and evidence failures remain explicit. Its balanced
physical normalization can change as candidates complete. Untouched-seed and
initialization confirmation remain separate from this preliminary screen.

### Qualified custom counts and polling throughput

The explicit-count v2 lab retains the same single Dense768, LSTM384 and direct
outputs, with zero learned clocks and the same parameter count. Every class in
a candidate receives the same exact five-function neuron counts while retaining
its independent weights and class-specific query. Canonical contiguous row
boundaries support zero-sized groups and arbitrary nonnegative integer counts
totaling 768. The default allocations for all 31 masks matched their explicit
CPU/GPU routing exactly. The retained numerical suite covers 39 forward cases,
including irregular and sparse custom allocations, and seven selected backward
finite-difference checks. Maximum observed CPU/GPU forward error was
4.29153e-6; exact default/override routing parity does not mean all CPU/GPU
floating-point results were identical. These are numerical checks, separate
from native competency and the empirical activation ranking.

New phases pin
[custom-counts-qualification-frozen.json](../out/shared-activation-study-20261122/custom-counts-qualification-frozen.json),
which retains the earlier qualification as calibration history and pins a private
immutable GPU test executable. The older receipt's note that full polling
equivalence was pending describes its creation time; the later native proofs
below provide that evidence. The frozen numerical receipt references the
[39-case forward/seven-check derivative log](../out/shared-activation-study-20261122/custom-counts-gpu-ctest.log).
The runtime identity is recorded in
[refinement-runtime.json](../out/shared-activation-study-20261122/refinement-runtime.json):
`curved_typed_activation_lab-study-v2.exe` SHA-256
`83fab352daaaea59f22920c96239c6431bbe7d062fc2d0077a6c568ca6711e0a`.
The private numerical test executable is
`curved_typed_activation_distribution_gpu_tests-study-v2.exe`, SHA-256
`1b30437d7cf3079703a4fdad2327d1a9af7cdd348ddd4460d9240398a133e4d1`.
Qualification, runtime/source snapshots and their pinned evidence remain frozen
for the running phases.

The native polling comparison completed on 2026-11-22 with standard/high-resolution/
standard batches for Swordsman, Archer and Cleric, three workers and 64 accepted
updates per class. Whole-batch elapsed times were 216.2504, 66.5829 and 227.5824
seconds. Relative to the mean of the two standard batches, the high-resolution
batch was **3.332935 times faster** end to end. The median of the three
class-specific ratios for reported GPU-training-phase elapsed time was
**6.890923 times faster**. The remaining three classes' high-resolution batch
took 66.4878 seconds; those roles did not receive their own bracketing timing
comparison. These are native laboratory elapsed-time measurements on this
machine, not gameplay FPS, a GPU-utilization measurement or a general speedup
guarantee. OS scheduling can still vary between batches.

SiLU-only controls at one matched initialization preserved raw/imported starting
hashes, final weight hashes and native-case summaries for all six classes between
v1 and high-resolution v2. The standard v1/v2 and v2 polling-mode proof pairs
cover roles 0/1/2 under both bracketing standard batches. The
[v1/v2 parity proof](../out/shared-activation-study-20261122/v1-v2-parity-proof.json),
[polling equivalence proof](../out/shared-activation-study-20261122/timing-equivalence-proof.json)
and [polling speed results](../out/shared-activation-study-20261122/polling-speed-results.json)
pin their artifacts and comparison receipts; the speed results also retain the
six role-specific exact controls. Qualified pooling revalidates these pins and
equalities rather than treating a `passed` flag alone as evidence. The checks
admit the measured executable/routing/polling changes; they do not establish a
new activation winner, explain a saturation mechanism or qualify a player policy.

### Bounded adaptive interpolation search

The authorized adaptive controller launched at 2026-11-22 01:25:44 UTC with three
workers. Its immutable
[adaptive plan](../out/shared-activation-study-20261122/adaptive-plan.json) and
[launch receipt](../out/shared-activation-study-20261122/adaptive-launch.json)
fix the runtime, frozen numerical qualification, both parity proofs and five
program-file hashes. Its planned order is:

1. Complete canonical anchors 8 and 16: cardioid-only and linear-only.
2. Evaluate at most four novel blend/local-step distributions with step 96.
3. Complete the remaining coverage of all 31 canonical subsets, reusing already
   validated distributions rather than repeating their jobs.
4. Refresh the admitted six-class ranking before each step 48, 24 and 12, with
   at most four novel distributions per step, then stop for root review.

The bound is 16 novel count vectors plus 31 canonical distributions. Each vector
uses the same counts across all six roles, independent weights, and the matched
data/query/initialization/training/native-evaluation protocol above. Interpolation
uses complete validated six-class parents selected from leading ranked and
physical-performance Pareto anchors. Exact rational midpoint counts are rounded
by largest remainders with canonical tie breaking; an already reserved midpoint
leads to quarter/three-quarter bracket checks. Controlled donor-to-recipient
steps can introduce a previously zero group or reduce a donor to zero. Parent
supports may combine. The total remains 768, and tested, proposed and pending
canonical count vectors are deduplicated. Count interpolation does not imply
interpolated neural outcomes: each new distribution requires measurement.

At the 2026-11-22 01:26 UTC snapshot, five distributions had complete six-class
evidence. SiLU-only was the preliminary leader, with 79.2% mean success across
twelve cases and 50.0% worst-case success. This is an early result under the
screening protocol, not a production winner. The current pooled ranking and
stage status are
[adaptive-ranking.json](../out/shared-activation-study-20261122/adaptive-ranking.json)
and [adaptive-progress.json](../out/shared-activation-study-20261122/adaptive-progress.json).
The bounded queue stops after the step-12 stage for review. Longer training,
fresh-world evaluation and independent-initialization confirmation are separate
follow-ups. Report the best measured distribution under the stated protocol,
without a global-optimality or convergence claim. Screening still exports no
policy checkpoints; retain exact rerun/evidence manifests and save selected
checkpoints only on registered C state when that later work is authorized.

### Later growth and production freeze controls

#### Expanded headless capability tests and output-contract gate

The owner subsequently requested lightweight tests for objective play, intelligent
mounting, multi-site defense allocation, navigation and terrain adaptation, use of
pathfinding and target-acquisition services, efficient targeter volumes, cover,
LOS loss/anticipation, teamwork, and future vehicle/cannon interactions. Use tiny
synthetic/procedural maps and a few actors; do not load an actual battleground
for these experiments. Reuse native physics, visibility, interaction admission,
routes and objective rules. Begin with scripted fixture-feasibility checks, then
paired policy-decision probes, short native episodes and selected longer combined
synthetic scenarios. Feasibility is not neural competence.

The completed first-layer screen contains 47 validated distributions. The
provisional leading Dense768 counts are `[48,592,0,128,0]` in the established
radial-tanh / split-SiLU / CReLU / cardioid / linear order. It ties
`[96,672,0,0,0]` at 81.25% mean and 50% weakest class/scenario success and leads
the balanced physical-performance tie-break. This one-initialization, 64-update
screen does not settle broader-task composition. Its full results remain in
`out/shared-activation-study-20261122/refinement/ranking.json`.

Before adding a nonlinear Dense384 after LSTM384, qualify each class's own
transfer and an all-linear identity growth control. The existing readout fitter
rejects this sandwich graph and uses outgoing LSTM memory as its reduced-graph
feature shortcut. Do not merely relax the graph guard: enable actual readout
feature capture at `graph.head.input`, which is Dense4 output in the growth graph.
A nonlinear Dense4 test must reconstruct GPU head logits from those features;
identity-only tests would conceal a stale-LSTM-feature error. Validate gradients,
semantic row/action mapping, bounds/masks, label timestep/target identity, native
admission, and retention before another composition sweep.

Trace every requested capability through observation, output, native admission
and feedback. In particular, configurable targeter-volume requests are currently
absent from AutonomousTypedClocked's action/output/replay contract. Legacy
`SearchControls` and `SenseRequest` support does not establish autonomous-family
reachability: its observation/control path bypasses that legacy machinery. Add
and qualify the actual request/result/readiness/cost and training contracts
before scoring learned sensing. Goal/use/focus strategy also requires suitable
heads and training data; the aim-only/static-focus screen cannot establish it.

Report raw navigation separately from native FollowRoute assistance and account
for request/solver cost. Give mounting and defense counterexamples: nearby combat
can make mounting harmful, and concentrated defense can be correct under a large
push. Check observable teammate/pressure information before grading allocation.
Keep hidden enemy ground truth in the scorer, not policy inputs or teacher hints.
For LSTM-specific memory claims, match current observations and external contact,
goal and route caches during history ablations. Preserve normal physics/decision
cadence, class/task floors, existing-skill retention, and independent held-out and
untouched layout/seed sets.

The prepared implementation and scenario requirements are recorded in
`out/activation-growth-study-20261122/NEXT_EXPERIMENT_PLAN.md`, with separate
source audits and `matrix.json`. Those initial preparation artifacts are not
competence evidence. The later qualification receipts below record implemented
freeze/readout contracts and numerical/native checks with their exact scopes.
Configurable sensing and strategic neural competence still require separate
proof; the mere existence of a fixture or API does not establish either.

When adding a second Dense layer, use each class's own validated checkpoint
with the selected common distribution. Transfer the first Dense and LSTM exactly;
do not copy one class's learned weights into the other classes. Adding a nonlinear
post-LSTM Dense changes the output coordinates even if its width is384, so old
head coefficients alone do not preserve the old policy. First adapt the new Dense
and output heads with the retained core frozen, then test joint fine-tuning.
Keep the successful single-Dense policy and a fresh-initialization comparison.

The owner also requested production controls for freezing selected layers.
Frozen layers still execute forward and carry recurrent memory. Weight updates,
Adam moments, per-layer optimizer step counts and feature-mean/bias compensation
must pause together. Backpropagation through a frozen layer must remain available
when an earlier layer is trainable. Learned clock parameters associated with a
frozen recurrent layer need explicit freeze semantics. Store and expose masks
per class without changing architecture; log effective trainable groups and
verify unchanged frozen coefficients. A frozen coefficient block does not alone
preserve a skill if other layers or its inputs change, so run retention checks.
All activation candidates must use the same freeze schedule. This is a production
requirement and follow-up implementation, not a claim that the control already
exists in the running player.

### Earlier study gate, retained as history

On 2026-11-21 the owner requested another activation-arrangement study after
the ranged policies reach the reliability of the melee policies. The requested
architecture is **Input -> Dense -> LSTM -> Output**, with no post-LSTM Dense.
That request originally queued the sweep behind reliability work; the newer
instruction above explicitly activates it.
At that point, the sweep also had the owner's explicit maximum of two
simultaneous experiments, including its helpers.

First define and meet comparable native reliability conditions. Preserve the
strong normal/broad melee references and compare motion/contact challenges
separately. Do not claim parity by comparing an easy melee course with a harder
ranged course, or lower the target to a weak melee contact result. Establish a
reliable control again after reducing the architecture: reliability in the
larger graph does not automatically transfer to the smaller one.

Then repeat the 31 nonempty subsets of the five Dense activation types, followed
by proportion refinement among the strongest mixtures. Keep the proven input
set/routing, widths, LSTM sigmoid gates and radial candidate/exposed cell,
fixed timing, training examples, effective rates, converged output-fit protocol
and paired fresh seeds matched. If target selection is a separate network,
hold it fixed across candidates and count its parameters separately. Retain
an untouched final native confirmation set after candidate selection.

Use native outcomes and precision, phase-sensitive representation probes,
closed-loop stability, and throughput. Every candidate must expose its actual
per-function neuron counts and unsuccessful fits. A winning subset is scoped
to these tasks and protocol, not a universal activation ranking. Keep the
controlled identical-raw-initialization comparison separate from any later
per-function initialization/rate tuning.

For a fully connected Dense layer, neuron positions are permutation-equivalent
when weights, biases, activation assignments and the next layer's corresponding
input columns are permuted consistently. Study activation types and proportions
rather than treating a cosmetic row order as different capacity. If comparing
fixed-weight row assignments, account explicitly for row-specific initialization
gains and randomness; that is an initialization/routing experiment.

### Completed native results and bookkeeping recovery

On 2026-11-22 at 01:37:42 UTC, the blend-96 queue stopped with 17 class trials
complete, one marked failed and six not started. The affected Oathkeeper trial,
counts `[576,192,0,0,0]`, had exited natively with code 0 after all 64 GPU updates
and 16 native episodes. A Windows `PermissionError` while reading another
receipt during a duplicate completion commit outside the status lock killed the
coordinator. This was a postprocessing failure, not a failed policy or a 0-score
native outcome. Do not retrain a completed bank to repair missing bookkeeping.

Recovery first validates the finished runtime result JSON, original manifest,
log and pinned inputs, then restores only the missing metadata. Keep completed
receipt bytes immutable and perform one atomic completion commit under the
shared lock. Retry only bounded transient Windows sharing/access failures;
invalid JSON, encoding errors and hash mismatches must still fail explicitly.
Persistent I/O failures request a boundary `STOP_NEW_JOBS`, including a fallback
request when failure logging itself fails, while preserving owned native workers
to their normal completion boundary.

The [recovery record](../out/shared-activation-study-20261122/io-recovery-20261122/recovery.json)
preserves before-change snapshots, the original result/manifest hashes,
completed receipts, proof pins and the proposal/parent-ranking identities.
The repair changed I/O bookkeeping only; scientific settings and the budget
remained fixed. Its [11 Windows/concurrency/snapshot checks](../out/shared-activation-study-20261122/io-recovery-20261122/io-repair-tests.json)
passed without native launches. The Oathkeeper result was recovered without a
native rerun, increasing complete distributions from nine to ten in the recovery
snapshot. Historical performance and quality measurements remain unchanged.
The [resume receipt](../out/shared-activation-study-20261122/adaptive-resume-launch-20261122.json)
records restart at 02:02:05 UTC, PID 66136, with three workers and the same bounded
search budget. These are dated recovery facts, not a live progress assertion.

### Overnight growth implementation and preflight hazards

The human subsequently authorized implementation and up to twelve hours of
autonomous troubleshooting, lightweight native qualification and progressive
Dense4, Dense2/LSTM2, Dense3/LSTM3 and joint activation refinement. The durable
scope and deadline are in [NN_OVERNIGHT_PLAN.md](NN_OVERNIGHT_PLAN.md).
All six winning direct one-Dense class banks were reproduced from the frozen
executable and exact source commands, with checkpoint export added: final
hashes, 64 accepted updates and complete native outcomes matched. The
[qualified parent receipt](../out/activation-growth-study-20261122/parents/qualified-parents.json)
records actual exported-byte digests. This qualifies parent reproduction,
not the new larger graph or strategic competence.

The new `typed_growth_lab` path captures actual `graph.head.input` features,
supports explicit per-Dense counts and real per-matrix freezing, and uses tiny
synthetic native fixtures. Its first headless qualification passed four CPU
contracts, the corpus codec, 90,502 growth GPU checks, legacy GPU regression and
readout-feature regression. The numerical evidence covers all three growth
graphs, nonlinear Dense4 readout coordinates, gradients through a frozen
intermediate layer, and frozen optimizer/feature/counter state. See the
[numeric qualification](../out/activation-growth-study-20261122/qualification/repaired-20261122/qualification-results.json).
An actual Archer parent transferred through identity Dense4 also reproduced
all 16 original native retention episodes exactly, excluding revision and
parameter-count metadata. This is an identity control, not a claim that a
nonlinear added layer preserves behavior or that strategic learning passed.

The explicit microarena Session then matched 640 fresh-session frames in two
processes with the same world-creation order, including nonzero-memory reset.
See the [Session parity proof](../out/activation-growth-study-20261122/qualification/session-reuse-v3/parity-results.json).
Comparing fresh and reused worlds consecutively inside one process is
confounded by their different native lifetime identities: those identities are
deliberately encoded in the network inputs. Preserve original identities and
match creation scopes; do not normalize test observations to conceal this.

Recipe-v2 now varies physical positions, headings, ranges, obstacles, patient
health and cover timing. Its teacher selects context from observable objects,
not the scenario name. These changed fixtures require their own exact-case
native oracle proofs and positive-learning pilots before an activation sweep;
the earlier numerical and Session receipts do not supply those passes.

Preflight review identified these hazards, with explicit guards in the new path:

| Hazard | Consequence | Required guard |
| --- | --- | --- |
| A custom trainable mask replaces an earlier Dense1 freeze | The layer updates despite its freeze flag; state checks can then mistakenly count it as trainable | Apply explicit freeze constraints after custom masks; independently derive effective masks in the controller |
| CPU output fitting runs after a phase that freezes the head matrix | A post-training calibration silently changes a supposedly frozen layer | Reject that combination before allocating/training the model; declare fitting as a separate final head-only phase, keep the critic fixed, and end GPU optimization before fitting |
| Uniform readout subsampling omits a rare positive Use, Mount or Release label | A cached head appears constant and a convex refit can erase a useful learned action | Reserve observed positive/negative and signed-control samples; compare cache coverage with full training coverage and preserve a head if a label class was lost |
| Available corpus coverage is reported as delivered replay coverage | Rare late actions can remain untrained while reports imply otherwise | Count only rows in accepted learning windows, preserve early signed corrections, deliberately include event-rich windows, and report distinct exposed rows |
| Both replay streams retain only opening windows when request scores tie | Increasing update count still never trains late goal/focus changes; real-head fitting cannot repair omitted pointer labels | Cycle one stream through every temporal block, including the tail; prioritize identity-aware goal/focus transitions, request edges and signed-control changes in the other stream, while reporting actual delivered rows |
| A raw-navigation teacher suppresses an available route service solely by scenario ID | Identical observable states can carry contradictory labels | Keep this assistance ablation diagnostic-only until a legitimate observable capability restriction exists; reject its strategic Train corpus publication |
| Parent metadata omits retained activation counts or misidentifies class/input/graph | A purported warm start can silently alter the treatment or use incompatible coefficients | Validate complete count maps, exact graph/shape/input semantics, same-class identity and coefficient digest before transfer |
| A calibrated parent has a query component exactly at the admitted bound, while Adam proposes unconstrained updates | A finite outward step rejects the entire candidate despite valid starting weights | Qualify projected updates at both bounds, then inward recovery; preserve frozen optimizer state and raw-core-bias rules |
| Nonfinite optimizer proposals are replaced by a large finite sentinel | A magnitude-exempt raw core bias can pass validation despite a failed numerical update | Keep a genuinely invalid marker or explicit failure status; reject before commit and never clamp an invalid sentinel into the valid box |
| A former canonical-focus model is evaluated directly on the full multi-object packet | Initial aiming changes even before growth or training | Measure raw and original canonical routes separately; a route change is not proof of a Dense or gradient defect |

The two-sequence replay recipe retains 32 supervised rows per accepted update:
one 16-row temporal window and one 16-row semantic-event window, with the model's
own current recurrent prefix and no reinforcement/value labels. The temporal
menu visits opening, tail and progressively subdivided gaps; the event menu
includes observed identity changes rather than treating slot reordering as a
new target. A 240-decision constant-request counterexample showed the old fixed
menus could expose only decisions 0..63 even after 256 visits. The new contract
tests require complete temporal coverage and delivery of later goal/focus
changes. Goal identity is checked only on rows whose goal loss is active.
Delivered
coverage must still be inspected in each actual training run; a sampler test
does not prove that a particular run exposed every relevant request or case.

Native teacher qualification across all six classes also found a cover-fixture
trap: reaching an Exit center's interaction radius did not guarantee visibility
around the wall. In recipe-v2, 27 of 648 teacher cases failed, all in
CoverReacquire; the other 621 passed. A cover-only revision moves the full
accepted arrival region to a wall-free native geodesic halfspace and records
conservative geometry checks plus sampled native support/LOS and a blocked
legacy-region witness. This geometry proof alone does not qualify the task:
actual observed loss, reacquisition and committed damage remain mandatory.
Reacquisition without damage is a separate failure and must not be dismissed
as successful aiming. The exact receipts remain under
`teacher-batches/runtime-v2-oracle-r1` in the activation-growth evidence root.

#### Saturated query warm-start rejection

The first broad-task linear-Dense4 pilot exposed a separate optimizer contract
failure after **20 accepted updates**. The last periodically sampled progress
file showed19; the native incomplete receipt and exact replay are authoritative.
The saved Archer query contained an exactly8.0 real bias because the earlier
static-focus calibration deliberately scales its largest coefficient to8.
An unconstrained Adam proposal changed that component to8.000255584716797.
The bank validator correctly requires every non-core-bias component to remain
within[-8,8], so the candidate was rejected before commit.

The replay isolated exactly one violation: pointer/query matrix4, row120, bias
column384, real-float index24826660. All components were finite. The detailed
[candidate witness](../out/activation-growth-study-20261122/diagnosis/coefficient-failure-v4/native/incomplete-results.json)
records the prior value, candidate value, hashes, loss prefix, delivered windows
and candidate discard. Increasing training updates cannot fix this mismatch.
Changing activation distributions would confound its diagnosis; this occurred
with identity-initialized, entirely linear Dense4.

The laboratory optimizer now projects finite bounded components after the Adam
proposal and after any centered real-head bias correction. Finite raw Mixed/LSTM
biases retain their existing magnitude exemption. New GPU tests exercise±8 query
biases with outward steps, subsequent inward motion, frozen matrices and moments,
class isolation and discarded candidates. Nonfinite proposals are rejected with
an invalid marker before projection. The changes are guarded by the opt-in lab
optimizer macro; ordinary player shader behavior requires its own integration
qualification. Passing the boundary regression alone is not evidence that the
larger policy has learned the strategic tasks.

#### Retention, replay ordering and output-fit tradeoffs

The completed24-job v5 pilot had no infrastructure faults, but neither common
Dense4 profile learned the broad tasks while preserving all six roles' combat
and healing behavior. Exact delivery and numerical convergence were healthy;
they cannot substitute for unaided physical outcomes. The pinned full review is
`out/activation-growth-study-20261122/pilot-review-v5/REVIEW.md`.

An Archer checkpoint sequence separated GPU training from final CPU fitting.
The original unshuffled run scored0/36 after32 head-adaptation updates,8/36
before the final fit, and6/36 afterward. All three lost original combat. The
first32 updates froze Dense1/LSTM1 but saw no retained combat data, so freezing
the backbone alone does not protect a learned behavior when later layers change.
The CPU fit left every non-head block and critic byte-exact; only continuous
control and request rows changed, including both components of their complex
input coefficients. An imaginary input coefficient is used by a real head;
only its imaginary bias is unused. A guard that forbids all imaginary changes
would incorrectly reject a legitimate fit.

A matched shuffled-order experiment delivered320 retained-combat rows during
the first32 updates. Keeping Dense1/LSTM1 frozen for all128 updates still did
not restore raw combat. Allowing joint updates and then fitting recovered245
committed damage in two of four foundation rounds, with only3/36 micro tasks.
Both arms scored8/36 before fitting. Their first32 banks and fresh evaluations
matched exactly. Ordering matters in this measured control, but early replay
starvation is not a sufficient explanation for every aiming failure. See
`diagnosis/replay-freeze-v5-r1/analysis.md` under the study evidence root.

Copying only the Mount request row from the original pre-fit bank into its
post-fit bank combined near-mount4/4, navigation4/4 and capture-bait2/4, for
10/36. Every other coefficient remained exact. This is a demonstrated output-row
tradeoff, not intelligent mounting: the copied row also suppresses useful long
trip Mount requests, and combat remains zero. Always report long-trip true and
false negatives alongside near-trip false positives; an always-negative action
head must not pass as a calibrated policy.

Both the GPU loss and original CPU fit weight positive request labels1 and
negative labels0.125. Frozen uses eligible logit>0; Learn samples its sigmoid.
For unregularized conditional binary cross entropy the weighted optimum is
q=p/(p+0.125(1-p)), so a zero logit corresponds to p>1/9. This is cost-sensitive
training, not a calibrated probability. The cached Mount fit retained all four
positive rows but only307 of5863 available negatives, enriching the raw global
class odds by19.10 before that weighting. These facts motivate a fixed-cache,
single-row weighting test; they do not prove a universal bias correction or that
loss weighting alone caused the observed false positives. Cache selection also
depends on features and other actions. Keep population class-mass correction,
negative-class cost, regularization and head selection explicit and separate.

#### Exact-idle actuation and conflicting route requests

The Mount-only fitting study exposed a second, independent contract problem.
Emitting Mount did not mean starting or completing a native cast. Twelve matched
lesion/restoration arms (144 native episodes) kept the original Mount coefficients,
query, critic and backbone unchanged while disabling declared output rows. The
original and exactly restored controls rode0/12 cases. Quiet and combined arms
rode12/12, while remaining stationary and therefore failing arrival by design.
Restoring the original body rows alone into quiet again prevented every ride and
every sampled traveling-state observation. Restoring FollowRoute alone permitted
brief traveling/casting observations but no completed ride. Restoring weapon
requests or the remaining requests preserved12/12 riding. Do not attribute this
case to firing: saved control requests and these restorations exclude that claim.
See `diagnosis/mount-interference-v6/REPORT.md` under the study evidence root.

Native admission combines direct body control with the requested route vector
before checking movement. `src/sim/autonomous_embodiment.cpp` treats effective
motion greater than1e-9 as moving for Mount admission; normal cast updates cancel
on movement. The legacy typed decoder maps almost every nonzero body latent to
nonzero physical movement. A fitted residual can have a tiny squared training
error yet fail this stationary-action requirement. FollowRoute is a separate
source of physical motion; fixing the direct-body representation does not remove
that command conflict or teach when to wait.

Frozen uses deterministic means. Gaussian standard deviation0.35 is added only
in ModeLearn. Under an ideal centered continuous two-dimensional Gaussian, the
probability of a radius1e-9 disk is approximately4.08e-18; FP32 distribution
implementations are not that ideal probability model. The practical point is
the mismatch between a nearly zero-sized idle region and ordinary regression or
exploration error, not a claim of Gaussian noise in the observed Frozen trials.

The opt-in prototype motor contract gives direct body control an idle region:
decode a sampled vector of radius r as zero when r<=delta, otherwise preserve its
direction with speed tanh(r-delta). A nonzero supervised physical target uses
inverse radius delta+atanh(speed); idle targets remain zero. The transformation
runs after sampling, not merely on the mean. Radius0 retains the literal old
code path. The experimental1.3 radius is a declared initial choice, not a fitted
optimum or a guarantee of riding. Route coordination remains a learned decision.

Policy identity includes this motor contract. Positive-radius tool jobs and
checkpoints use version2 envelopes so an older runner rejects them rather than
silently using radius0. Raw parameter count and output count remain unchanged.
Changing the decoder with old coefficients is explicitly an intervention, not
warm-start compatibility. Generic game checkpoints cannot carry this prototype
contract and are refused with a positive radius; ordinary player defaults remain0.

Persisted Teacher and annotated Frame body labels retain legacy radial-latent
encoding. Growth training converts only copied supervised body targets through
physical movement into the declared inverse before GPU replay and CPU fitting.
It records the conversion and roundtrip error, preserves corpus bytes and never
retargets sampled actor-critic behavior. Online Typed teaching uses the same
declared inverse as its sampler. Freeze and compare all unrelated output groups,
raw random samples and their log probabilities when qualifying a new decoder.

#### Binary record padding is not a semantic policy difference

The v6/v7 default-zero comparison reproduced all36 native task outcomes and
eight combat outcomes, every model input/output/memory signature, and ordinary
Teacher payload bytes. Its stricter annotated-payload check still failed.
All4,800 Frame prefixes, complete sampled-action representations and memory
digests were exact. The only differences occupied relative offsets25188..25191
of a25280-byte AnnotatedFrame. A frontend layout dump against frozen v6 headers
and its pinned compiler proved these four bytes were the implicit alignment
gap between sampled_action_present and native_choice_tick. Value initialization
and memberwise assignment did not give that gap a stable object representation.

Preserve the failed comparison. Do not call this a changed action, ignore an
unmapped byte range, or normalize observations/IDs to obtain apparent parity.
Map every changed byte against actual compiled member offsets first. A full-file
hash is an integrity check; raw C++ object bytes can include padding unrelated
to the named fields that drive learning or physics.

The repair names that same gap as wire_reserved without moving subsequent
fields or changing the record size. New writers set the word to zero in their
private record copy and declare zero-reserved-word-before-choice-tick-v1 in
the authenticated manifest. Readers enforce zero when that declaration is
present, and continue accepting old v1 records with arbitrary former padding.
Tests poison the word, require identical canonical payloads with caller data
untouched, read a reconstructed historical payload, and reject a newly declared
nonzero word even after its payload and metadata hashes are recomputed. Native
qualification must still prove every other byte unchanged and repeat new-writer
determinism. At the time of this entry the rebuild is pending the coordinated
storage/build boundary; this is an implemented repair, not yet a passing native
qualification or evidence of better neural performance.

The subsequent v8 build and `qualification/canonical-annotations-v8-r1` passed
all numeric/codec/Teacher checks. The complete native/data proof is
`external-inference-qualification-r1/v8-run-r1/results.json`. Fresh36+8 outcomes,
Teacher20 payload and learner20 semantics match. Both independent v8 annotated
payloads exactly equal the canonical legacy comparison buffer and each other;
all reserved words are zero. The original v6 raw payload is retained unchanged,
and the failed v7 raw-equality proof remains a failure. This closes the known
padding defect under the declared wire contract, without claiming that the two
original differently padded files were identical or that neural skill improved.

### Output-row forgetting during full-task adaptation

The exact 32-update Archer control can lose stationary shooting even with
Dense1, LSTM1 and Dense4 frozen. Do not blame the added Dense4 activation alone:
the real output heads also train. Six byte-checked restoration arms isolate
the two LOOK rows: restoring only those rows recovers 13 hits/45 attempts and
282.604 damage, while restoring body, requests or query coefficients alone
does not. Full core/Dense4 and critic bytes remain identical across these arms.
Evidence: out/activation-growth-study-20261122/diagnosis/output-restoration-v8-r1.
Moving contacts still fail; this result does not establish general competence.

A protective row freeze must preserve both coefficient components, bias,
Adam moments, Grokfast average and centered-bias compensation. Keep its loss
and upstream gradient active. Whole-matrix clocks and feature means are shared;
do not invent per-row warm-start semantics or permit dynamic row unfreezing
without designing them. CPU readout fitting must honor the same frozen rows.
With trainable upstream layers, frozen output coefficients can still change
their function through altered input features, so native retention remains
a measurement. Require matched zero-update activation-intervention baselines.

### Optional progress must not invalidate a healthy experiment

On the enrolled exFAT SSD, an open JSON reader can prevent atomic replacement
even when it requests delete sharing. The v9 qualified policy is to defer only
optional mutable snapshots after a bounded retry on known replacement-contention
errors. Results, corpus manifests and checkpoint receipts remain mandatory with
longer bounded retries; unrelated errors still fail. Supervisors and dashboards
consume supervisor-owned snapshots instead of repeatedly opening live native
progress files. The six-second induced-reader proof preserved native outcomes
and canonical annotation bytes, with explicit snapshot-deferral counters.
See out/activation-growth-study-20261122/diagnosis/telemetry-contention-v9-r2.

### Validate evaluation settings before spending the training budget

The first v10 Dense4 smoke trainer finished512 accepted updates but failed
before its final export: its generated job had `partition: "train"`, empty
microarena `cases`, and no retention evaluation. V10 unconditionally applies
the selection/final evaluation guard after training, even with no cases. Only
the256 phase checkpoint survives that exit. Preserve it and the incomplete
report; an infrastructure failure is not a zero policy score or a completed512
checkpoint. Weight-only256 state cannot resume as an exact continuous512 run.

For a v10 training-only job, `partition: "selection"` is the correct native
evaluation setting. It does not relabel training corpora: each corpus reader
independently enforces TRAIN. Validate this generator contract before launch.
The fresh smoke revision retains identical mathematical training inputs and
uses corrected evaluation settings and fresh registered model paths. Native
admission should validate partitions, case shapes and all schedule settings
before any accepted update so malformed late options cannot waste training.

### Freezing the final LOOK rows does not freeze their input representation

The corrected v10 smoke completed three continuous512-update runs with the
LOOK coefficients and optimizer row state unchanged: linear/look1, mixed/look1
and linear/look16. Each learned9/36 development successes from0/36, but all
lost foundation/contact shooting. Raising the relative LOOK loss to16 did not
restore hits. The next matched control keeps Dense4 itself fixed as well.

A linear activation preserves its own pre/post complex value. The dense layer
also has a learned affine matrix and bias: it is an identity transplant only
while those coefficients remain identity. Freezing a downstream readout does
not preserve its function if upstream features change. CPU descriptors on four
fixed TRAIN samples show mean Dense4 output RMS0.026803→0.102397 for linear/look1
and0.026803→0.061144 for linear/look16 by512 updates. These are descriptive sample
changes, not evidence that all information was destroyed or a global activation
ranking. Native shooting also fails in the purely linear arm, so activation
phase clipping alone does not explain this result.

The separate CPU observer passed its real-U0 and wrong-SHA/role/seed/exclusive
output checks. Its nine-point report uses exact cached upstream recurrence and
requires identical Dense1/LSTM1 coefficients across points. It records within-
activation phase/magnitude/zero and local sensitivity summaries. It captures no
actual GPU activation tensors and uses Teacher trajectories rather than closed-
loop model visitation. Evidence and limits are in
out/activation-growth-study-20261122/phase-observer-v1/analysis-summary.md.
