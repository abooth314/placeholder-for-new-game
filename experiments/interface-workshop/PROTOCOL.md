# Replaceable interface contract, version 1

The canonical implementation now lives in `src/ui/interface/` and is shared by
the user-authorized normal client and this standalone workshop. The fixture host
still has no game-domain linkage. [Production adapters and migration boundary](../../docs/INTERFACE.md)
define what is integrated; the fixture protocol below remains the preview's test
contract. Workshop F5 reload and fixture-only requests are distinct from the
normal client's Ctrl+Shift+F5 reload and native owner capabilities.

The requirement is replacement of the **entire interface directory** without
recompiling the executable. An interface can change every screen identity,
control, page structure, label, template, stylesheet and Lua decision. The native
host must not contain a title-screen registry, a character-HUD renderer or a
function that implements a particular screen on the script's behalf.

## Resource and ownership boundary

`interface.json` declares schema `1`, protocol `asterhallow.interface/1`, a name,
entry document, shell, stylesheet, presenter, document files and optional template
files. Resources use contained relative forward-slash paths. The loader rejects
absolute paths, traversal, missing/oversized files and redirected/reparse paths.
This preview deliberately refuses all RmlUi file-open requests. Package files are
read once through the bounded loader; styles are inlined and templates come from
the manifest. External resource imports, embedded scripts and remote URLs are
unsupported. The host supplies the pinned Lato font as a general text primitive.

The shell is arbitrary RML with two protocol points: `{{style}}` and an element
whose ID is `content`. The latter receives the selected external document
fragment. No other ID has a native meaning. The replacement package demonstrates
a rail and dispatch board without the field package's title, HUD, settings,
masthead, footer or screen names. A later contract could accept full documents
instead of this single mount without changing native gameplay owners.

RML/RCSS own layout and drawing. Templates may contain `{{field}}` substitutions;
every substituted scalar is RML-escaped, including attribute quotes. Observed
text cannot become widgets or executable markup. Package-authored RML itself is
trusted presentation input within the documented loader/sandbox limits.

Lua owns ephemeral navigation, focus return requests, selection, confirmation
flows and editing drafts. It receives **copies** of observations, input events
and the package manifest, and returns a presentation plan. Native state remains
with its owner. In the workshop that owner is an explicit in-memory fixture host.
There is no writable World pointer, private profile access or competing saved
settings in the presenter. Successful reload intentionally resets ephemeral
navigation/drafts and shows the replacement's entry document.

## Presenter

The text-only Lua file returns one function:

```lua
return function(observed, event, package)
  return {
    document = package.entry,
    patches = {},
    requests = {},
    focus = "first",       -- optional element ID, or first tabbable element
    capture_key = false    -- optional next-key capture for a rebinding draft
  }
end
```

The host sends `mount`, `activate`, `change`, `back`, `shortcut`, `key`, `result`
and explicit `refresh` events. The automation driver additionally sends `preview`
events to inspect any declared document. `data-action` is a package-owned string;
it is not a native screen action enum. `data-value` and `data-field` are copied
into events. Form changes supply the current control value. `data-submit` names
the action to emit when Enter is pressed in a single-line editor. Standard RmlUi
text editing and Tab behavior remain available. Up/Down move button focus;
Escape emits Back. The host reserves F5 for explicit package reload.

| Patch | Payload | General native operation |
| --- | --- | --- |
| `text` | `id`, string `value` | Set escaped text |
| `value` | `id`, string `value` | Set a form control's value |
| `visible` | `id`, boolean `value` | Show/hide an authored node |
| `enabled` | `id`, boolean `value` | Gate an authored control |
| `class` | `id`, `name`, boolean `value` | Toggle an authored style class |
| `property` | `id`, `name`, string `value` | Set a parsed RmlUi property for arbitrary authored appearance/position |
| `meter` | `id`, fraction `value` in [0,1] | Set an authored fill's width |
| `repeat` | `id`, `template`, scalar-object `rows` | Expand an external template with escaped data |

Patches refer only to the selected package document and its repeated subtrees.
Targets and value types are validated before visible writes. Documents are
retained after first use. Equal patch values are skipped; unchanged refreshes
must produce zero property/subtree writes. Changed lists invalidate their
descendants' caches. Text drafts are not overwritten on every frame. Navigation
retains documents, scroll and focus, with explicit Lua focus restoration.

## Bounds and failures

Each VM has a tracked 2 MiB allocation limit and 100,000 Lua instructions per
load/call, checked every 100 instructions. Source is at most 64 KiB. Standard
base/table/math/UTF-8 and limited string functions are available. OS, I/O,
network, package, debug, coroutine, loading, bytecode, random functions and
error-catching APIs are absent. Lua allocation and execution occur under
protected calls. Input marshaling is prepared in C++ before entering Lua so an
allocation-error longjmp does not skip C++ container destructors.

Messages have maximum depth 12 and 256 entries per collection. Observations are
limited to 128 KiB, events and native request batches to 32 KiB, plans to 256 KiB.
A package has 1..48 documents, each at most 64 KiB; templates are at most 16 KiB.
A plan has at most 192 patches and eight requests. A repeat has at most 128 rows
and 256 KiB expanded markup. This is a bounded prototype interpreter, not a
security boundary for adversarial native code.

Mount may only present, so preparing a replacement cannot submit gameplay or
profile requests. F5 prepares a fresh package/VM/document before swapping it in.
A failed resource read, Lua load or plan validation retains the prior interface
and reports the error to the preview console. Missing interface files at cold
boot produce a readable startup error. Complete valid replacement files load
without consulting the old package or invoking a compiler.

## Native requests and later game adapters

Each request has `type`, native session `epoch`, snapshot `revision`, and typed
arguments. Capabilities are observations; native validation rechecks them.
A hidden control is not a permission check. The fixture host stages a complete
batch against a copy and commits only when all requests pass. A stale identity,
revision, invalid value or unavailable capability commits nothing.

| Current fixture capability | Arguments | Later native owner |
| --- | --- | --- |
| `settings.apply` | object `values` keyed by setting identity | `Settings`, `Input`, graphics/window owner |
| `controls.bind` | `action`, `key` | `Input::set_binding` / reserved-key and conflict policy |
| `session.launch` | `session`, whole-number `seed` | Session discovery and existing launch coordination |
| `session.resume`, `session.watch`, `session.leave`, `session.restart` | none | Existing session lifecycle |
| `actor.possess` | opaque `actor` identity | World handle/epoch and command admission |
| `teams.update` | `team`, `mode` | Session team policy setup |
| `model.select` | `model` identity | Native model library and selected model identity |
| `training.pause`, `training.speed` | `paused` / `speed` | Existing training session |
| `chat.send` | bounded `text` | Existing team chat command path |
| `console.submit` | bounded `text` | Existing console policy and parser |
| `lobby.host`, `lobby.join`, `lobby.ready`, `lobby.leave` | address for Join | Native lobby service |
| `feedback.save` | kind, summary, details, attachment selections | Existing local report writer and capture owner |

These operations are reusable owner commands, not native screen implementations.
The preview does not execute real console commands, save reports, open sockets,
alter settings files, load models or advance training. Its session/HUD changes
only update synthetic observations. Its IPv4 input check is deliberately a fixture
check; integration must retain the actual lobby's address validation.

Changing interface content requires no native build. Adding a new underlying
game operation may require extending a native owner's reusable validated API.
Novel physical simulation, device I/O, world-space projection/visibility, model
training and authoritative outcomes remain native. Existing semantic data and
commands should support many unrelated layouts without native edits.

## Integration gate

Integration requires a later user instruction. Before connecting this package:

1. Publish immutable per-view observations from existing owners, with stable
   semantic identities and capability/revision/epoch stamps. Keep physical world
   positions and native visibility/projection separate from chart illustrations.
2. Route typed requests through existing commands. Preserve profile persistence,
   controller ownership, capture/rebinding, same-frame releases, console policy,
   feedback capture and session cancellation. Use native revalidation at commit.
3. Replace fixture metadata with owner-provided setting/model/session metadata.
   Preserve pack-supplied labels and neutral model/policy identities, including
   missing or deleted definitions. Do not compile labels/selection lists into UI.
4. Connect procedural icons, buffers, minimap and world callouts through generic
   observed draw/mount primitives. Keep native visibility, geometry, GPU resources
   and synthesis; authored appearance and bindings stay external.
5. Qualify the normal title, settings, deployment, pause/resume, model selection,
   training and each battlefield, then replace the complete UI directory with
   the unchanged real game executable. Test actual profile save/resume, physical
   controller, audio listening and other platforms independently.

Model/policy selection is intentionally an identity plus observed metadata,
not a compiled list. The concurrent isolated `experiments/bot-scripting` work can
later supply those identities and diagnostics through the same owner boundary;
neither experiment is linked to the other or to the game here.

The current proposed bot boundary is
`../bot-scripting/interface-contract.json`, with its observation/command details
in `../bot-scripting/API.md`. Treat scripted policy identities separately from
the neural-model picker in the field preview. The policy owner publishes dynamic
IDs, labels and source fingerprints plus nullable default/faction/unit selections.
An explicit null must remain null. A missing stored ID must remain visible as
unavailable; keep its claimed scripted body idle rather than selecting a compiled
fallback. A later selection request must carry the intended profile/team scope,
nullable policy ID and expected package fingerprint for native revalidation at a
controller boundary. None of these policy requests is implemented by the fixture
host's `model.select` operation. Pilot diagnostics may be copied for inspection;
selecting a pilot must not automatically enable an overlay. Diagnostic visibility
requires its own explicit, validated request. These are future adapter contracts,
not an integration between the two experiments.
