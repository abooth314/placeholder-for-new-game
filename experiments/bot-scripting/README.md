# Replaceable bot policies workshop

The user has now authorized integration. The production implementation lives in
`src/bots`, `src/sim/actor_controls.*` and `assets/core/bots`, with the normal
build and catalog connected. Use [the current contract](../../docs/BOT_POLICIES.md)
and `curved_bot_qualification` for current validation. This directory and its
receipts retain the original isolated experiment; its overlay generator and
patch describe the pre-integration source and should not be reapplied.

The following describes the original workshop boundary.

This is an isolated implementation of content-owned bot decisions. It does not
participate in the game's root build, shipped assets, launcher, profiles, saved
weights or running playtest. Native hook candidates are generated into
`out/bot-scripting-20261120/overlay`; live source files are only read.

Lua owns target scoring, healing priorities, retreat thresholds, preferred
distance, grouping, formation offsets, patrol destinations, objective choices,
guard decisions, mount decisions, ability utility and weapon release timing.
Separate Lua modules choose observed battlefield objects and team reports.
The external JSON manifest owns every policy identity, entry script, module
reference, parameter and unit/faction/default binding. The runtime contains no
shipped script filename, policy identity or role-specific policy switch.

Native code owns geometry queries, visibility, identity/lifetime, copying bounded
observations, scheduling allowances, physical navigation, requested controls and
combat admission. There is no `run_native_bot`, `advance`, `flank`, `choose_target`
or equivalent policy-sized escape hatch. See [API.md](API.md).

The examples deliberately differ:

- `packs/field` implements a modular combat policy, including support, retreat,
  abilities, grouping and objectives.
- `packs/courier` independently implements a moving circuit. It imports none of
  the combat modules and never asks for a target or attack.
- `packs/empty` selects no policy. Claimed bots stay inert while native physics,
  regeneration, already committed effects and incoming damage keep running.

Removing the optional manifest also selects no policy. Invalid selected scripts
or references produce a bounded preparation error or an idle diagnosed pilot;
they cannot select the old compiled tactical fallback. A missing-policy binding
is an error rather than an inferred identity or implicit replacement.

## Build and run

From the repository root, using the existing pinned toolchain:

The full reproducible qualification command is:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File experiments/bot-scripting/Verify.ps1
```

It runs native policy tests and swaps the full contents of one owned package
directory five ways while checking that the executable hash remains identical.
See [RESULTS.md](RESULTS.md) for the completed qualification and retained frames.

Individual entry points:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File experiments/bot-scripting/tools/build.ps1
out/bot-scripting-20261120/build/bot_scripting_tests.exe . experiments/bot-scripting out/bot-scripting-20261120/fixtures
powershell -NoProfile -ExecutionPolicy Bypass -File experiments/bot-scripting/tools/build.ps1 -Target bot_workshop
out/bot-scripting-20261120/build/bot_workshop.exe . experiments/bot-scripting/packs/field bots.json experiments/bot-scripting/scenes/duel.json out/bot-scripting-20261120/field
```

Replace the pack argument with `packs/courier` or `packs/empty` and choose a fresh
output directory. No compiler invocation is needed to change those arguments,
edit the policy, rename its entry file with a matching manifest update, or
replace the directory's full contents. The explicit manifest argument is a data
entry point, not a native reference to a particular bot script.

The independent build compiles the current native domain with candidate command
hooks and the same pinned Lua VM. It keeps a compatible private Ninja cache,
uses the shared `out/native-compiler.lock` agreed with the interface workshop,
defaults to two compiler jobs, verifies dependency archive hashes and never
installs into `dist` or `out/playtest`.

The preview uses real World steps and a procedural native chart renderer. Its
Fermi projection is an observer approximation. These frames do not qualify the
game's 3D presentation, a controller, physical LAN or audio listening.

## Integration boundary

[INTEGRATION.md](INTEGRATION.md) describes the remaining connection points and
[migration-inventory.json](migration-inventory.json) records the current native
policy owners. No integration is authorized by this workshop. In particular,
the existing player's neural model evaluators, training curriculum, checkpoint
files and in-progress run retain their existing ownership.

This is a working replacement mechanism and behavior implementation. It is not
a claim of seed-for-seed tactical parity or complete battleground qualification.
Those checks need the eventual normal session adapter and approval to integrate.
