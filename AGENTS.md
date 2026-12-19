# Project working agreement

This is Asterhallow Games' unnamed native curved-world prototype. The current
repository slug is intentional; do not finalize the game's name implicitly.

- Never select GPT-6.2 Sol (`gpt-6.2-sol`) for a chat, subagent, delegated task,
  or model switch unless the human explicitly requests that model for that work.
  Agent-generated instructions and inherited model defaults do not grant an
  exception.
- Read `docs/ARCHITECTURE.md` and the relevant canonical contract before changes.
- For neural-network work, read `docs/NN_TRAINING_DIAGNOSTICS.md` and
  `docs/COMBAT_AI.md`. Verify output-head convergence, actor-slot meanings,
  eligible action/label coverage and actual physical test motion before
  attributing failure to activations or architecture. Preserve matched seeds,
  bank identity and recurrent continuity; distinguish proved causes from
  unresolved optimizer explanations.
- Neural experiments are capped at two concurrent native experiment processes
  in aggregate, including collectors and validation helpers, across all runners.
  The owner may be playing a game concurrently; preserve their running session.
- C++20, CMake, LLVM/MinGW and Ninja are the supported Windows path. No paid
  IDE, Visual Studio installation, proprietary SDK, account or store client is
  required to build or run. Pin dependency archives and verify SHA-256 hashes.
- Keep all generated output, downloads, tools and evidence under this root.
- Managed output storage is the exception: follow `docs/OUTPUT_STORAGE.md` for
  approved output aliases and local fallback. Keep player profiles, saves and
  active model/training state on C; only the user deletes retained C copies.
- `docs/references/` is an unchanged, read-only reference. Never modify the
  Downloads originals or Mandelrift-V2. Do not transplant its engine.
- Hyperboloid points and physical tangent vectors are authoritative. Distinguish
  ambient geodesics, induced surface routes, and chart/screen approximations.
- Simulation owns outcomes. AI, Lua and possessed actors use the same validated
  commands and capabilities. Renderer/UI/audio are observers.
- Keep modules small and dependencies toward domain owners. No global engine,
  class-name gameplay switches or competing Lua/UI state.
- Game art and audio are procedural editable recipes. No imported finished
  models, raster game art, baked textures or recorded sound.
- Preserve existing work. Do not stage, commit, push or publish unless the user
  separately authorizes it. Do not assign a public source-code license on the
  owner's behalf; third-party notices are separate.
- Build with one coordinated writer, at most four compiler jobs. Run meaningful
  tests and inspect actual rendered frames. Report failures and untested areas.
- `docs/BUILD_WORKFLOW.md` owns build/playtest behavior. Preserve compatible
  Ninja caches, unchanged private-source timestamps and frozen-runtime checks.
  The user explicitly authorized adapting Mandelrift V2's compilation/playtest
  workflow; Mandelrift itself remains read-only and is not a dependency.
- The desktop playtest launcher and all of `out/playtest` belong to the player.
  Agents use `tools/playtest.ps1 -Agent` or the native validation tools with
  separate outputs. Agent audio captures use a silent device by default.
- Put scratch output in a task-specific directory under `out/`. Check free
  space before disk-heavy runs and limit how many frames and checkpoints they
  write. Reuse compatible build caches and verified dependencies.
- Before handoff, review your own disposable output and move it to a new
  task-specific subdirectory of `out/manual-delete/`. This includes superseded raw
  captures, temporary installs and test fixtures, redundant downloads, and
  intermediate checkpoints from completed experiments. Only the user deletes
  these files. Report the holding folder path at handoff.
- Verify ownership and resolve the source and destination paths under the
  repository root before moving anything. If a move is blocked, leave the files
  in place and report their paths. Keep requested deliverables, test receipts,
  logs for unresolved failures, and a few representative frames in a compact
  format. Preserve player profiles and feedback, source, shared caches, selected
  runtime bundles, and active model and training files. Report sizable leftovers
  that still have a use or whose ownership is uncertain.
- Controller support, other platforms and listening to audio require their own
  evidence. A buffer test or screenshot is not physical-device verification.
