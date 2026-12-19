# Activation study pause handoff — November 22, 2026

The human explicitly requested a pause at approximately 13:35 UTC. All actual
experiments and builds have finished; no training/native audit process remains.
All three active helpers stopped or completed their source-only handoffs. The
five-minute `overnight-activation-study` automation is verified PAUSED. Do not
restart work automatically or infer a new deadline from the old 16:08 UTC plan.

## Latest measured result

No next-Dense activation distribution is admitted as a winner. The completed
Archer g1 comparison used Input → D1(768) → LSTM1(384) → D4(384) → output, D1
counts48/592/0/128/0, fixed timing, independent original Archer weights, full
packets, radius0.1, frozen LOOK rows, and continuous256+256 GPU updates.

| Treatment at512 updates | Development successes | Foundation hits / damage | Contacts hits |
| --- | ---: | ---: | ---: |
| Train D4, linear, look loss1 | 9/36 | 0 / 0 | 0 |
| Train D4, mixed96/96/96/48/48, loss1 | 9/36 | 0 / 0 | 0 |
| Train D4, linear, look loss16 | 9/36 | 0 / 0 | 0 |
| Keep D4 fixed, linear, loss1 | 2/36 | 13 / 272.292 | 0 |
| Keep D4 fixed, mixed, loss1 | 0/36 | 4 / 88.542 | 0 |

The original linear U0 baseline had8 foundation hits/163.333 damage and0/36
development successes; mixed U0 had2 hits/45.417 damage. Trainable-D4 policies
learned route following and nearby-goal behavior. All four long-route cases
arrived walking, without mounting. This is partial learning with lost aim,
not broad competence or an activation optimum. The wider five-profile/six-role
grid and g2/g3 stages remain deferred.

Evidence is under managed `out/activation-growth-study-20261122`:

- `dense4-smoke-v10-r2/comparison-final.json` and completed receipts: three512
  models, two checkpoints each, all validated. Each training phase total took
  approximately241s concurrently; peak working set was about1.02GB. Reservations
  of1.5GiB per trainer plus2GiB reserve enabled three processes.
- `dense4-fixed512-v10-r1/comparison-final.json`: matched mask24 controls, exact
  frozen D1/L1/D4 state, saved256/512 models. Baseline reuse is explicitly pinned.
- `look-freeze-control-r1/run-r1/qualification-review.json`: exact100,196,768-byte
  default0 and protected-LOOK32 controls. Original checker failure is preserved:
  trained revision33 versus restored-evaluate revision1 were the only non-timing
  report differences. Physical outcomes/signatures and entire banks match.
- `phase-observer-v1/analysis-summary.md`: separately qualified CPU descriptors
  at four fixed TRAIN samples per point. Linear D4 mean output RMS grew
  0.026803→0.102397; loss16 reduced it to0.061144 but native hits still vanished.
  Within-activation phase preservation does not freeze a learned affine layer.
- `aim-error-audit-v1/root-full-result.json` plus `full-validated.json`: actual
  16 TRAIN episodes/1,280 rows per point, with cached-tail/full-reference parity
  exactly zero at the checked rows. Physical mean-axis RMSE: linear U0 .525099,
  U256 .866311, U512 .619007; mixed U0 .364968, U256 .320942, U512 .684552.
  Native closed-loop errors grow more severely. This supports investigating both
  interference and feedback/distribution effects, not a blanket claim that
  Teacher-trajectory fit improved. The separate look16 pilot covers one episode.
- `dense4-smoke-contract-review-r1/REVIEW.md`:59,520 TRAIN rows across six roles
  passed mask/pointer/identity checks. Archer Mount and Dismount each have only
  four distinct positive cases and16 scheduled presentations at512 updates.
- `memory-teacher-corpus-r1-20261122/collection-index.json`:64/64 Teacher jobs,
  32 authenticated TRAIN corpora/7,680 frames; no learned-memory model claim.

R1's training-only `partition: train` jobs completed mathematical updates but
failed the late evaluation guard before final export. Preserve incomplete
reports and their256 snapshots; do not score them as policy failures or resume
their weight-only snapshot as exact optimizer continuation. R2 corrected the
evaluation partition and added a real native zero-update preflight.

## Implementation and unfinished drafts

The qualified frozen training runtime remains `runtime-v10`. Shared source now
also contains the opt-in LAB final-Dense tail-row freeze and its GPU tests. Its
private narrow qualification passed6,778 freeze-suite checks in47.77s at
`qualification/tail-freeze-v11-preflight`. This is backend mechanism evidence,
not qualification of a transformed real model. Full new runtime qualification
and native behavior checks remain outstanding. No experimental player install,
commit, push or publication occurred.

Three linked source-only packages are preserved, not integrated:

1. `d4-protected-look-basis-prototype-v1/MATH_AND_INTEGRATION.md`: reserve the
   final two Linear units as the old LOOK coefficient span; unitary RAM basis
   rebases heads/query. Six-parent algebra/bounds checks passed. The reusable
   header and actual-TRAIN C++ proof remain uncompiled. New post-rebase hashes
   are the frozen baseline; old LOOK/critic coefficient identity is not claimed.
2. `protected-look-native-development/INTEGRATION_NOTES.md`: job-v5,
   checkpoint-v3 training contract, one-time basis warmstart, inheritance guards,
   phase tail observers and contract-bound exports. Patch application checks
   passed, but compilation/tests and integration remain pending.
3. `aim-error-audit-v1/native-look-draft/README.md`: new explicit g1 Teacher LOOK
   Given Model Focus diagnostic and separate retention-only CLI. Old canonical
   guards stay intact. No shared changes/build/native qualification yet. Before
   compiling, use explicit `.get<std::string>()` for its string/FNV comparison,
   matching the fix needed in the CPU audit. The related annotation-sink plan
   is conditional and unimplemented.

The two protected feature channels aim to let most D4 features learn while
preserving existing steering. This is a hypothesis awaiting the real-TRAIN CPU
proof, GPU mechanism integration and matched native baseline/learning tests.
Do not announce it as solved. Current source traces show model/reference focus
agreement640/640 for each inspected bank; this is a bounded observation.

If explicitly resumed, first review these drafts and current dirty source;
qualify the real basis and inherited contract before new model training. A paired
fresh unaided/Teacher-LOOK diagnostic can isolate steering conditional on the
model's own focus. Its eight-World order differs from earlier36+8 runs, so use
its own matched control. Continue using a single coordinated compiler writer
and at most three aggregate native experiments, with managed SSD evidence and
officially registered ordinary-C checkpoint paths.

## Preserved state and housekeeping

Persistent models remain under returned registered C paths in
`C:\Users\aboot\.codex\project-storage\local-state\placeholder-for-new-game\out\nn-canonical-runtime-20261121\out\activation-lab-20261120`.
Keep original parents, selected and diagnostic checkpoints, active legacy paths,
player state, failures and compact evidence. Generated evidence/runtimes use the
managed SSD alias. Re-read `docs/OUTPUT_STORAGE.md` before new generated output.

The read-only tracker can remain available at http://127.0.0.1:56971/; it does
not launch work. Its status is paused. The single unused partial audit runtime
copy (483,328 bytes, freshly matched to the retained valid executable) was moved
without deletion to `out/manual-delete/activation-study-pause-20261122/failed-initial-audit-runtime`.
All useful runtimes, models, source drafts and failure evidence remain in place.
