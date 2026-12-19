# Replaceable interface contract

The normal client loads its primary interface from `assets/ui/interface/`.
The package owns document identities, widgets, labels, templates, styling,
navigation, focus requests, confirmations and editing drafts. Replacing that
whole directory with another valid package requires no C++ compilation. Set
`CURVED_UI_PACKAGE` to use another package directory. **Ctrl+Shift+F5** reloads it
in the running client. Successful replacement resets presentation drafts and
navigation; native World state, preferences, models and player identity remain
with their existing owners.

The shared RmlUi host is initialized once by `AppRuntime`. Content views and
the existing rich F10 report form share its renderer, fonts, clipboard and
window-thread operations. The workshop uses the same package, Lua and retained
presentation implementation as the normal client. Its fixture host is absent
from production targets.

## Package

`interface.json` declares schema `1`, protocol `asterhallow.interface/1`, a name,
entry document, shell, stylesheet, text Lua presenter, documents and optional
templates, widget presenters and report service bindings. All resources use contained relative forward-slash paths. Absolute
resource paths, traversal, missing/oversized files and redirected links are
rejected. OneDrive cloud placeholders are allowed after normal byte reads.
The shell supplies `{{style}}` and an element with ID `content`. These are its
only native layout anchors. Document names, other element IDs and `data-action`
strings have no native screen meaning.

The normal stock package uses the optional `entrypoints` manifest table to map
semantic roles (`frontend`, `session`, `hud`, `loading`) to its own documents.
This mapping is Lua policy. A replacement may use entirely different identities
and structures. `experiments/interface-workshop/packages/live-replacement/`
contains an independent paper-style package with a `station` screen and a new
widget that changes the actual master-volume preference through admission.

RML/RCSS own presentation. Templates substitute scalar `{{fields}}`, always
escaped for text and attributes. Observed strings cannot create markup.

Session cards with automatic height give their content an intrinsic flex basis;
the controls must contribute to the card's measured height. The integration
fixture checks that Character and team and Join controls fit inside the visible
body, and opens deployment through a real pointer event. A mounted document or
visible heading alone does not qualify a usable battleground entry screen.

Pinned Lato fonts are installed with the runtime. Package resources are loaded into
memory. An optional `vectors` table names contained SVG recipe files (at most
16, 32 KiB each). The loader bounds and encodes them for the image primitive;
NanoSVG evaluates paths without scripts or external resource fetching. Native
observers can also supply prepared content-icon sources. Arbitrary image/font
imports and embedded scripts remain unavailable.

## Presenter and input

The Lua file returns `function(observed, event, manifest)`. It returns a table
containing `document`, `patches`, and `requests`, with optional `focus` and
`capture_key`. Lua owns only ephemeral presentation state. Observations and
events are copied into the VM. There is no writable World/profile pointer,
private filesystem, network, OS, package loader or game API in Lua.

The primary observation includes a `viewport`: density-independent width and
height, the current native font size and window padding in the same units, and
the pixel density. These are generic measurements. Lua owns the original
font-relative character card, action tile sizing and minimap safe-area layout,
including compact windows and enlarged text. Ward stripes are an editable SVG
recipe clipped by the authored meter; native observations supply absorption and
Dazed facts without selecting colors or geometry.

Events include `mount`, `open` with a semantic role, `refresh`, `activate`,
`change`, `back`, `shortcut`, `key`, and native `result`. Authored `data-tooltip`
elements opt into presentation-only `hover`/`unhover` events. DOM controls opt into
events with `data-action`, optional `data-value` and `data-field` attributes.
Form changes supply the control value and checkbox changes include `checked`.
Arrow keys inside a select edit that select rather than navigating away.
`data-submit` emits an action when Enter
is pressed in an editor. Standard RmlUi text editing and Tab traversal remain
available; Up/Down traverse buttons and Escape goes back. The D-pad or left
stick traverses controls with a dead zone and bounded hold-to-repeat. Left/Right
adjust sliders and closed selectors. South (Xbox A) activates the focused
control or opens a selector; Up/Down then edit its choice. East (Xbox B) closes
an open selector before going back, and Start goes back. The runtime opens and
refreshes devices on title/menu frames without consuming gameplay button edges.
Losing focus, unplugging, changing pages or opening the console/report cancels
held navigation. A rebinding draft
can capture the next key before global shortcuts. Actual binding conflicts and
reserved-key checks remain in `Input`.

The stock loading role presents a compact centered caption over the green chart
backdrop, with an optional progress message. It exposes no menu footer or Back
action, and its Lua navigation keeps the observational loading view in place.

| Patch | Required fields | Primitive |
| --- | --- | --- |
| `text` | `id`, string `value` | Escaped text |
| `value` | `id`, string `value` | Form value |
| `checked` | `id`, boolean `value` | Checkbox state |
| `image` | `id`, string `value` | Prepared content icon or bounded inline vector on an `img` element |
| `visible`, `enabled` | `id`, boolean `value` | Visibility/input admission |
| `class` | `id`, `name`, boolean `value` | Authored class |
| `property` | `id`, `name`, string `value` | Parsed style property |
| `meter` | `id`, fraction `value` | Authored fill width |
| `repeat` | `id`, `template`, scalar-object `rows` | Escaped repeated subtree |

Targets, types and repeat subtrees are checked before visible writes. Retained
documents preserve local text editing, scroll and focus; equal patches skip DOM
writes. Native input is queued until the owner supplies the current frame's
observe/admit callbacks. Closures over mode-stack locals are then cleared.
Nonmodal HUD controls consume only pointer hits on authored action elements;
normal movement and gamepad input continue to the gameplay input owner.

The stock presenter retains the last copied HUD observation. An unchanged HUD
refresh returns an empty patch list, leaving its existing RML controls and styles
in place. Changed values, capabilities or viewport and all input/open/result
events build a fresh plan. RmlUi continues updating, rendering and animating every
frame. This is stock Lua presentation policy; a replacement package chooses its
own refresh behavior and reload starts with fresh presenter state.

A replacement is staged in new contexts using copied observations and real DOM
patch validation for every retained role. Initialization cannot submit native
commands. Failure keeps the old package and contexts. Success releases them
only after all candidate views mount.

## Native admission

The same package can also declare `widget_prelude`, `immediate`, and
`immediate_entrypoints`. These contain external Lua presenters for existing
ImGui-based tools. The manifest maps semantic owner roles to arbitrary script
identities; the native host has no stock tool-page registry. Each presenter
receives copied observations and returns bounded batches of generic widget or
drawing operations and at most one admission request. Layout, labels, tabs,
dropdowns, drafts and control routing remain in Lua. Native editor callbacks
provide console completion/history; passive projection canvases remain native
rendering services.

The same generic vocabulary includes procedural drawing, resource-style value
bars, named frame-local anchors and measurements of the actual rendered window
or item. Measurements reset each frame; scripts can publish them for native
overlay placement and existing input diagnostics. A view can also request a
clipped native table source by its observed service name. The source stays with
its owner for that frame, contains at most 65,536 rows, and supplies at most 128
visible rows per fetch. Large saved-input tables do not enter the Lua VM in full.

The primitive host validates balanced scopes, table/tab context, dimensions,
formats and bounded drawing recipes before calling ImGui. A frame has at most
2,048 operations in 16 batches, scope depth 24 and 64 retained popup identities.
Hiding or replacing a view releases its popup capture. Native closures live
only for that owner's frame. RML views and widget presenters stage together on
reload; a candidate mount cannot submit commands, and failure retains the
previous complete package.

The reload shortcut also works when only widget views are visible. A malformed
live presenter retains its last valid picture and stops its input admission
until it recovers or is replaced. Faults belong to their individual views; a
healthy sibling cannot clear another view's error.

Every view has an `epoch`, `revision` and observed `capabilities` list. A request
must carry matching epoch/revision and an available capability. One command is
admitted per interaction. The native owner validates identities, types, bounds,
current availability and authority again. A successful command increments the
revision and publishes fresh observations. A rejected command changes no native
preference or outcome. UI enable/disable patches are presentation hints, never
authority.

| Owner | Capabilities |
| --- | --- |
| Preferences/input | `settings.apply`, `controls.bind` |
| Front end/session discovery | `session.prepare`, `session.launch`, `application.quit`, `map.select`, `geometry.set` |
| Arena library | `arena.select`, `arena.update`, `arena.save`, `arena.discard` |
| Deployment/match | `deployment.role`, `deployment.team`, `deployment.site`, `deployment.join`, `session.resume`, `session.watch`, `session.leave`, `session.restart`, `session.map`, `session.parameter` |
| Teams | `teams.update` for mode, model inheritance, class roster and eligible spawn pausing |
| Model library | `model.select`, and front-end-only `model.edit`, `model.copy`, `model.backup`, `model.restore`, `model.import` |
| LAN lobby | `lobby.host`, `lobby.join`, `lobby.ready`, `lobby.leave` |
| Player commands | `player.ability`, `player.mount` |
| Existing services | `feedback.open`, `console.open`, front-end `console.submit` |
| Console and chat editors | `console.draft`, `console.submit`, `console.close`, `chat.draft`, `chat.send`, `chat.close` |
| Native observer tools | `score.team`, `score.control`, `objectives.interact`, `inspect.*`, `diplomacy.*`, `guide.close`, `council.*` |
| Training presentation | `training.fast`, `training.pause`, `training.next`, `training.camera`, `training.leave`, `test.*` |

Adapters observe installed sessions, maps, factions, units and model identities;
they do not compile a stock page registry. Match-specific deployment and options
are typed DTOs and validated callbacks. Character HUD observations include live
pools, Ward absorption, breath, effects, abilities, bindings, costs, cooldowns,
mount state and selected target. Player actions use the existing validated World
queues. The UI does not implement a gameplay outcome.

The stock package preserves the original evergreen title and menu styling,
direct Scripted/Frozen/Learn selectors, checkboxes and compact resource/icon
HUD. Portraits and ability/mount pictures use the same prepared procedural art
as the native observer tools. Bindings, cooldowns, costs, low-resource/primed
states, mount progress and hover descriptions remain package presentation.
The shared cast bar observes native mount, bow-draw, siege-load and spell-charge
durations. The package owns its icon, brass frame, gold fill, ready text and short
completion/interruption hold. Changing the viewed identity clears that hold.
It does not create cast delays for instantaneous actions or own release timing.
Viewport dimensions are copied in density-independent units, so responsive
placement does not require compiled widget coordinates. Changing live pool or
cooldown values updates retained fields rather than recreating action buttons.

## Report and table services

The optional `report` manifest entry declares a contained RML document with a
`{{style}}` slot, up to four RCSS files, a Lua presenter and JSON bindings.
`controls` maps report service roles to actual document IDs; `navigation`,
`keyboard_actions` and `keyboard_letters` declare navigation and the virtual
keyboard. The summary role requires a native input and the details role a native
textarea. The stock report preserves its original green form. The replacement
fixture uses different actual report IDs, including both editors.

Report Lua receives copied kind/attachment observations and activation/change
events. It can request at most one bounded report operation: save, dismiss,
choose kind, choose an attachment or use a declared editor key. The existing
native services retain text limits, caret/selection, undo, offline spelling,
capture and asynchronous local writing. No network submission is exposed.
Package reload stages the real report DOM and editor types before publication;
a failed report stage retains the entire current package. An already open form
keeps its editors and draft. The next opening uses the accepted definition.

Widget tables can describe fixed/stretch widths, variable-height wrapped cells,
paired complex values, polar marks, help text and display/color maps. A native
table service exposes only count and bounded row-range reads. Typed input search
uses the complete saved feature schema; the packet is encoded only when the
visible table requests rows, and each request is limited to 128 rows. This does
not rerun inference, train, load checkpoints or inspect a different model bank.
Generic map hotspots choose the nearest declared point, with package tooltips
and validated focus requests. Native projection and procedural map art remain
passive services.

## Message limits

Each VM has 2 MiB tracked allocation and 100,000 instructions per load/call.
Text source is at most 64 KiB. Protected marshaling avoids Lua allocation errors
skipping C++ destructors. Messages have depth at most 12 and at most 256 members
per collection. Observations are at most 128 KiB, events/requests 32 KiB and
plans 256 KiB. A package has 1..48 documents of at most 64 KiB; templates are at
most 16 KiB. There are at most 192 patches and 64 queued input events per frame.
Styles/markup and native commands are validated separately.

## Migration boundary

The production paths currently use the package for the title, battlefield/map
selection, curvature, Arena authoring, LAN lobby, shared deployment/pause,
settings and bindings, team/model controls, loading and the shared possessed or
spectated character resource/ability HUD. The old native title page registry has
been removed.

Console/chat controls, battle/Arena score strips and standings, pack objectives,
Autonomous Training, AI Test Cell, native identity inspection, diplomacy, field
guide and War council now use the same package's Lua widget presenters. Their
native adapters retain command execution, chat policy, live object identities,
learner/checkpoint ownership, World validation, preferences and input binding.
Team admission is shared between the primary menus and War council.

Arena final results, spectator controls, sandbox controls/selection, the
battlefield editor and tactical-map composition also use widget presenters.
Coppermere, Timberline Gulch, Saltwake, Tideglass, Cinderlock, Kilnwater,
Stormglass and Rimegate Valley HUD composition now uses
the package, including their score art, status prompts, full-map panels and
results. World names, overhead resource bars, amenity prompts and floating
combat text use external drawing recipes. Native observers retain the physical
projection, visibility, overlap measurements and passive procedural map art.

Neural decision inspection, performance counters and aim captions also use the
package. The inspector retains classic outputs/targets/inputs/layers, native
search and request debugging, and Autonomous controls/objects/self/memory/typed
inputs/activation descriptions. Model backup pages retain native indices beyond
the first 64 files. The rich F10 form uses the report binding contract above.
There is no production native page registry selecting an old screen when a
package view is replaced. Retained native adapters are domain admission, text
editing, physical projection and passive procedural drawing. A few native
observer implementations remain available to isolated legacy regression tools.

Training, Test Cell and saved neural snapshot fixture frames qualify
presentation only; they do not establish learning quality or checkpoint
behavior. Native battlefield capture receipts qualify the mode states they
actually exercised. A changed camera/world state is not a pixel-matched visual
comparison.

Device support, other platforms, audio listening and performance need separate
evidence. Automated SDL input demonstrates the shared event/admission path,
not a physical controller or keyboard test.
