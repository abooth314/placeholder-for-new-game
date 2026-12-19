# Local project output storage

This computer enrolls one specific SSK SSD, retaining its existing exFAT format.
Generated output belongs under `D:\CodexStorage\placeholder-for-new-game\out` or `artifacts`.
The coordinator checks marker UUID, volume GUID and volume serial, follows that
volume if its drive letter changes, and performs I/O through its volume GUID.
An unrelated drive at D is never accepted. Do not edit the device tag, enroll
another device automatically, or replace managed junction targets by hand.

The coordinator and current registry are
`%USERPROFILE%\.codex\project-storage\project-storage.py` and `config.json`.
The registry lists enrolled repositories, exact output aliases, C-only state pins,
state backing, archives and recoverable operations. `status` prints that registry.
Only registered child paths are external: C out/artifacts stay ordinary containers.
Their children may be SSD junctions, ordinary live C data, or C state aliases.
Do not infer a child's physical location from its logical C path alone.

## New generated output

Before writing task evidence or generated files, initialize the adapter and use
the returned path. For this repository:

```powershell
. .\tools\output-storage.ps1
Initialize-ProjectOutputStorage -RepositoryRoot (Get-Location).Path
$output = New-ProjectOutputStoragePath -Project 'placeholder-for-new-game' -RelativePath 'out/my-task-20261121'
```

For an artifacts task, use `artifacts/local/my-task-20261121`. V1 Mandelrift uses
its registered artifacts stream. Unregistered checkouts/fixtures retain ordinary
local behavior. Do not hardcode D into individual tools. Existing C output is
never silently moved merely because a launcher initializes. Normal build and
playtest entrypoints provision new generated directories through the adapter.

## Saves, models and other persistent C state

Canonical backing lives OUTSIDE disposable output roots:
`%USERPROFILE%\.codex\project-storage\local-state\placeholder-for-new-game\<original-relative-path>`.
It includes configured player saves/profiles, active model/checkpoint state,
feedback, authored Tool workspaces/exports/backups and selected offline tools.
The original C names remain ordinary while legacy sessions use them. Existing
files are hardlinked to protected backing, using no second full model allocation.
The final idle cleanup refreshes new files and atomic replacements before cutover.

Before creating any new persistent directory, register it and use the RETURNED
path, which is ordinary C storage:

```powershell
$state = Register-ProjectLocalState -Project 'placeholder-for-new-game' -RelativePath 'out/my-model-state'
```

Keep temporary reports/evidence in a separate managed output directory. Never
put a new model/save inside an SSD output alias. A pin overlapping an existing
external output is refused. `Get-ProjectLocalStatePath -RepositoryRoot $repo
-RelativePath 'out/my-model-state'` resolves existing registered state. New
children of a protected legacy runtime preserve that runtime's C containment
until idle cutover; independent new state uses canonical C directly. For native
guards requiring runtime-contained state, register the complete runtime on C
rather than relaxing its guard. Keep current runs and player sessions undisturbed.

After whole-root cleanup, canonical C state is authoritative and compatibility
junctions/hardlinks are repaired on initialization, even without the SSD. Old
retained snapshots must never replace newer player/model state. Stale shadow
state is retained separately under `state-history`, not resurrected as current.

## Offline output and reconnect

With the enrolled SSD absent, managed generated output can use fresh local C
directories. Immutable bundle/private-owner paths remain absent until actually
provisioned, avoiding a misleading empty cache. Initialization validates the
device and aliases. The per-user hidden watcher checks every 45 seconds. On
reconnection it copies stable C deltas, independently hashes them, preserves old
SSD conflict versions, keeps the C source under `retained`, restores the alias,
and emits a desktop notice plus `C-COPIES-READY-FOR-REVIEW.md`.

It never deletes retained C payloads automatically. The user must first receive
the verified-copy notice. Explicit human approval is still required for agent-run
deletion of additional retained payloads. Do not use retained C snapshots as an
offline writer. Reconnect transfer requires idle ownership and two minutes without
local writes. Sudden device removal can fail an operation already using the SSD;
initialize again before a subsequent operation.

## Historical archives and old references

The SSD has 512 KiB allocation units. Millions of small historical files therefore
use ZIP64 packets under each project stream's `.archives`, with SHA-256 manifests
and durable receipts. Old logs/manifests retain original path spellings. Direct
migrations preserve access through exact GUID aliases. An archived C path becomes
absent after cleanup until its generated subtree is explicitly restored:

```powershell
python -B "$env:USERPROFILE\.codex\project-storage\project-storage.py" restore-subtree --project placeholder-for-new-game --relative out/original/subtree
```

Use artifacts/... where appropriate. Restore hashes every selected file before
publishing its SSD alias, refuses occupied C/D destinations and C-state overlap,
and leaves an interrupted verified stage recoverable. A subtree containing
recorded nested links requires a smaller plain subtree or a separate NTFS local
evidence restoration; never follow/flatten arbitrary links onto the SSD. Normal
initialization can restore selected published bundles and build inputs after
cleanup. Whole `restore RECEIPT-ID` is allowed only for plain generated snapshots
without protected C state. Do not rewrite historical evidence to fake new origins.

## Bulk C cleanup

The human requested easy bulk cleanup, preserving offline state and active runs.
Use the verifying script at:
`C:\Users\aboot\Documents\Codex\2026-11-20\i-need-you-to-go-through\storage-audit-2026-11-20\Finish-ProjectStorageCleanup.ps1`.
No switch performs review only. `-DeleteVerifiedRoots` is an explicit user-run
cleanup, optionally restricted by `-Project placeholder-for-new-game` and `-Stream out|artifacts`.
It verifies complete current C file coverage and fresh SSD hashes, refreshes C
state, refuses active process owners or changed/uncovered bytes, then detaches
only an exact enrolled C root. It deletes enumerated C names and link objects
without following junction targets, recreates protected state/output aliases,
and records every outcome. An interrupted retained-root cleanup can be resumed
by the same command; recovery on ordinary startup only repairs state and never
deletes payloads. Keep other writers idle during a requested cleanup.
A verified root can be cleaned independently while other roots are still being
backed up. Initialization restores selected generated runtime inputs only for
the cleaned root; snapshot membership in the other roots remains deferred.

Do not blindly use recursive deletion through project out/artifacts: they can
contain SSD junctions and active legacy runtimes. A `verified-ready` result is
time-specific; the delete command repeats the proof. Whole-root packet receipts
carry `root_cleanup_only: true` and cannot be admitted by individual `review`.
For ordinary retained-copy receipts, `review RECEIPT-ID` independently checks the
exact retained C source against its SSD copy immediately before scoped deletion.

Searchable status: `%USERPROFILE%\.codex\project-storage\BULK-CLEANUP-STATUS.md`
and JSON; full audit: `C:\Users\aboot\Documents\Codex\2026-11-20\i-need-you-to-go-through\storage-audit-2026-11-20\OUTPUT-STORAGE.md`, verified-transfers.csv,
migration-status.csv and completion backup/deletion logs. A backup-start event or
uncommitted ZIP is not a verified copy. Check current status before claiming an
entire root is ready. Active prototype/training branches remain deferred while
owned; never stop a player session or training worker to make cleanup pass.

Exact native output aliases are allowed at the existing output boundaries.
Package/source/save guards still reject arbitrary or nested redirects. Do not
broadly disable path guards. No source, release configuration, license, Git state
or existing SSD research archive belongs to this migration's deletion scope.

## Human-requested Desktop manual-delete staging

The human subsequently requested that deletable C copies be moved into
`C:\Users\aboot\OneDrive\Desktop\Manual Delete`. This is a same-C-volume move;
space is reclaimed only after the staged C copies are deleted. The human later
authorized agent deletion for this current migration after staging, three script
checks, and a verified-copy notice. Exact scope and the human-handled chunk
exclusion are in `%USERPROFILE%\.codex\project-storage\manual-delete-authorization.json`.
This is not standing permission for future batches. Keep all C state and SSD
targets protected; never use blind recursive deletion.

The audit's `Finish-ProjectStorageCleanup.ps1 -StageForManualDeletion` verifies
current C and tagged-SSD SHA-256 bytes, then stages only ordinary inactive
files/subtrees. Registered state, managed output aliases, every junction/symlink,
and current owning branches remain at their original paths. Mixed containers are
split around those exclusions. This operation does not cut over active legacy
state or move offline saves/models. Final proof checks staged file identities and
complete membership. The default whole-root check/deletion path is unchanged.

Current staging result: `%USERPROFILE%\.codex\project-storage\MANUAL-DELETE-STATUS.md`.
Config `manual_stages` and its `stage-actions.jsonl` / `manual-delete-items.csv`
map original C paths to exact Desktop destinations. Historical copy receipts keep
their original source paths; use the stage log for their current C location.
After staging, archived generated paths may require `restore-subtree`; normal
initialization restores selected current runtime/build dependencies on the SSD.
