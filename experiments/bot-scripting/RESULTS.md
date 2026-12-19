# Isolated bot policy qualification

Completed on November 20, 2026, on the supported Windows LLVM/MinGW path.
The game has not been connected to this replacement. All implementation files
are under this workshop; generated native hook copies and evidence are under
`out/bot-scripting-20261120`.

## Verified behavior

**401 checks passed across 17 cases.** Actual native World steps verified melee
and projectile damage for Swordsman, Archer, Arcanist, Infiltrator and Oathkeeper,
plus Cleric healing. The suite also covered empty/missing policy selection,
unknown/duplicate/escaping inputs, Lua instruction failure, transactional memory
and command rejection, separate pilot memory, source replacement, planning
fairness with 36 actors and disabled actors, all three native metrics, exact
64-bit object tokens, interaction range/availability, hidden landmark state and
script-selected responses to validated team reports.

Six existing native test groups passed without an external source attached:
geometry (18,995 assertions), values (15), combat (21), tactics (5), possession
(7) and the existing Lua API (8). This checks that the candidate hook preserves
the unclaimed native path. It is not the complete native game test suite.

The final warm Ninja build compiled **zero inputs** and performed no link steps.
The candidate patch passed `git apply --check` against a private source fixture.
New native sources built without diagnostics. Existing missing-initializer
warnings were emitted from `combat_drill.cpp`, `combat_learner.cpp` and
`pack_match.cpp`; those live files were not edited by this work.

## Replacement proof

The same package directory was populated, moved aside and replaced with a
different directory. The standalone executable stayed byte-identical throughout:

`8E97866C2C053801C2EF7F08D521A7984D70763C8E0096C195938412FE5FDC52`

| External content | Result with the same executable |
| --- | --- |
| Modular field policy | Scripted combat and support; no policy errors |
| Independent courier policy | Native travel, no native combat fallback |
| Renamed courier entry plus changed manifest reference | Loaded the renamed file without compiling |
| Empty manifest | Bodies remained inert; no implicit default policy |
| Deleted package contents and manifest | Optional absence loaded; bodies remained inert |

The scripts and their references are runtime input. This host does not call the
game's compiled tactical planner behind a Lua wrapper. Deleting a package does
not detach native control ownership or re-enable the legacy bot.

## Evidence and previews

The compact receipts are in
[out/bot-scripting-20261120/qualified](../../out/bot-scripting-20261120/qualified).
`result.json` records the identical executable hashes and five cases;
`tests.json` contains all 401 checks; `native-regressions.json` records the six
existing test groups; `warm-build.json` records the no-op; `native-overlay.json`
records input/candidate hashes; `source-manifest.json` records workshop files.

Four representative lossless PNGs retain exactly matching decoded RGB hashes:

- [Starting field](../../out/bot-scripting-20261120/qualified/frames/field-0.png)
- [Scripted combat](../../out/bot-scripting-20261120/qualified/frames/field-180.png)
- [Courier replacement](../../out/bot-scripting-20261120/qualified/frames/replacement-180.png)
- [Empty policy](../../out/bot-scripting-20261120/qualified/frames/empty-180.png)

These are actual native simulation results drawn by the independent procedural
chart renderer, which was visually inspected. They do not qualify the game's 3D
renderer. The Fermi chart remains an observer approximation.

## Preserved work and remaining scope

The native gameplay files used for hook preparation and the core pack inputs
still match their initial protected hashes. Root `CMakeLists.txt` and the
player-owned `out/playtest/current.json` changed elsewhere during this session;
this work preserved their latest versions and never wrote either file. No
player launcher, profile, checkpoint or running game was modified by this work.
The interface chat received the native-primitive rule, control inventory and
diagnostic proposal. The two workshops used one shared compiler lease.

Normal-game startup/catalog/persistence/UI adapters and every battleground's
full objective, garrison, vehicle, water, mount and stealth qualification remain
for later integration. The inventory identifies remaining compiled assignment,
training-teacher, wildlife and learned-setup references rather than calling
those migrated. Neural evaluators and active model/training files were preserved.
No tactical parity, full-population performance, physical controller, physical
LAN, audio listening or other-platform claim is made.

Superseded raw frames, temporary packages, source fixtures and old qualification
output (about **127.29 MiB**) were moved to
[out/manual-delete/bot-scripting-20261120-130633-531](../../out/manual-delete/bot-scripting-20261120-130633-531).
No files were deleted and no move was blocked. The useful private build cache
and selected executables remain under `out/bot-scripting-20261120/build` (about
44.82 MiB) for quick follow-up builds. Moving output on the same drive does not
free disk space. All work is unstaged and uncommitted.
