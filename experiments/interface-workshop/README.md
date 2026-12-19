The user-authorized production integration now uses the canonical engine in
`src/ui/interface/`. This workshop remains a standalone fixture harness; its
fixture outcomes do not qualify gameplay. See [the production contract](../../docs/INTERFACE.md)
for the installed package, runtime reload and current migration boundary.

# Replaceable interface workshop

An isolated RmlUi/RCSS/Lua interface host for Asterhallow Games' unnamed native
curved-world prototype. The game's executable and current interface do not use
this experiment. No game code, player profile, desktop launcher, installed pack,
training checkpoint or live game process is part of the preview.

The central acceptance test is **replace all the interface files and load a
different interface using the same executable, without recompilation**. Native
code owns reusable rendering/input primitives and validated owner requests.
External files own particular widgets, screen identities, labels, layout,
navigation, selection, confirmations, editing drafts and presentation behavior.

## Open the preview

From the repository root:

```powershell
& .\experiments\interface-workshop\Build.ps1 -Preview
# A substantially different interface, using the same host:
& .\experiments\interface-workshop\Build.ps1 -Preview -Replacement
```

Or double-click `Preview.bat` in this directory. It builds/checks only the
workshop, under `out/interface-workshop/build`, and leaves the production build
graph untouched. The wrapper uses this repository's pinned LLVM/MinGW, CMake,
Ninja and dependency archives, SHA-256 verification, an exclusive compiler lease,
and at most four jobs (two by default). Compatible Ninja caches are retained.
The first standalone dependency build takes longer; later package edits require
zero native compiler inputs.

After the first build, a direct launch does not invoke a build tool:

```powershell
& .\out\interface-workshop\build\interface_workshop.exe `
  --package .\experiments\interface-workshop\packages\field `
  --fixture .\experiments\interface-workshop\fixtures\battle.json
```

Use `packages/replacement` instead of `packages/field` for the dispatch-board
example. Copy your own complete package into another directory and pass that
directory with `--package`; the host does not know the field package's screens.
You may replace every old file, including the manifest and Lua presenter.

**F5** loads edited files into a fresh package/VM/document and swaps them in
after validation. Failed reloads retain the previous interface. Successful
reloads reset ephemeral page/draft state to the new package's entry. **Tab**
and **Up/Down** navigate controls; **Enter** activates; **Escape** returns.
The field package declares F10 feedback, F1 help, F4 pause and F3 scoreboard.
Text fields keep normal text input. F5 is reserved by this preview host.

The host opens an available controller and maps D-pad Up/Down, south/confirm and
east/back to general interface navigation. That path still needs a real-device
test. No audio device or game simulation is created.

## What is prepared

`packages/field` contains 22 external documents: title, battlefield selection,
deployment, pause, settings, graphics, audio, interface, controls, HUD,
scoreboard, teams, models, training, LAN lobby, console, chat, feedback, guide,
inspector, tactical overview and exit confirmation. Repeated lists are external
templates populated from copied observations. There are 35 observed keyboard
actions. Draft settings apply/discard, key conflict swaps, conservative
confirmation focus and escaped text are exercised through the native preview.

`packages/replacement` contains a light paper-and-green dispatch board, a side
rail, telemetry cards, different screen identities and a different Lua
presenter. It does not include any field-package files. Its training control
uses the same general native capability as the field training screen, and its
appearance uses the same general property primitive as any other authored node.

`fixtures/battle.json` is explicitly synthetic. Requests update only the
in-memory fixture host. Console commands are recorded, lobby responses open no
sockets, feedback produces no player report, and model/training operations read
or write no model files. Actual gameplay adapters remain a separate task.

See [PROTOCOL.md](PROTOCOL.md) for the native/content boundary, sandbox budgets,
general presentation operations, request contract and later integration gates.
[migration-inventory.json](migration-inventory.json) maps every prepared screen
to the current native owners and records what still needs a real adapter.
The JSON files in `schemas/` provide editor-facing contract documentation;
runtime validation is native and requires no online schema service.

## Verification

```powershell
& .\experiments\interface-workshop\Verify.ps1
```

The verifier runs native contract tests, inspects all declared field documents,
exercises settings, deployment, possession, binding swaps, model/team selection,
training controls, escaped chat, console, feedback validation, lobby requests and
Cancel-first confirmation. It renders 1280×800, 800×600 and 1.5x text previews.
The selected package directory is moved aside, fully replaced, and loaded again
with an unchanged executable SHA-256. It also tests a live package switch,
failed-reload retention and returning to the original package in one process.
Geometry checks reject frames outside the viewport and horizontal overflow in
the content mount. Rendered PNGs still need visual inspection; successful JSON
assertions alone cannot establish a good layout.

Evidence stays under `out/interface-workshop/verification-<timestamp>/`. Failed
runs retain their logs. The final task receipt identifies selected captures and
which disposable task-owned outputs were moved to `out/manual-delete/` for the
owner's manual deletion. Reusing/moving files on this drive does not free space.

The preview is Windows/LLVM-MinGW/OpenGL evidence. It does not establish a
production migration, live-session correctness, real profile persistence,
physical controller behavior, audible feedback or other-platform support.

The host uses the already pinned RmlUi 6.3, SDL 3.4.18, FreeType 2.14.1, Lua
5.4.9 and nlohmann/json 3.12.0 archives. It uses RmlUi's upstream GL3/SDL backends
and Lato sample fonts. Existing repository third-party notices and each cached
dependency's license retain their meanings. No new source-code license or game
name is assigned by this experiment.
