# Isolated activation-growth orchestration

These Python tools prepare and measure the six independent class banks with a
common architecture and activation allocation. They do not install a policy into
the player game, alter an existing winning bank, create app automations, or build
native code. Native growth training requires explicit numerical, fixture and
positive-learning qualification. `qualification_bootstrap.py` performs the
separately authorized numeric/ABI/teacher checks; its receipt does **not** satisfy
the positive-learning gate.

## Entry points

Run from the repository root, using Python without bytecode output:

```powershell
python -B -m tools.activation_growth.controller --plan PATH_TO_PLAN.json
python -B -m tools.activation_growth.controller --plan PATH_TO_PLAN.json --execute
```

The first command prints the bounded stage plan and starts no native process.
The second waits for its input manifests and qualifications. Start it only after
the root coordinator approves its concrete plan. A background launch must use a
hidden window and retain its exact arguments, PID and log paths in a launch
receipt. The tools themselves create no recurring app wake-ups.

`run_teacher_batch.py` is the separate oracle/corpus launcher. The qualification
bootstrap has a fixed test sequence and cannot substitute for a resumable teacher
batch. The adapter reuses `Runner`'s coordinator lease, thread pool, STOP/HOLD,
atomic IO and owned-child draining; it accepts only `qualify` and TRAIN `collect`.
It never launches training or the growth controller.

```powershell
python -B -m tools.activation_growth.run_teacher_batch --plan out/activation-growth-study-20261122/plans/recipe-v3/oracle-plan.json --runtime out/activation-growth-study-20261122/runtime-v3/runtime-config.json --output out/activation-growth-study-20261122/teacher-batches/runtime-v3-oracle --workers 2
```

This performs read-only preflight. Add `--execute` for an authorized batch.
`--roles 1 --partition train` selects an explicit subset without altering jobs;
use a separate launcher output for a different subset admission. Collection uses
`corpus-plan.json` and additionally requires `--oracle-receipts PATH/receipts`:
exact cases, role, assets, recipe revision and executable must match one solved
launcher-owned oracle proof. A four-case regression proof cannot admit a
36-case corpus; runtime-v2 proofs cannot be adopted as runtime-v3 proofs.

The plan explicitly binds the runtime configuration path, which pins executable,
adjacent DLLs and frozen source/archive proof. A future runtime requires a new
immutable plan. `required_recipe_schema`, optional `required_recipe_fields`, and
`required_recipe_fields_by_scenario` state the expected physical recipe. For the
mixed cover fix, only `cover-reacquire` overrides `schema` to
`typed-microarena-physical-v3-cover-arrival-los`; other cases retain
`typed-microarena-physical-v2`. Unexpected recipe revision fields fail closed
until explicitly declared in a new plan.

Workers default to1 and may be1,2 or3; aggregate native cap remains3. Each
serialized launch reserves3GiB per oracle child or4GiB per collection child,
plus2GiB physical memory, accounting for active children that have not yet
allocated their full allowance. The shared commit-headroom gate also applies.
`--workers 2` therefore permits two only when memory actually allows them.

Admission/jobs remain immutable. Process sidecars and completed receipts retain
exact command, PID, exit, Windows child elapsed/CPU time, peak working set, log,
result and input/runtime SHA identities. Identical completions resume without
changing receipt bytes. External results without owned exit evidence and
interrupted outputs require review rather than automatic adoption or rerun.
Logging/input faults abort queues and drain owned children. Native exit2 remains
completed-unsolved fixture evidence with no policy score; exit1 remains an
infrastructure/admission fault. Launcher exit0 means all solved,2 completed-
unsolved,3 deadline/STOP wrap,1 a fault.

Collected corpora receive independent SHA identities, metadata/header FNV and
ABI agreement, and checks of every TRAIN frame's class/episode/scenario/seed/
layout/cadence. Native `read_corpus` still verifies full payload FNV before any
training. Final teacher metadata never becomes a training corpus.

```powershell
$env:GROWTH_TEST_ROOT = Join-Path (Get-Location).Path 'out/activation-growth-study-20261122/python-test-fixtures'
python -B -m unittest tools.activation_growth.test_growth -v
```

Tests are CPU/source tests, including real Windows handle-lock and publication
failure cases. Their disposable fixtures must remain under the managed task
directory until moved to an owned manual-delete holding directory at handoff.

## Immutable controller plan

Plan schema: `activation-growth-controller-plan-v1`. Required fields:

| Field | Meaning |
|---|---|
| `output_root` | Existing official managed SSD task alias |
| `control_root` | Shared experiment control directory |
| `deadline_utc` | Absolute timezone-bearing deadline; overnight authorization ends at `2026-11-22T16:08:40Z` |
| `workers` | Integer 1 through 3, aggregate native cap remains 3 |
| `runtime_config` or `runtime_configs` | One runtime manifest or mapping keyed by the three graph IDs |
| `corpus_plan` | Exact immutable train/selection/final manifest |
| `qualification_by_graph` | Mapping of each graph ID to qualified JSON |
| `parents_qualified` | `qualified-growth-parents-v1` six-class reproduced-bank receipt |
| `recipes` | Mapping from graph ID to a bounded schedule/readout recipe |
| `coarse_budget`, `local_budget`, `joint_budget` | Optional candidate bounds; coarse defaults17 for D4 and16 for D2/3, local/joint default4 |
| `retain_original_aim_corpora` | Optional true to pin the four exact original same-class TRAIN pools |
| `joint_layers` | Optional final joint treatment layers, defaults `D2,D3,D4` |
| `allow_dense1_joint_treatment` | Required true if final joint treatment includes D1 |
| `joint_recipe` | Optional bounded schedule override for final joint phases |

Do not change a plan or an admitted manifest in place to resume. Progress stores
their identities and the Python program pins; a revision needs a reviewed
revision receipt, retained old bytes and an explicit recovery plan. Existing
completed receipts are read and revalidated without rewriting their bytes.

Runtime manifest fields include `executable:{path,bytes,sha256}`, `assets`,
`runtime_root`, `state_root`, `seed`, `source_pins:[{path,bytes,sha256},...]`,
`maximum_updates_per_job`, `retention` and optional readout settings. `state_root`
must be an officially registered ordinary-C child inside `runtime_root` even
when the screening jobs do not export weights. Export occurs only for winning
six-class banks; all other evidence goes to `output_root`.
Checkpoint directories use `g-` plus the first20 SHA-256 hex digits of the full
immutable job ID. The full ID remains in the job/checkpoint provenance. Before
any job admission, Python checks the final and pending bank/receipt paths against
a conservative240 UTF-16-character ceiling; an overly long registered C root
fails before export. This does not create a new state directory during preflight.

`replay_seed` is an optional unsigned32-bit integer, default0. Zero keeps original
episode order; the new runtime shuffles whole TRAIN episodes using
`std::mt19937(replay_seed + 983 * role)` for nonzero values, before supervised
windows and readout-cache selection. The seed is in the native job, job identity,
checkpoint leaf identity and selection context. Every candidate in a replicate
must match parent banks, data, coefficient seed, replay seed and training recipe.
Selection contexts also keep the executable and evaluation cases matched.

`controller.optimization_order_pair(config, [seedA, seedB])` prepares two copies
of a config with distinct replay seeds; it starts nothing and bypasses no
qualification. Use it for paired finalist optimization-order confirmation.
Such a pair is **not** two independent initializations: graph1 copies all parent
coefficients and inserts identity Dense4; same-graph joint refinement copies
every coefficient. Changing `seed` alone changes neither actual starting bank.
When adding LSTM2/3 it controls only new coefficients. Genuine independent
initialization confirmation requires independently trained qualified source
parents. Native `replication_semantics` reports these distinctions, and Python
checks them against the requested seed/replay order and parent receipt. A frozen
runtime without this report can only support replay_seed0; requesting a nonzero
order from it fails validation instead of claiming replication.

Source pins should include the actual lab/backend/fixture sources and headers,
`CMakeLists.txt`, `cmake/TypedGrowthLab.cmake`, build wrappers and the successful
build receipt. For the opt-in native target, that receipt must say
`typed_growth_lab=true`, `client=false`, target
`curved_typed_growth_qualification`; these correspond to
`tools/build.ps1 -CoreOnly -TypedGrowthLab -Jobs1 ... -NoInstall`.

A schedule is an array of objects such as
`{"name":"adapt-new","updates":16,"freeze_dense1":true}` followed by
`{"name":"joint","updates":48,"freeze_dense1":true}`. These are examples,
not an approved budget. An optional `trainable_matrix_mask` is constrained by
`freeze_dense1` after the override. Python independently derives the expected
mask and checks frozen weights, moments, EMA, feature state and counters. A
single native process runs the schedule so optimizer state survives unfreezing.
Parent-bank loading is a declared weight-only transfer with fresh optimizer
state. CPU output fitting occurs after the final GPU phase.

## Corpus and qualification manifests

The corpus plan contains `partitions` and `case_definitions`. Partition shape:

```json
{
  "partitions": {
    "train": {"corpora_by_role": {"0": [{"binary": {"path": "...", "bytes": 1, "sha256": "..."}, "metadata": {"path": "...", "bytes": 1, "sha256": "..."}}]}},
    "selection": {"cases_by_role": {"0": [{"scenario": "mount-near", "seed": 1074111855, "layout": 4, "horizon_seconds": 24}]}},
    "final-holdout": {"cases_by_role": {"0": [{"scenario": "mount-near", "seed": 2147853679, "layout": 8, "horizon_seconds": 24}]}}
  }
}
```

All six role keys0,1,2,3,5,6 are required in a real manifest. This abbreviated
shape is not executable input. TRAIN seeds occupy namespace0/layout0..3,
selection1/layout4..7 and final2/layout8..11 (`seed >> 30`). TRAIN metadata must
describe passed native-teacher episodes of the same class, each at least32
rows, with no incoming-memory labels. Duplicate seed/scenario/layout identities
are rejected even if episode numbers differ. `navigation-raw` remains a
separate diagnostic arm; its current assistance intervention is not observable
to the policy, so it cannot enter the strategic training or main selection set.

Optional `retention_corpora_by_role` uses the same binary/metadata pin shape.
The native reader admits only the first four TRAIN episodes of each original
pool, never its held-out rows; the report must prove `held_out_rows_used=0`.
These full observed packets differ from the old canonical-focus projection.
Initial raw and canonical retention controls are separate diagnostics.

Qualification schema: `typed-growth-qualification-v1`, with `passed:true`,
`executable_sha256`, `supported_graphs`, `checks`, `learning_pilot`,
`qualified_cases` (or `case_qualifications`) and `evidence` pins. Required checks
are `cpu_gpu_forward`, `finite_difference`, `freeze_state`, `readout_features`,
`partition_isolation`, `transfer_same_class`. Every production evaluation case
must match an oracle-passed **role/scenario/seed/layout/split** record. Merely
listing a scenario or setting `passed:true` does not qualify it.
`learning_pilot.passed:true` is additionally required before a composition
sweep. A native teacher-solvability receipt alone cannot supply that claim.

Task definitions use `id` equal to a scenario, `roles`, `success_floor`, and
`performance:{kind,path,direction}`. `kind` is `metric` or
`remaining_time_fraction`; a latency rule needs an actual physical event time
for passed episodes. Optional `role_performance` maps role strings to specific
metrics, for example effective healing for Cleric. Old native retention cases
use IDs `retention/foundation` and `retention/contacts`. Scores retain the task
vector and floor deficits, then balanced per-class success/performance;
unmeasured, failed-data or resource outcomes are never synthesized as zeros.

## Search, resume and evidence

Graph IDs are `d1-l1-d4`, `d1-l1-d2-l2-d4`, and
`d1-l1-d2-l2-d3-l3-d4`. Dense1 starts fixed at48/592/0/128/0. Dense4 width384,
Dense2/3 width512; all LSTMs width384 with fixed0.1-second cadence and zero
learned clock parameters. Count order is radial-tanh/split-silu/CReLU/cardioid/
linear. Class4 Catapult is excluded. All candidates share counts across all
six independently initialized/transferred class banks.

Each new layer receives five pure anchors, ten pair midpoints and one matched
historical weighted mixture. D4 also receives the scaled prior Dense1 mix
`[24,296,0,64,0]`, explicitly labeled a transfer hypothesis, for17 total anchors.
It needs its own native measurement and carries no prior performance credit.
Then the search uses measured-anchor interpolation and adjacent
integer transfers. D4 local steps96/48/24/12/6 and D2/3 steps128/64/32/16/8
reach the prior fractional resolution. The full graph then receives finer joint
steps4/4/3,2/2/2,1/1/1 for D2/D3/D4. If D1 is explicitly included, its steps
are6/3/1. Every stage uses bounded candidate counts, deduplicates previously
measured allocations in the same parent context and measures all six classes
before ranking. Interpolating counts does not predict policy outcomes.

Winner export reruns the exact selected protocol with checkpoint output and
requires matching final weight hash and native results. It preserves each
parent and pins the new six banks before the next graph. Initial graph transfer
controls and final-holdout results do not enter distribution selection. Before
final holdout an immutable selection lock pins the chosen bank and ranking.

`growth-progress.json` contains phase/stage/job liveness, actual accepted-update
progress, resource snapshots, actual process CPU time, measured GPU/CPU stage
timings, estimated remaining job budget and a suggested wake interval. ETA is
only a recent-rate estimate; deeper graphs and qualification may change costs.
`growth-ranking.json` contains the currently measured context. Manifests,
receipts, native results, logs and proposal ancestry remain inspectable.

`STOP_NEW_JOBS`, the shared HOLD marker, and the deadline prevent new jobs while
owned active jobs finish at their bounded native boundary. Publication failures
abort the queue before attempting diagnostics, preserve the primary traceback,
write a boundary STOP (SSD then C fallback), and wait for owned children without
killing them. Retries cover only transient Windows access/sharing errors for
three seconds; missing files, invalid JSON and invalid UTF-8 remain errors.

The controller stops after final holdout or the authorized deadline for review.
It does not declare a global optimum or broad competence, publish/install a
policy, or silently replace failed task fixtures, seeds, budgets or parent banks.
