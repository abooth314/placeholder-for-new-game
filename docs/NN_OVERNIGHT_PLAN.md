# Overnight neural growth and activation study

**PAUSED BY THE HUMAN on 2026-11-22 at 13:35 UTC.** Do not resume from a timer or
the original twelve-hour instruction. Scheduled wake-ups are paused, experiment
processes have drained, and delegated work is stopped. Resume only after an
explicit human instruction. Read [the pause handoff](NN_ACTIVATION_PAUSE_HANDOFF_20261122.md)
before continuing; the original deadline below is historical while paused.

Human authorization: November 21, 2026, at approximately 23:08 America/New_York.
Work continuously, including scheduled follow-ups, for the next twelve hours
unless the complete objective finishes earlier. The working deadline is
**2026-11-22 11:08 America/New_York (16:08 UTC)**. At the deadline, finish or
checkpoint the current bounded job, preserve evidence, pause this study's wake-up
automation and deliver an honest handoff. Do not mark unfinished goals complete.

## Durable objective

Implement lightweight native training and evaluation on sophisticated tasks,
qualify their observation/output/training contracts, then optimize progressively:

1. Input13590 -> Dense1(768) -> LSTM1(384) -> Dense4(384) -> Output.
   Start Dense1 at [48,592,0,128,0]; tune Dense4's activation distribution.
2. Input -> Dense1 -> LSTM1 -> Dense2(512) -> LSTM2(384) -> Dense4 -> Output.
   Preserve the selected distributions and tune Dense2.
3. Input -> Dense1 -> LSTM1 -> Dense2 -> LSTM2 -> Dense3(512) -> LSTM3(384)
   -> Dense4 -> Output. Tune Dense3.
4. Refine Dense1, Dense2, Dense3 and Dense4 with smaller neuron-count changes
   and repeated seeds, keeping matched shallower controls.

Counts are in radial-tanh, split-SiLU, CReLU, cardioid, linear order. The
previous leading Dense1 distribution is provisional, from a short 47-candidate
screen. Seek a well-supported best tested distribution, not a claim of global
optimality. Match the previous local search resolution for the individual new
layers, then increase resolution for final joint refinement.

All six humanoid classes use the same graph and activation distributions but
independent weights: 0 Swordsman, 1 Archer, 2 Cleric, 3 Arcanist, 5 Oathkeeper,
6 Infiltrator. Exclude Catapult without renumbering roles. Use fixed
EveryDecision recurrent timing in comparisons. No experimental player install.

## Gates before search

- Qualify each synthetic fixture with normal commands and committed native
  outcomes. No actual battleground factories, scenes or scenery loads.
- Test output index/meaning, units, legal masks, signed aim, empty/stale targets,
  label timestamps and identities, decoding, admission and committed effects.
- Fit readout heads using actual graph.head.input features. A nonlinear Dense4
  test must catch accidental use of LSTM memory; identity alone conceals it.
- Validate independent per-Dense routing, CPU/GPU outputs and selected numerical
  gradients, including gradients through frozen intermediate layers.
- Freeze weights, optimizer moments, Grokfast averages, feature means, centered
  biases and counters together. Recurrent state continues evolving. Explicitly
  declare fresh optimizer state when growing from weight-only checkpoints.
- Reproduce selected one-Dense class banks with original seeds/data/query and
  verify recorded hashes/outcomes before growth. Use exact copied-block checks
  and actual identity-control behavior when graph layouts differ.
- Keep failed qualifications and infrastructure errors separate from bad policy
  performance. Do not spend a full sweep on a broken fixture or output path.

## Curriculum and measurements

Use tiny procedural headless maps, few actors and native physics/commands:
aim/fire and healing retention; contextual mounting; capture and multi-site
defense allocation; terrain/navigation and route-request handling; target
selection with distractors; cover, LOS loss and anticipation; team support;
miniature station/vehicle use. Configurable sensing volumes require their own
reachable, versioned output/replay contract before any learning claim.

Start with one neural pilot and scripted peers, then small mixed neural teams.
Keep training seeds/layouts, selection cases and final untouched cases separate.
Teachers use observable information and the same native action path. Hidden
positions are scorer-only. Distinguish native route assistance, external caches
and recurrent memory. Report per-class/per-task outcomes, damage/healing,
survival, navigation, capture/defense, reaction time and request cost, not only
Archer accuracy. Check task/class floors before balanced aggregate ranking.

If aiming breaks, remove components in controlled matched ablations until it
works, restore one component at a time, then fix the demonstrated broken
interaction. For broader learning failures, pursue the most plausible causal
diagnosis even if it is more work. Do not substitute cheap speculative sweeps.
Retain working baselines and qualify every growth stage against them.

## Resources, scheduling and continuation

Use at most three neural/native experiment processes, one coordinated build
writer and normally one compiler job. Preserve player processes, profiles and
out/playtest. Do not commit, stage, push, publish, delete retained payloads or
modify reference projects. GPT-6.1 Sol helpers are explicitly authorized;
GPT-6.2 Sol is prohibited unless the human explicitly requests it.

Evidence root: out/activation-growth-study-20261122 (registered managed SSD
alias). New output must use tools/output-storage.ps1 and its coordinator.
New active state/checkpoints must first be registered with
Register-ProjectLocalState and use its returned ordinary C path. Keep bounded
C growth and monitor free space. Leave all previous screen proofs untouched.

Wake-up automation: overnight-activation-study, thread heartbeat initially
every20 minutes. Minimal prompt points here and to progress receipts. Adjust
cadence to measured job ETA, avoiding long idle gaps and needless polling.
Never create a duplicate automation. Completion/deadline disables this study's
automation only. A scheduled wake-up resumes useful work; a waiting native
runner continues without the model being active.

Source tasks: backend/counts/freeze (activation_proportions), synthetic fixtures
(activation_corpus), resumable runner/search (activation_runner), lab integration,
qualification and coordination (root). Shared source checkout is dirty; preserve
unrelated changes. Agents report API changes before consumers are wired.

Additional human authorization: diagnostic tests may remove the extra LSTM or
use temporary bypasses; deviate from the ordering when evidence justifies it.
Keep the staged graph as the main objective and record diagnostic scope.
Save each winning class bank and warm-start its larger successor. Messaging
other chats for necessary coordination is authorized for tonight and the
following morning. Prefer the registered SSD folders for all possible work;
the human permits practical exceptions without another approval request.

Current preparation and audits are in the evidence root. Record implementation,
qualification, live job counts, accepted updates, output/checkpoint identities,
latest results, next decision, ETA and blockers in overnight-progress.json and
an append-only event log. This file must remain sufficient to resume after
context compaction. Preparation is not proof of running experiments.

## Continuation after the first training fault

At approximately07:15UTC the qualified working binary is `runtime-v5` in the
evidence root. The shared microarena sources remain the qualified v4 fixtures:
all648 teacher cases passed, using oracle `typed-microarena-oracle-v2-retained-exit`.
The isolated team draft under `team-v5-development` is source-ready but has NOT
been integrated, compiled or physically qualified. Its folder name does not
identify the currently running native runtime.

The first Archer linear pilot rejected candidate21 after20 accepted updates:
a calibrated query bias exactly8.0 stepped to8.0002555847, outside the validator's
finite bounds. The old queue remains stopped and preserved. The lab-only
projected optimizer passed boundary, freeze, class-isolation, nonfinite, numerical
and legacy regressions. Its matched24-update confirmation preserved the first20
losses bit-for-bit and then passed the formerly failing boundary. This fixes the
specific update/validation mismatch; positive native learning remains to be proved.

`run-v5-evidence-chain.py` is an already-authorized bounded supervisor. Its state
is `supervision/runtime-v5-chain/progress.json`: it waits for all18 exact oracle
jobs, collects six TRAIN-only corpora, then runs the24 paired zero/128-update
pilots. It never grants a positive-learning pass or starts the activation sweep.
All source, executable and plan identities are pinned; keep the Python helpers
unchanged while it runs. Inspect its stage and the pilot receipts on wake, rather
than launching duplicate jobs. A fault stops successors and preserves evidence.

The first expanded-task baseline scored0/36, with unchanged weights; there is no
strategic neural competence claim yet. Require actual per-class physical gains,
retention and delivered coverage before admitting the composition search. The
initial wake cadence is now five minutes to catch early pilot faults, and can
lengthen after measured stable job timing. The original deadline remains16:08UTC.

## Continuation after completed v5 pilots (08:00 UTC)

All24 paired pilots completed without infrastructure faults. The compact pinned
review is `pilot-review-v5/REVIEW.md` in the evidence root. Linear Dense4 learned
20/216 new micro cases and mixed Dense4 learned27/216; neither profile preserves
enough breadth and combat/healing retention to admit an activation sweep. All
12 trained arms accepted128 updates, delivered4096 supervised rows and kept the
critic unchanged. Do not substitute numerical health for policy competence.

The matched Archer checkpoint experiment is complete under
`diagnosis/readout-ab-v5-eval-r2`: adapt32, pre-CPU128 and post-CPU128 score0,8,6
of36 micro cases respectively, with zero original combat retention in all three.
CPU fitting changes only the real control/request rows, including their complex
input coefficients; D1, LSTM1, Dense4, query and critic are byte-exact. It loses
four near-mount successes and gains two capture-bait successes. Combat is lost
before that fit, already during the first32 updates, when D1/LSTM1 are frozen.
The unshuffled adapt phase sees no original retention episodes. This is a
curriculum-order hypothesis to test, not a proven sole cause.

Next authorized diagnostics: same Archer/parent/data/budget with shuffled replay
seed370031, compare normal adapt32+joint96 against frozen D1/LSTM1 for all128;
export adapt/pre/post banks to registered C state and evaluate unaided. Separately
copy only the near-mount real-head row from pre-fit to post-fit to isolate the
CPU-fit tradeoff. At most three native processes total. Existing frozen runtimes
and pinned Python helpers remain immutable. No composition controller is running.

An isolated learner-state collection implementation is in progress under
`learner-state-development`, guided by `LEARNER_STATE_COLLECTION_DESIGN.md`.
Use a distinct TRAIN-only annotated format, honest learner/expert execution
provenance, exact current observations, zero collection updates and a same-World
expert takeover diagnostic. Do not publish failed learner rollouts as ordinary
successful Teacher demonstrations. Qualify native recoverability before relying
on those labels. The v4 retained-Exit expert can prefer a learner-selected wrong
Exit to combat; inspect that explicitly rather than assuming expert recovery.
Shared team fixtures remain isolated, uncompiled and unqualified. Original staged
architecture goals and deadline remain unchanged; solve learning before sweeping.

## Continuation: v6 recovery qualification and idle contract (09:15 UTC)

Frozen `runtime-v6` passed full numeric, codec and native Teacher reference
qualification (`qualification/annotations-v6-r2`). The earlier r1 qualifier
launched no native child: its truncated whole-second build timestamp sorted
before the actual fractional timestamp. It was stopped locally and preserved;
r2 used the exact build receipt timestamp. Do not edit pinned historical helpers.

`learner-state-r1/run-r1` finished all five jobs. Fresh ordinary Teacher20/20
passed. Unassisted learner annotations matched fresh Frozen inference signatures,
native physical outcomes and raw identities in all20 cases. Teacher takeover at
decision32 preserved all20 first32 prefixes; required suffix effects passed20/20,
strict full-case recovery15/20. All four near-mount failures had already requested
an unnecessary Mount before takeover; later arrival does not erase that failure.
The lone long-mount full-case failure arrived without actually riding. The
diagnostic recovery corpus remains excluded from training; learner annotations
use a distinct authenticated format with legacy Native body-label semantics.

`correction-r1/run-r1` compared20 extra Teacher trajectories against20 learner
annotations, same parent, seed, fresh optimizers,128 updates and actual source
quotas25% retention/25% original/50% correction. All proofs passed. Teacher
adapt/pre/post scores4/8/5 of36; learner4/4/5. No annotation advantage at128.
The source had only seen4096 delivered rows of14720 available, so an explicitly
authorized diagnostic budget extension now runs two continuous1024-update arms
under `correction-curve1024-r1/run-r1`,32 head-adapt plus992 joint. Historical
runtime/controller256 limits remain unchanged; this is a separate bounded plan.
Both1024 runs passed exact first128 FP32 loss, optimizer/feature32 and replay
prefix proofs, delivered32768 labels (8192/8192/16384), and left the critic fixed.
Pre-fit Teacher12/36 versus learner16/36; post-fit Teacher20/36 versus learner12/36.
Teacher post gained captures, bait, allocation, defense and one physical cover
reacquisition/damage case, but Archer combat remains weak. A fresh source-bank
v6 baseline and final pinned curve analysis follow automatically. Never claim
these are independent initializations or an admitted all-class activation sweep.

The four fixed-cache Mount-row refits are complete under
`diagnosis/mount-calibration-v6`: control reproduces the original entire bank,
and the three class-weight/mass treatments improve6/36 to10/36 by suppressing
Mount. None actually rides. Causal lesions/restorations under
`diagnosis/mount-interference-v6` identify two different competing outputs:
restoring original body controls alone into quiet blocks all riding/start
proxies; restoring FollowRoute alone permits transient casting but cancels
before riding. Quiet/combined12/12 ride, original/restored control0/12; restoring
weapons or other requests preserves12/12. No arrivals are expected when all
locomotion is disabled. This is a command interaction proof, not intelligent
long-trip competence. Actual Native code treats effective motion>1e-9 as moving.
Frozen has deterministic learned residuals; Gaussian std.35 is only ModeLearn.

Current next implementation is two isolated, default-off proposals. Review and
integrate narrow patches without overwriting adjacent work:

- `external-inference-development/external-inference-proposal.patch`: explicit
  external-only Learner/Compute capability removes roughly2.45GiB of unused
  online/target/Frozen CPU weights from tool bridges; prohibit training, normal
  GPU fallback, weights/checkpoint access. Prove normal-player defaults and exact
  native/annotation behavior parity. No shared change/build has occurred yet.
- `idle-output-development`: preserve4 controls/21 requests but define a
  versioned radial body idle basin after stochastic sampling, with matched
  inverse target encoding. Radius0 must be exact legacy. Intended prototype
  radius1.3 gives a wide idle basin relative to Learn noise; that tail math does
  not explain noise in Frozen (there is none). Default player stays radius0.
  Do not change simulation mount rules or inject Mount-specific assistance.
  Keep ordinary corpus/annotation Frame labels in legacy radial-latent encoding;
  convert copied training targets in memory and explicitly bind checkpoint graph,
  source/annotation provenance and evaluation decoder. Teacher ordinary jobs
  remain legacy. Route coordination remains learned and separately measured.

The standalone delayed-cue memory fixture draft is source-ready but uncompiled
in `memory-fixture-development`; team10/11 drafts remain isolated/unqualified.
Keep these distinct from the current qualified runtime. Root owns coordinated
one-job builds. Current tracker server session77328 serves port56971, and the
five-minute wake automation remains active until16:08UTC. Usage at the last check
was81% remaining. Continue within the original12-hour window; no early handoff
or automatic activation/architecture promotion is authorized by these receipts.

## Continuation: v7 frozen and native parity (10:00 UTC)

Both narrow v7 implementations are now merged and frozen in `runtime-v7`.
Full `qualification/slim-idle-v7-r2` passed four CPU contracts, codec, 90,502
growth GPU checks plus boundary cases, legacy GPU and readout-feature checks,
and both native Teacher references. The earlier r1 failed with Windows stack
overflow in a new test fixture, before policy work. Two inline ModelWeights
variants reserved 2,028,808 stack bytes against the executable's 1,048,576-byte
stack reserve. Heap-owning those test fixtures fixed the demonstrated cause;
all assertions remain enabled. Preserve the diagnosis and failed receipt.

`external-inference-qualification-r1/run-r1` is finishing strict default-zero
native parity. The fresh v6 and v7 saved-bank evaluations match every one of
36 native signatures/head traces/physical identities/outcomes and all eight
combat retention outcomes after only asserted observer and timing differences.
The v7 evaluation peaked at 273,928,192 working-set bytes and its first Session
initialized in 0.0018396 seconds. Teacher20 passed exact native and Frame-payload
parity. Annotation20 is finalizing; do not admit positive-radius jobs until the
supervisor's complete proof passes. No policy mismatch may be waived.

Next is a fixed-weight two-bank idle-radius matrix, source425d43bfe69c70a8 and
Teacher1024post9c71b518cdb6286b, radii0/0.1/0.3/1.3, identical36+8 cases.
Positive jobs use schema v2 with explicit motor treatment; zero controls retain
v1 and absent option fields. Old v6 must reject the exact positive v2 job before
creating output. Matrix controller review found a post-Popen receipt-failure
ownership gap; the preparer must fix and test draining before native GO. After
full default-zero parity, run conservative sequential zero controls first, then
separately approve positives using measured memory plus margin. No models are
written by this matrix. Body and Route blockers remain separate.

The canonical COMBAT_AI contract now documents radial idle decoding, matched
inverse targets, legacy stored labels and versioned experimental checkpoints.
An independent read-only review is tracing whether D4 insertion preserves the
original Archer computation and why combat is lost while objective skills
improve. Keep architecture/activation promotion gated on functional learning.
Current usage is78% remaining; deadline16:08UTC is unchanged.

## Continuation: annotated wire repair and controlled forgetting test (10:18 UTC)

The final v7 aggregate parity failed strict raw AnnotatedFrame payload equality.
All4,800 original Frame prefixes, sampled actions and recurrent digests match.
Frozen-v6 compiler/layout assertions prove every differing byte is within the
four-byte implicit gap at25188..25191, before native_choice_tick, in25280-byte
records. A fresh v6 self-repeat reproduces its original complete payload exactly;
this is a demonstrated version-sensitive padding difference, not demonstrated
within-v6 nondeterminism. Keep the failed v7 aggregate and STOP. The new native
writer names that same slot wire_reserved, zeroes it in a private record copy and
declares the contract in authenticated metadata. The reader retains historical
v1 arbitrary padding but rejects a declared canonical nonzero word. New codec
tests exercise poisoned words, exact payloads, immutable callers and rehashed
legacy/negative fixtures. Future v8 proof must compare against a legacy COPY
with only this compiled gap zeroed and require two fresh v8 payloads exact.

The normal one-job v8 build is pending in execsession35272, PowerShellPID69392,
storage prepare childPID69328. Storage's fence cleared10:02:45, but three prepare
clients subsequently performed substantial state/runtime I/O. Storage is measuring
the boundary; do not pile on prepare retries or stop pending clients. Other
pending clients include the corpus registration and agent cleanup13064. Root is
coordinating directly under the human's cross-chat permission. No NN worker is
being stopped or model/runtime relocated.

The source audit excludes linear-D4 insertion as the demonstrated original loss:
identity transfer and the prior16-case proof were exact. That proof used the
original canonical-target input route, however. New36+8 full-route evaluation
already starts Archer at only1/4 foundation rounds and0/4 contacts. Retention
training copies original complete observed packets; it matches the new route,
not the old canonical distribution or learner-visited states. Do not call the
old source universally competent or conflate this distribution change with
subsequent forgetting.

The first32 growth updates already lose limited foundation behavior with D1/L1
frozen. The adapt-heads mask28 also trains D4; mask24 holds D4 identity and trains
only real heads/query. Prior winners also used aim-only look weight4, while
growth's default is full-head mixed-task look weight1. Native v8 now exposes
training_options.look_loss_weight with strict schema-v3 jobs, finite0<weight<=128,
actual GPU option assignment and effective-objective receipts. Defaults stay1;
evaluation rejects this unused setting. CPU guards cover schema/type/range and
unknown-key failures. The next prepared diagnostic is a matched four-arm2x2:
mask24/28 by look1/4, same original parent, replay370031,32 updates, no CPU fit,
radius0 and identical36+8. Explicit schema3 prevents older tools ignoring it.
Adam's normalization means this is objective weighting, not a4x rate claim.

The ownership-safe body matrix r2 is prepared/tested but has launched no native
job. Rebind a new r3 to actual v8 freeze after full native/data proof. A separate
protocol_v3 Python adapter is being implemented without editing pinned legacy
helpers; it must recognize v2 motor checkpoint parents and validate motor/label
and objective contracts while retaining all existing checks. Team and memory
native drafts remain uncompiled. The deadline and staged architecture goal stay
unchanged; no activation sweep is admitted by preparation alone.

## Continuation: v8 fully qualified (10:33 UTC)

Storage isolated duplicate UI playtest-cache hydration, completed one verified
owner and released the normal adapter boundary. Root's initial pending build
exited before compilation with Destination changed while restoring; preserve it
as storage infrastructure evidence. The sole retry, log
20261122-102050-311-b69ed4aa, compiled7 inputs/linked3 and passed. V8 qualification
canonical-annotations-v8-r1 passed all CPU, codec, growth/legacy GPU and native
Teacher checks. Frozen runtime-v8 has817 source/asset members and9 exes; config
SHA2eb91381cd161c2f332abba11de9ad01ee946389eae7b8ca8befa17cae48f0dd,
manifestSHAd1ac699aab9e8415b76c3fad432073b4bee616f540cab797ef58975c6653895e.

The complete five-job native/data supervisor finished exit0. Proof
external-inference-qualification-r1/v8-run-r1/results.json SHA
6474166f8acb0d3b4e7249fd74e1837f7894daec38e2009528f5070240a31d27
passes36+8 full native parity, Teacher20 raw Frame payload, canonical learner20
payload versus the proven legacy COPY, and two fresh v8 raw-payload repeats.
No old file was modified and old raw-v6 equality is explicitly not claimed.
All children drained. Training may now be admitted after its own controller
review; no training was launched by the parity proof itself.

To avoid idle GPU during the independent writer repair, root made a narrow
scope refinement: revision-r3-policy-only of the V7 body matrix uses the already
passed native36+8 proof, explicitly pins/acknowledges the failed raw ANN aggregate,
and forbids training/corpora/fits/exports/Cstate. It never asserts full V7 parity.
The reviewed controls GO is go-controls.json SHA
85dc9ebb234e4e0e3dc4975bb1f96aa9efeab012f90dbaeadf1a8855a4743372;
only old-v6 rejection and two sequential4GiB zero controls are currently admitted.
Positive6 evaluations still require separate measured-memory GO.

New tools/activation_growth/protocol_v3.py preserves pinned legacy checks while
supporting v2 motor parents and explicit v3 loss objectives;79 Python checks
passed. The four-arm freeze/look supervisor is preparing against actual V8 and
full proof. First run mask28/look1 as a historical-prefix control, then root
reviews its exact32-loss/weight/replay evidence before admitting the other3.

The standalone delayed-cue sources now live in tools/typed_memory_fixture* and
have a separate compiled target. They use the slim bridge and explicit motor
options with legacy stored body labels; they are not one of V8's nine qualified
exes. Its owner is preparing pure and native fixture-control qualification; no
memory-learning or all-class native solvability claim is made. Team drafts are
still isolated. Tracker server was restarted as owned session65429, same URL
http://127.0.0.1:56971/, and can now show simultaneous batches. Deadline16:08UTC
and the functional-learning gate remain unchanged.

## Continuation: output isolation and telemetry hardening (11:15 UTC)

The four-arm32-update factorial is complete under
diagnosis/archer-d4-retention-audit-v7/supervisor-v8-r4-no-native-poll.
Control mask28/look1 exactly reproduced historical bankd36fce67cc581b94, all32
losses, replay menus/delivered coverage and optimizer snapshots. All four arms
score0/36 and zero damage in both combat suites. Both mask24 arms preserve
literal identity D4 and all its optimizer/features/clocks; freezing D4 reduces
pitch-limit observations but does not restore hits. Look4 changes only the two
look rows when D4 is frozen, and broadly changes D4/downstream maps when it is
trainable. Neither treatment alone solves the bounded early-loss screen.
Training32 takes12.3..13.2seconds, total children53..55seconds; peak0.87GiB.
Root approved the remaining3 at2GiB/worker, max3/global3. All children drained.
Next preparation is six fixed-weight output-block restorations from mask24/look1:
control; restore look rows0/1; body rows2/3; requests4..24; query; all action/query.
Core/D4/critic stay exact. All-restored must equal original-grown bank88412221c42c5fbc.
No new lesion bank or native run is admitted until Root reviews that plan.

The fixed-weight idle matrix now has8 valid logical results. The final original
Teacher1.3 attempt failed on native JSON publication after29 completed episodes;
it is incomplete/unscored. A new no-live-native-polling single-arm rerun completed
and is explicitly linked with7 original receipts in
diagnosis/body-idle-evaluation-v7/revision-r4-no-native-poll/combined.
Teacher1024 radii0.1/0.3/1.3 all score21/36 versus20 at0: LongMount4/4,104.995m
mounted travel,4/4 arrivals and4/4 navigation. Capture falls4->2, cover1->0 and
Near arrivals4->0. Retention damage/shots remain exact. Source A positives score
1/36 versus3, mount stationary and lose navigation. Positive radii share aggregate
outcomes, not bitwise trajectories/heads/signatures. No universal best radius or
policy is selected. The new motor needs matching adaptation.

Actual body labels are rare but nonzero:8/8640 original micro,0/1280 retention,
8/4800 Teacher20 correction; peak physical radius0.7. Original shuffled32 delivery
includes6 nonzero presentations/1024 rows; Teacher correction1024 includes94/32768.
Thus positive-radius training is not mathematically redundant. Preserve the
authenticated available/delivered census in body-target-audit-v2-delivered.json.

Actual Windows probes on the managed exFAT SSD reproduce error5 when replacing
an open snapshot, even with FILE_SHARE_DELETE. The original failing handle is
unknown. The first reader-only fix was insufficient and its failed probe remains.
New shared_json.py (SHAc99f7869047488d2815ef4f48cd64923b0d9035ee46d46021f2e9898737d8408)
requests best sharing and publishes mutable snapshots with250ms deferral only for
known Windows replacement contention. Invalid JSON/write/unrelated errors remain
fatal; critical publication retries30seconds then raises. New supervisors and
tracker no longer open live native progress files. V8 experiments retain their
frozen runtime and use that no-reader protocol. Deferred mutable supervisor
progress never aborts a healthy child; critical launch receipts still drain.

Root also hardened the native lab: optional progress/collection snapshots defer
on those known replace errors, final evidence/checkpoints remain mandatory,
and telemetry counters are explicit. CPU contract holds a reader3250ms, checks
old complete/deferred snapshots, recovery, critical retry beyond old3seconds and
unrelated-error propagation. Full telemetry-v9-r1 qualification passed. Frozen
runtime-v9 configSHA17bc85a53d2b9797b36e79441a5ed557c7ee0134694e84a064034ca4c7779a5f,
manifestSHAd9648b0a8c9308d44a967a19b155b5ab57d2353ca3dc02ad2a338db805509a65.
The two-job induced-contention native proof is active under
diagnosis/telemetry-contention-v9-r1 (supervisorPID54128). Each deliberately holds
its own progress reader6seconds, requires snapshots_deferred>0 and exact V8
physical/signature or canonicalANN payload parity. Root reviewed source94364a...
and plan422858...; GO22e8b37c44d29d6604eee1880cf43214203e56936a6e3e4c6d7a4ef47e71a152.
Do not claim native hardening qualified until its actual proof passes.

Memory pure6groups passed but first physical prefix failed before World creation:
an unused home(-16,-20) lies25.653m from origin beyond radius24. All11 successors
cancelled, no policy score/refs. Root moved only unused homes to y=-12, added
native-metric margin tests and recipe metadata, and is rebuilding the separate
memory target in session28469. Its owner prepares a fresh standalone freeze,
pure7group proof and new physical plan/prefix names. No shared growth runtime
or player changed. Teacher/idle/wrong-first pair qualification is still pending.

Storage provided a quiet SSD window10:59:51..11:09:51, then resumed only two owned
read-only verifiers at BelowNormal; no further archive/hydration starts planned.
C free is about220.8GiB. Tracker owned session12800 serves the same port56971 and
consumes supervisor snapshots only. Continue until16:08UTC, preserving all
failures, model paths and the original architecture/activation objective.

### 2026-11-22 11:55 UTC: resume Dense4 comparisons after causal aim control

The six output-restoration controls have completed. Starting from the same
32-update mask24/look1 bank, restoring only LOOK rows0/1 recovers 13 hits from
45 attempts and 282.604 damage in the four stationary foundation cases, compared
with zero hits/damage before restoration. Body-only, request-only and query-only
restorations do not recover hits. Earlier core/Dense4 bytes and critic bytes are
verified unchanged. Moving contacts remain unsuccessful in every arm. This is
a bounded causal localization of stationary aiming loss, not a complete fix.

Root is integrating a LAB-only immutable real-head row freeze, default0, with
actual GPU gradient/state tests, strict job-v4 parsing and a CPU-fit overlap
guard. Frozen LOOK still contributes loss and backward gradients. The first
scientific control must reproduce the completed look-only-restored bank after
the exact same 32 updates, with no CPU fit. Then resume actual Dense4 activation
comparisons using matched per-role parents, replay, data and accepted updates.
Do not describe the old linear/mixed pilots as an established optimum, or expand
more memory infrastructure ahead of these activation experiments.

The native telemetry contention proof now passes in
diagnosis/telemetry-contention-v9-r2/results.json: deliberately held six-second
readers defer optional snapshots while native outcomes and canonical annotation
payloads remain exact. Mandatory results/checkpoints remain required. The failed
first supervisor's launch-path collision is preserved and was corrected before
the valid repeated annotation proof.

Memory fixture physical controls passed for all three additional headings.
The subsequent bounded Teacher collection completed 64/64 jobs, producing 32
authenticated TRAIN corpora and 7,680 frames; every corpus passed native reader
validation and correct first-Use/pair/live guards. Entry point is
memory-teacher-corpus-r1-20261122/collection-index.json. This is Teacher data,
not a learned recurrent-memory model. Its collector has drained all children.
The user checked in and specifically asked for the next Dense4 optimum; preserve
the original 16:08 UTC work deadline and prioritize measured activation results.

### 2026-11-22 12:15 UTC: exact look protection proven; three-arm smoke next

Frozen runtime-v10 passed all required numeric/codec/legacy/native Teacher
qualification. Its default0 32-update control exactly reproduces the earlier
100,196,768-byte mask24/look1 bank. Its frozen LOOK32 control exactly reproduces
the entire look-only-restored bank, not merely the selected rows. Actual row
coefficient/moment/average observers stay equal and query optimizer state matches.

The original supervisor failed its final native-report equality because two
retention revision fields differ: the trained model is revision33 after32updates,
while the restored weight-only evaluate job is revision1. That failure is
preserved. Root's separate completed-output review asserts those precise modes,
counters and paths before comparing every other physical/identity/policy-signature
field exactly, apart from the previously declared execution timings. Both native
children exited0; no rerun or stored-report normalization occurred. Admitted proof:
look-freeze-control-r1/run-r1/qualification-review.json, SHA
c5f6b4dc52640eee4d392096ee424ba10b7f94ead9a306dcb759f0111c148ed0.

Next run three Archer512 smoke arms: linear/look1, mixed/look1, linear/look16,
with fixed D1/L1, mask28, frozen LOOK rows0/1, no CPU fit and continuous256+256
optimizer phases. Use the existing qualified body idle radius0.1 consistently,
declaring its decoder intervention from the original radius0 parent. This is a
necessary shared treatment: earlier causal controls showed tiny continuous body
residuals block mounting at radius0. Existing native code retargets only copied
training labels through the declared inverse; immutable corpus bytes stay legacy.
The256 phase receipt lacks native objective provenance, so bind it externally
to the exact trainer job/result, phase row observers and checkpoint SHA. Final512
records the objective natively. Preserve those distinct evidence claims.

### 2026-11-22 12:47 UTC: corrected512 smoke completes; wider grid not admitted

R1's training-only evaluation partition was fixed in a fresh R2 plan. A native
zero-update training-mode preflight now exercises the complete late path before
spending512 updates. It passed without model writes. R2 then ran all three
trainers concurrently, each completing512 accepted updates,16,384 supervised
rows and both committed checkpoints. Training phase times were241.31–241.76s;
actual peak working sets were approximately1.02GB. The1.5GiB per-child reservation
and2GiB reserve enabled three jobs, replacing R1's overly conservative4GiB.

All three final evaluations reached9/36 micro successes from0/36 at U0. Route
and MountNear each passed4/4. The extra success was CaptureBait for linear/look1,
FocusSupport for linear/look16, and DefendPost for mixed/look1. Every U256 and
U512 arm had zero foundation/contact hits and damage. The original linear U0
had8hits/163.333damage; mixed U0 had2hits/45.417damage. Stronger look loss16 did
not preserve native shooting. No Dense4 composition wins admission, and the
five-profile/six-class expansion is deferred. Evidence is
dense4-smoke-v10-r2/comparison-final.json and its completed native receipts.

Next isolate feature drift with matched512 mask24 controls: D4 and LOOK stay
fixed while body/request/query weights learn. Run linear/look1 and mixed/look1
with the same native preflight, motor, data, replay and evaluation contexts.
Separately qualify the read-only CPU activation observer and compare stored
Teacher-input look errors with completed closed-loop native steering errors.
Do not infer a supervised learning or phase defect solely from zero native hits.
The independent six-role census found no offered-mask/pointer corruption across
59,520 TRAIN rows; mounting remains sparse: only4 distinct positive cases each
for Mount/Dismount, giving16 scheduled presentations each by512 updates.
