# Paired training of fresh Field archers

This experiment compares the standard Field AdamW fit with the same fit
plus a slow gradient average. It uses the game's existing defaults from
`src/ai/combat_network.hpp`. The first raw gradient initializes the average.
Each later average keeps 98% of the previous value and adds 2% of the new
gradient. Add twice the current average to the raw gradient before the
shared norm limit of 1. Each module starts with a fresh optimizer. During
a fit, the moments and gradient average persist across checkpoints.

The ordinary fitter keeps plain AdamW by default. Use `fit.py --grokfast`
to train with the additional filter. Both produce the same native format.
The game loads only the frozen weights. These settings have no effect on
the earlier autonomous model, the existing player profile or a running game.

## Reproduce a comparison

Use [the managed Field setup](FIELD_POLICY.md) to provision a fresh
registered C state folder `$state`, separate managed evidence folder
`$out`, the isolated Python packages and the native `$lab` executable.
Use a consistent executable throughout. Do not run a second launcher
if that would exceed the repository limit for native experiments.

```powershell
$env:CUBLAS_WORKSPACE_CONFIG = ':4096:8'
$seeds = @(6812347,9801841,7426003,8820743,5541221,4185923,3188071,5974627,8198261,9951119,7421707,1235119)
python -B tools/field/optimizer_pair.py --device cuda --seeds $seeds --lab $lab --models "$state/pairs" --evidence "$out/fit"
if ($LASTEXITCODE) { throw 'Paired fit failed' }
python -B tools/field/optimizer_play.py --exe $lab --models "$state/pairs" --training "$out/fit" --stage "$state/run" --evidence "$out/battles" --protocol "$out/fit/protocol.json"
if ($LASTEXITCODE) { throw 'Native evaluation failed' }
python -B tools/field/optimizer_report.py --models "$state/pairs" --training "$out/fit" --worlds "$out/battles" --protocol "$out/fit/protocol.json" --output "$out/comparison"
```

The final command rechecks the compressed raw rows and writes an offline
HTML explorer, CSV and JSON. Choose a new output path each time. A partial
report requires `--partial` and includes only complete pairs. The native
program uses one process with independent range rounds in up to four
threads. It does not perform training or run more than one lab at once.

## What stays fixed

- `make_model()` initializes each archer from a fresh seed. The architecture
  starts its residual layers at zero. Five other untrained banks satisfy
  the roster format. Only the archer is evaluated. No saved weights,
  scripted controls or native matches enter this fit.
- The two models start as independent copies. Native serialization checks
  both step-zero SHA-256 values against the original. The trainer samples
  a single minibatch, feeds those exact tensors to both arms, then draws
  the next one. It alternates update order. Lesson generation has a
  separate seed, held fixed across initializations.
- The regular schedule totals 78,850 updates across 19 modules. Both
  arms use batch size 2,048 or 192 history sequences, the same cosine
  learning-rate schedule, labels and losses, and the same validation
  examples. CUDA capture never counts as an update. Optimizer clocks
  must match the expected step count for every learned tensor.
- Checkpoints at 0, 1, 3, 10, 25, 50, 75 and 100 percent combine the
  same fraction of each module's training. No optimizer reset or
  best-checkpoint selection occurs between measurements. The curve
  samples a much finer interval early in training.
- The native evaluation uses 16 matched physical starts in each of eight
  lanes on the selection partition. Every arm must preserve raw starting
  poses, actor slots, recurrent continuity and bank identity. The strict
  checks on teacher use, weight updates and missing decisions still apply.
  The final playtest test partition remains separate.

## Read the evidence

The primary outcome is physical projectile hits per round at full budget,
averaged over the same lanes for each starting archer. Every round stays
in the denominator, including rounds with no launches. Also compare
damage, firing frequency, accuracy among resolved arrows, rounds with a
hit, and the integral of the hit curve over training. A stronger fit on
synthetic examples can still affect the native decision to fire.

The lateral motion lane is a diagnostic of random as well as trained
pilots. A conflicting command can prevent the imposed stick from moving
the body. The dedicated `-motionaudit` run reports such cases and includes
them in the totals. The normal sidestep skill test rejects a pilot with
insufficient travel. Report numerically flagged snapshots even if none of
the sampled decisions changed. Keep them out of a playtest promotion.

The paired interval resamples whole initializations, keeping both arms of
each pair together. Shared examples and starts restrict the conclusion to
this curriculum. Sampled GPU event timings cover the optimizer updates.
For an independent wall-time check run the regular fitter separately in
both orders. Match the archer's nominal seed by passing `--seed` equal to
its initialization seed minus 1009, plus `--roles 1 --deterministic
--bow-practice steady --data-seed 5911712`. Add `--grokfast` to one arm.
Verify the exported bytes against the matching full-budget snapshots.

For a follow-up use `optimizer_swap.py` to copy one module at a time
between arms of the same initialization, then `optimizer_intervention.py`
to replay the two selected lanes with the same actor poses and trace
checks. A swap is diagnostic. It never alters either study arm or the
installed roster.

## Optional follow-up fights

After the comparison has passed its replay checks, freeze its 25% and
100% checkpoints. Use the same executable and installed scripts across
all fights. The duel runner writes its plan before starting the first
fight. Repeating the report with `--duels` checks the compressed fights,
controllers, checkpoint hashes, starting poses and totals. If the first
report included an optional `--timing` file, include it again.

```powershell
python -B tools/field/optimizer_duels.py --report "$out/comparison.json" --exe $lab --training "$out/fit" --models "$state/pairs" --stage "$state/duel-stage" --evidence "$out/duels"
if ($LASTEXITCODE) { throw 'Duel comparison failed' }
python -B tools/field/optimizer_report.py --models "$state/pairs" --training "$out/fit" --worlds "$out/battles" --protocol "$out/fit/protocol.json" --duels "$out/duels" --output "$out/comparison-with-fights"
```

These one-on-one fights deliberately include a balanced rotation of all
six opponents in addition to the archer mirror match. Each opponent uses
the installed Lua policy. Reverse starts change the spawn order, so the
reader identifies the pilot by team and independently checks each body
against its original spawn slot. Treat the follow-up as exploratory.
The two budgets were selected after seeing the range study.

### Isolate the skill chooser

Use the same binary and Lua assets as the follow-up duels. Copy just
the skill head from the other checkpoint of the same fit in both
directions. Keep the tracking, movement, firing and history parameters
of the recipient. The report validates the changed interval of weights
and the unchanged bytes on both sides of it.

```powershell
python -B tools/field/checkpoint_intervention.py --module skill --training "$out/fit" --models "$state/pairs" --report "$out/comparison.json" --stage "$state/swap-stage" --evidence "$out/skills" --duels "$out/duels" --exe $lab
if ($LASTEXITCODE) { throw 'Skill intervention failed' }
python -B tools/field/optimizer_report.py --models "$state/pairs" --training "$out/fit" --worlds "$out/battles" --protocol "$out/fit/protocol.json" --duels "$out/duels" --skills "$out/skills" --output "$out/experiment"
```

## December 18 archer experiment

The six role banks used in the original Field work were fitted with
AdamW and then refined in native outcome searches. The slow-gradient
filter in the older online learner did not participate in those fits.
The following experiment starts afresh. No existing playtest bank is a
training example or starting point for either arm.

The paired fit and game evaluation used separate, hashed builds. During
the first evaluation the random pilot sometimes counteracted a forced
sideways input. The revised protocol measured physical travel and
retained every case in both arms. All 127 low-motion rounds occurred
before the final checkpoint. The corrected evaluation replayed the
already saved weights on identical poses. It comprised 12 starts in
weight space, two arms, eight budgets, eight lanes and 16 physical
starts per lane, giving 24,576 rounds.

| Measurement | AdamW | AdamW with Grokfast |
|---|---:|---:|
| Total hits at 3% | 12,173 | 14,444 |
| Total hits at 25% | 14,134 | 14,904 |
| Total hits at 100% | 12,894 | 12,566 |
| Final hits per round | 8.395 | 8.181 |
| Scripted duel wins at 25%, out of 576 | 440 | 446 |
| Scripted duel wins at 100%, out of 576 | 401 | 381 |
| Full fit with the earlier chooser, out of 576 | 415 | 434 |
| Earlier fit with the full chooser, out of 576 | 390 | 383 |

The final paired difference was −0.214 hits per round, with six
initializations ahead and six behind. The 95% paired bootstrap interval
ran from −0.937 to +0.529. Four filtered final checkpoints exceeded the
native numerical tolerance. None of the sampled decisions changed.
Keeping just the eight pairs that passed at the final checkpoint gives
−0.765 hits per round. This subset is selected by an optimizer-dependent
event and is a sensitivity check. It cannot replace the primary result.

In the extra 2,304 duels and 2,304 reciprocal swaps, the earlier chooser
improved the fully trained filtered archer for all 12 initializations.
The mean time to first damage among damaging fights fell from 3.21 to
1.13 seconds. The later skill lesson rewarded repositioning while newly
camouflaged, even when a safe shot was open. This test isolates a
contribution from the chooser. It does not establish that the gradient
filter generally helps or hurts. Keep the standard fitter as the default
and select checkpoints on actual play.

### Repeat the skill lesson

`optimizer_lesson.py` is a second, exploratory check on the original
v22 archer banks. It requires the original CUDA training environment,
the original Lua opponents and the exact native lab used for the duels.
The trainer reconstructs the chooser from each archived random start,
including separate AdamW moments and gradient filters. It first requires
the **original** practice to reproduce the chooser bytes at all eight
checkpoints. It then changes only the skill practice to `opening`.
The revised practice includes more distant targets and narrows the
conditions for delaying an attack in camouflage.

Use the range-only JSON as the parent and the original duels folder as
the reference. As with the other fits, all mutable model paths must be
under an explicitly registered local state folder. For example, use

```powershell
$lessonArgs = @(
    '--report', "$out/comparison.json", '--training', "$out/fit",
    '--models', "$state/pairs", '--duels', "$out/duels",
    '--fit', "$out/lesson-fit", '--candidates', "$state/lesson-candidates",
    '--stage', "$state/lesson-stage", '--evidence', "$out/lesson-duels",
    '--exe', $lab
)
$env:CUBLAS_WORKSPACE_CONFIG = ':4096:8'
foreach ($action in 'fit', 'play', 'verify') {
    python -B tools/field/optimizer_lesson.py $action @lessonArgs
    if ($LASTEXITCODE) { throw "Skill comparison failed at $action" }
}
python -B tools/field/optimizer_lesson.py verify @lessonArgs --output "$out/updated-comparison"
```

Add `--skills` with the earlier swap directory to include that replay.
The HTML and JSON include the follow-ups. The CSV contains individual
range measurements from the parent comparison.

The restored and revised fits share each seed and optimizer budget.
The two optimizer arms always see the same input tensors and labels
within a lesson. The inputs and labels can differ between lessons.
The intervention preserves every other parameter of the 25% and 100%
recipients and recomputes the wire digest. The verifier reconstructs
each hybrid from its source bytes, checks the native controller and
bank identities and recomputes the results from the compressed fights.
The hybrids do not acquire the original banks' numerical parity marks.

The control replay reproduced all 192 archived skill heads byte for
byte. The following results use another 2,304 physical duels on the same
starts. Each entry counts wins in 576 fights against scripted opponents.

| Training budget | Original AdamW | Revised AdamW | Original Grokfast | Revised Grokfast |
|---|---:|---:|---:|---:|
| 25% | 440 | 452 | 446 | 446 |
| 100% | 401 | 426 | 381 | 413 |

At full training the new lesson helped nine AdamW starts, tied two
and hurt one. It helped ten filtered starts and tied two. The two
revised arms each dealt damage in 540 fights. First damage averaged
1.124 seconds with AdamW and 1.131 seconds with Grokfast in those fights.
Both arms still won more often at 25% than at 100%. Fixing late openings
recovered part of the decline, leaving additional room to improve
late training. The lesson was designed after seeing the original results,
so this is an exploratory intervention on familiar cases.
