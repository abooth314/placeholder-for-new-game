# Offline team chat trainer

The trainer learns to rank interpretations of a short chat message using a
snapshot of the conversation. One pretrained [Ettin Encoder 32M](https://huggingface.co/jhu-clsp/ettin-encoder-32m)
and a small scoring head read the message and a candidate interpretation
together. Map aliases and descriptions of interpretation kinds live in
`catalog.json`. Each candidate gets an independent raw logit. The checkpoint
can be tested against a new map or interpretation description without fitting
a map-specific output head. New descriptions still need evaluation.

The game can eventually supply visible bot headings, pings, and sightings as
context. For example, Mira says “heading to BS from Farm” and the match shows
her heading that way. A player can say “follow her” with that cue available.
A message about Mira's cloak with the same movement cue is ordinary chat.
The trainer interprets both. In a future integration, the native match owns
bot assignments and can announce an actual commitment once, then announce a
change if it reroutes. A heading cue describes what allies could see.

## Run it

From the repository root in PowerShell with Python 3.12 on Windows x64:

```powershell
py -3.12 -B tools/team-chat/setup.py --backend cuda
$trainer = ".\out\team-chat\setup\cuda\Scripts\python.exe"
& $trainer -B tools/team-chat/seed.py --out out/team-chat/starter --per-family 112
& $trainer -B tools/team-chat/chat.py validate out/team-chat/starter/train out/team-chat/starter/challenge

& $trainer -B tools/team-chat/chat.py train out/team-chat/starter/train `
  --validation out/team-chat/starter/challenge/coppermere.jsonl out/team-chat/starter/challenge/rimegate.jsonl `
  --out out/team-chat/run-01 --device cuda --epochs 8

& $trainer -B tools/team-chat/chat.py evaluate out/team-chat/starter/challenge/timberline.jsonl `
  --checkpoint out/team-chat/run-01/best.pt --device cpu `
  --report out/team-chat/run-01/timberline.json --errors out/team-chat/run-01/timberline-errors.jsonl

& $trainer -B tools/team-chat/chat.py try "need help at LM" `
  --checkpoint out/team-chat/run-01/best.pt --device auto
```

The installer verifies pinned wheels and model files by SHA-256. The CUDA
wheel takes about 2.9 GB before installation. `setup.py --backend cpu` creates
a smaller CPU-only environment at `out/team-chat/setup/cpu`. All commands use
the same checkpoint format on either device. `--device auto` uses CUDA if
available. Once dependencies and the encoder are present, training and
inference use local files. Keep generated datasets, checkpoints and reports
under `out/team-chat`.

`predict` accepts JSONL files or directories and emits one JSON result per
snapshot. `try --context <file>` replaces the current line in a single
snapshot so you can try follow-ups with the same chat, reports, and cues.

For an interactive window with a running conversation, use the playground
from the repo root with the CUDA trainer environment:

```powershell
& .\out\team-chat\setup\cuda\Scripts\python.exe -B tools/team-chat/playground.py
```

Switch between saved checkpoints, battlegrounds, CPU, and GPU in the window.
The conversation keeps recent messages and preview reports so you can try
follow-ups like `I mean GM` or `nvm`. Load an example for a known starting
context. The Model output tab shows the raw proposals and scores. The
playground reads checkpoint files and keeps its conversation in memory.
`train` accepts multiple paths, interleaves shards, and batches them through
a bounded shuffle buffer. Split validation retains IDs and fingerprints, and
checks that training and validation share no snapshot IDs or scenario groups.
`--holdout-map timberline` is available when both sides of the split are
present in the supplied corpus. Use a separate final test set for model
comparison. `curve.jsonl` records loss, a fixed training sample and validation
scores each epoch. `--keep-every 5` saves additional checkpoints for studying
longer runs. `--init` starts another run from saved weights, with a new
optimizer. `--encoder-lr 0` trains just the scoring head.

## Authoring a corpus

Write one JSON object per UTF-8 line. A row is the exact snapshot visible
when the current line arrives. A longer exchange can supply several rows
with the same `group`, each with its own current line and previous state.
Here is a correction with an unrelated intervening message:

```jsonl
{"schema_version":1,"id":"cp-correction-04-turn3","group":"cp-correction-04","map":"coppermere","message":{"id":"m3","speaker":"You","text":"I mean gm"},"history":[{"id":"m1","speaker":"You","text":"inc lm 5","age_ms":4100},{"id":"m2","speaker":"Sam","text":"brb","age_ms":1800}],"reports":[{"id":"r17","owner":"You","revision":2,"site":"lumber_mill","count":{"min":5,"max":5},"message_id":"m1","age_ms":4100}],"answers":[{"kind":"report.patch","report":"r17","changes":[{"field":"site","op":"set","value":"gold_mine"}]}],"tags":["correction","interleaved"]}
```

- Keep `id` unique across shards. Give variants of one scene the same
  `group`. Keep that group in one split. Preserve the intended ordering of
  earlier messages from oldest to newest. Use stable participant names or IDs
  as `speaker` and report `owner` throughout a snapshot. Report IDs and revisions
  come from the supplied context. Use `message.source` of `bot` for bot chat.
- Each row has at most six previous messages, six active reports, four
  visible cues and sixteen extra participants. A cue has `actor`, `kind`
  (`heading`, `ping`, or `sighting`), `site`, and optional `from_site`.
  Include only information the team could have at send time. `age_ms` is
  measured before the current message. A chat line can be up to 160 UTF-8
  bytes.
- Give one answer per clause. The starter splitter uses sentence
  punctuation followed by whitespace and considers up to four clauses.
  `null` means the clause is unlabeled and is skipped. `no_action` means
  ordinary chat. `inconclusive` means it could be relevant and the context
  leaves a required interpretation or reference unclear. Preserve both
  as intentional labels.
- Use canonical site IDs from the current map and literal count bounds
  `{"min":4,"max":6}`. A report patch can set a site or count, mark the count
  `set_unknown`, or `clear` the count. Order patch entries by field name.
  Leaving count out of the patch preserves the earlier count.
- Use `validate` before training. It flags malformed rows and labels the
  candidate generator cannot represent. A candidate miss on held-out
  data stays in the evaluation denominator. Map aliases and optional
  role/actor fields come from the catalog and the snapshot.

For a Codex-generated shard, give Codex this format and the catalog. Ask
for related examples with different answers. Include indirect phrasing,
short or misspelled messages, same-site reports from different speakers,
multiple reports by one speaker, and the same follow-up with and without an
applicable report. Pair bot movement with both genuine follow requests and
unrelated chat. Include everyday chat, quotes, jokes, playtest comments, and
plans that only apply if a condition occurs. Use separate writers or prompt
families for validation and keep a final set of actual player examples when
available. The starter corpus is synthetic and includes template variations.

Predetermined answers train with hard supervision. For soft distillation, a
row can also carry `teacher` entries such as
`{"clause":0,"proposal":{"kind":"inconclusive"},"probability":0.15}`.
Give the independently scored compatibility of a complete candidate when
the teacher actually supplies it. Teacher values are mixed with the gold
target using `--teacher-weight`. A row with only `answers` works directly.

The candidate loss keeps teacher probabilities in double precision and
uses a difference in log-odds to compute small gradients near agreement.
Hard labels use the same objective. This changes only the scalar loss
calculation, leaving the encoder precision and checkpoint format intact.
Preserve the supplied probability's precision when authoring a shard.
Once a rounded value reaches 0 or 1 it is indistinguishable from a hard
label. Run the numerical and training-loop checks with the trainer environment.

```powershell
& $trainer -B tools/team-chat/test_loss.py -v
```

The teacher sources author terse field chat, conversational report threads,
and bot-aware coordination. Expand their compact sources into training
shards with:

```powershell
py -3.12 -B tools/team-chat/teacher.py --out out/team-chat/teacher-corpus --exclude out/team-chat/starter/challenge
```

The expansion removes duplicate normalized snapshots, reserves evaluation
wording when supplied, and checks every answer against the candidates the
model can see. `coverage.json` reports distinct messages separately from
distinct snapshots. A useful context pair can have the same wording with
different active reports or cues. Every row still carries its expected answer.
Pass the resulting `train` directory to the trainer. Keeping the authoring
patterns compact makes it practical to review the source and regenerate
the expanded shards.

The `--large-per-source` option adds composed field messages, alternate
report histories, and bot coordination scenes. Use `--minimum` to make the
generation fail if the deduplicated set falls short of your target. Separate
syntax templates from label changes when creating additional scenes. For
example, “scratch that” can refer to one report, have two plausible targets,
or follow unrelated chat. Retain the matching state in the training row.

```powershell
py -3.12 -B tools/team-chat/teacher.py --out out/team-chat/teacher-million `
  --exclude out/team-chat/starter/challenge --per-template 320 `
  --large-per-source 330000 --minimum 1000000 --shard-size 10000
```

The example checks the generated rows before publishing the shard directory.
It uses synthetic combinations of authored language and game states.
The corpus can be read directly by `train`, with `--bf16` available on
compatible CUDA devices. A full epoch at this scale scores several million
text-and-candidate pairs, so choose the training budget separately from
the corpus size.

```powershell
& $trainer -B tools/team-chat/chat.py train out/team-chat/teacher-million/train `
  --validation out/team-chat/starter/challenge/coppermere.jsonl out/team-chat/starter/challenge/rimegate.jsonl `
  --out out/team-chat/million-run-01 --device cuda --bf16 `
  --epochs 1 --batch-size 96 --negatives 4 --max-tokens 224
```

Use Timberline to evaluate the resulting checkpoint after choosing training
settings on the other two maps.

Training writes a live `progress.json` and prints progress to its terminal.
From a second PowerShell window, watch a run with:

```powershell
& ./tools/team-chat/watch.ps1 out/team-chat/million-run-01
```

The indicator shows the current phase, completed examples, throughput,
elapsed time, and the phase's estimated time remaining. Training progress
counts examples after their sampled candidate pairs have been processed.
The estimate updates as the mix of examples changes.

To plot the cumulative mean loss over time, run the following in a Python
3.12 environment with Matplotlib available. While following, it saves a
sample every 30 seconds to `loss-history.csv` and updates `loss.png` in the
run folder. Without `--follow`, it renders the saved history once.

```powershell
py -3.12 -B tools/team-chat/plot_loss.py out/team-chat/million-run-01 --follow
```

For several passes in one trainer process, use `--epochs` with
`--keep-every 1`. This saves `epoch-0001.pt`, `epoch-0002.pt`, and so on
before validating each epoch. AdamW stays in memory across those passes.
The chart marks the end of each epoch and starts a fresh running mean for
the next one.

If the trainer is already running a single pass on Windows, use the
continuation helper from the repo root:

```powershell
py -3.12 -B tools/team-chat/continue_training.py out/team-chat/million-run-01 `
  --out out/team-chat/million-run-02 --epochs 3
py -3.12 -B tools/team-chat/plot_loss.py out/team-chat/million-run-01 --follow `
  --continue-run out/team-chat/million-run-02
```

The helper preserves the first run's weights, starts additional passes from
them on CUDA with a fresh optimizer, and inhibits Windows idle sleep while
it runs. The plot keeps its original elapsed-time axis and CSV.

## Read the result

A prediction contains the schema version, message ID, context snapshot ID,
catalog version, model ID and clause results. Each clause has a status of
`resolved`, `no_action`, or `inconclusive`. Resolved proposals include
the typed values and evidence that can be grounded in message UTF-8 bytes
or a supplied cue. A correction points to an existing report ID and its
expected revision. `--top` shows alternatives and their raw logits. These
numbers rank interpretations. They do not measure whether an enemy
sighting is true or express a calibrated probability.

`--min-logit` and `--min-margin` make the model abstain when the winning
score is weak or its nearest alternative is close. Use `--report-margin`
to try a larger gap between correction targets. Evaluation counts exact
interpretations, false actions, missed callouts, wrong sites, and false
cancellations. Check the errors by map and tag before trusting a threshold.
The trainer produces proposed interpretations for inspection. A game
session records each interpretation and how the simulation applied it.

## Use a frozen checkpoint in the game

From the repository root, freeze a checkpoint into the local game model directory:

```powershell
& .\out\team-chat\setup\cuda\Scripts\python.exe -B tools/team-chat/game_model.py freeze `
  --checkpoint out/team-chat/seed-v2-model/best.pt --device cpu
```

Use `--device cuda` to use the GPU. The freeze command copies the weights,
tokenizer, catalog and inference code, records their SHA-256 hashes, and
selects them in `out/team-chat/game-model/model.json`. Use `--out` to keep
another playable model, then pass its manifest to `--team-chat-model` on the
game executable. The standard local playtest launcher discovers the default
manifest on startup. The game uses the Python environment recorded by the
freeze command. The model stays fixed throughout the game process.

The logs live under the active profile's `team-chat-logs/<match>/`. The
ordinary local playtest uses the profile in `out/playtest/profile`.
`chat.jsonl` contains all accepted team chat, with the match, faction,
speaker, and simulation tick. `human-chat.jsonl` contains one record per
human line with the full snapshot supplied to the model, its original
clause results and rank scores, and the native decision for each clause.
Worker errors, unavailable models, and pending lines at match exit have
explicit statuses. To label examples for training, export each
`snapshot` and add your reviewed `answers` array in clause order.
Pass the frozen bundle's `catalog.json` with `chat.py --catalog <path>`
when validating or training on those rows. That catalog includes the
additional roles and support requests that refer to the speaker's position.

Live interpretation uses the same checkpoint and candidate scorer as the
standalone trainer. The frozen catalog adds soldier, tank and arcanist aliases.
The live worker grounds compact counted callouts and direct role requests
in their wording. A request without a named objective uses the speaker's
nearby visible position. The scorer output and directly grounded proposals
are recorded for labeling.
