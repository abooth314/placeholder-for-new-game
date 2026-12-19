# Content and external mods

Both shipped content and mods use schema 1 / native API 1. Paths resolve from
the executable's asset root, never from a hardcoded developer directory.
Normally assets/core contains the shipped pack; user/mods/<folder> contains
user-writable external packs. user/enabled-mods.json explicitly selects folders:

    {"schema":1,"enabled":["wardens"]}

The application loads core first, the selected bundled battlefield pack next
when present, and enabled folders in listed order. Each
pack.json declares id, schema, api, dependencies, replace and files. A dependency
must already be loaded. Namespaced definition IDs use lowercase letters,
digits, underscores, hyphens and a colon. Pack paths cannot escape their pack;
absolute paths and duplicate JSON keys are rejected. Unknown fields, enum names,
invalid numeric ranges, missing references and incompatible capabilities fail
with pack/file/definition context.

The loader constructs a complete candidate Catalog and validates all references
and Lua source before returning it. An exception cannot half-publish a catalog.
Duplicate records require replace:true and replace the complete record.
There is no field merge, hot reload, migration or arbitrary native plug-in ABI.
Restart the application to load edited content; rebuild the world for map
parameter changes exposed in the UI.

## Pack inputs and domain preparation

`Catalog::pack_sources` records the actual ordered selection as immutable
pack IDs, resolved roots and whole-record replacement permissions. Runtime
worlds retain the prepared content, rather than the temporary file loader.
Domain owners read through `PackInputs::read_optional` / `read_required` with
an explicit per-file byte bound. These reads are binary-safe, reject rooted
paths, parent traversal and Windows alternate streams, and resolve filesystem
links before enforcing pack containment. A directory or unreadable file is an
error; only an absent optional file returns no value. The selected bytes are
snapshotted, so a second read uses the same bytes and still enforces its own
bound. Files that change size during a read fail preparation.

Each selected pack may independently provide these optional module entry files:

| Entry file | Prepared owner |
| --- | --- |
| `modules/combat.json` | `CombatContent`: abilities, statuses and composed combat plans |
| `modules/matches.json` | `MatchesContent`: session rules and objective policy |
| `modules/landscape.json` | `LandscapeContent`: terrain/layout attachments and resolved recipes |
| `modules/visuals.json` | `VisualsContent`: effects, gestures, icons and presentation bindings |
| `modules/audio.json` | `AudioContent`: sound bindings, emitters and music routing |
| `modules/bots.json` | Bot policies, declared modules, nullable bindings and optional learned-controller setup; see [Bot policies](BOT_POLICIES.md) |

The module formats and their reference checks belong to their domains. Every
reference resolves relative to its owning pack through the same bounded input
set. A schema-v1 pack with no modules remains valid. Modules need no additional
field in `pack.json`; the existing explicit enabled-mod list remains authoritative.
Domain preparers process selected packs in order and apply the same complete
record replacement rule. The catalog invokes the landscape, combat, matches,
visuals and audio preparers on its unpublished candidate, then runs the existing
shape and definition checks. Landscape products are present before those checks.
The five prepared domain objects have shared, const, world-lifetime ownership.

The catalog fingerprint includes ordered pack IDs and replacement flags,
selected relative paths, presence/absence and exact bytes, plus the selected
scenario and map. Scripts and numeric attachments participate just like JSON.
Read order within a pack does not affect it; moving an otherwise identical
installation does not affect it. JSON whitespace and script byte changes do.
This versioned 64-bit content digest is an identity for deterministic inputs,
not a security signature. The temporary input set permits at most 4,096 selected
paths and 256 MiB in aggregate; a domain's individual attachment bound may be
larger than the ordinary 2 MiB JSON bound only when its format specifies it.
Core mount design/motion/sound inputs use a reserved shared-resource identity
and are included when the candidate contains mounted units.

Definition collections:

| Collection | Actual consumer |
| --- | --- |
| factions | Namespaced identities, display names and colors selected by a scenario |
| units | Values, capability composition, attack/appearance/behavior/equipment links, formation depth and reinforcement weight |
| attacks | melee, projectile, heal and unarmed (`none`) primitives |
| equipment | Source-owned actor modifiers applied to independent new instances |
| maps | Seeded terrain: reference radius, area scale, relief, rivers and palette. A river map can set `water_level` to 1–2.6 m to select shallow channels, broad dry terraces and raised causeways at that waterline. |
| scenario / scenarios / presets | Active roster, initial populations, reinforcement timing, outgoing relations and live diplomacy presets |
| behaviors | Relative Lua policy files returning bounded tactical functions |
| visuals / sounds | Procedural recipe evaluators described in RECIPES.md |

Unit policy fields are distinct: discover permits catalog discovery,
menu controls deployment-menu exposure, spawn permits native spawn requests,
reinforce controls automatic reinforcement eligibility, and capabilities
control legal mechanics. The UI requires discover+menu; native spawns additionally
require spawn. Reinforcements require spawn+reinforce and positive weight.
Hiding a definition does not remove existing actors or its capabilities.
The optional `jump` capability enables the shared native jump command. Its
`jump_speed` impulse is 0..9 m/s (default 6.3; zero disables it); gravity and swept body collision
remain native. Current humanoid compositions can jump; siege equipment cannot.
The optional `shield` capability adds physical shield interception and raising.
The optional `rune` capability gives an unshielded magical projectile caster
proximity-rune placement on secondary. It requires a mana pool of at least 24.
The core Arcanist authors this capability.
The optional `aegis` capability adds the shared protective ward to a melee
shield bearer. The optional `sneak` capability gives unshielded melee actors
the crouched stance and opening strike. The Infiltrator uses `sneak` and an
`offhand_visual` that alternates its authored primary attack between both
hands. The offhand recipe requires an unshielded articulated melee unit.
The optional `judgment` capability gives an unshielded melee unit an aimed
Secondary against hostiles. It requires at least 18 maximum mana. The
Oathkeeper authors this capability.
An optional `extra_abilities` object assigns native ability or projectile
attack IDs to `right_bumper`, `left_bumper`, and `both_bumpers`. Native
`abilities` records author a behavior kind, display name, optional `description`
(up to 320 UTF-8 bytes), cost, cooldown,
reach and kind-specific numeric parameters. Their costs use the unit's active
ability resource. Existing projectile records use their authored range and
mana cost. Units need movement capability, relevant equipment or capabilities,
and enough pool capacity. The adaptive policy receives the same three slots.
Optional `rigged` selects native presentation mounts for arms and equipment.
The optional unit `mount` field names a design from `assets/mounts/designs.json`.
Riding requires a posed, mobile humanoid. The catalog validates mount dimensions,
palette, sound references and ordered transition keys, and includes the mount
design, motion and sound recipes in its content fingerprint. The six core role
definitions assign their own unique designs.
Passive units can author an `animal` record with `motion` (`graze`, `crawl`
or `fly`), ellipsoid `body_center` and `body_radii` in local metres,
`respawn_seconds` and a catalog `death_sound`. Native habitat placements
instantiate them separately from the faction rosters.
An unarmed mover can reference an attack with `mode` set to `none`. The
optional `footstep_sound` selects a procedural sound for its foot contacts.
Stationary targets use an unarmed attack, zero speed, empty capabilities, and
disabled menu deployment and reinforcement. They can be spawned as ordinary actors.

Optional unit `armor` is unarmored (default), light, medium, heavy or fortified.
The optional `health_regen` fraction defaults to .02 of effective maximum
health per second. Mechanical units admit body radii up to 6 m for full-size
siege vehicles; other unit radii retain the 3 m ceiling. Native collision and
vehicle boarding/exit clearance use the admitted physical body radius.
`mechanical: true` disables passive health recovery and
eligibility for healing spells. The Catapult carries this flag.
Movers default to `stamina` 100 and `stamina_regen` 19. A zero capacity disables
sprint. Units can author `rage`, `focus`, or `energy` capacity in points with
the matching `_regen` rate in points per simulation second. A negative rate
drains the pool. `rage_per_melee_hit` sets the award for a damaging primary
melee hit on a hostile. The optional `initial_values` object accepts
`health.current`, `mana.current`, `stamina.current`, `rage.current`,
`focus.current`, `energy.current`, and `morale.current`. Pools default to
their authored capacities, and morale defaults to 1. For example,
the Swordsman authors `"initial_values": {"rage.current": 0}`.

Attacks accept `damage_type` normal (default), blade, pierce, siege or
arcane, and optional `impact_sound` referencing a sound recipe. Projectiles
can set `trajectory` to `arc` or `geodesic` (the default for magical shots).
Magical projectile primaries can set `minimum_charge` from 0 to 0.8 seconds.
The default is zero. Releasing before this minimum cancels the shot.
Magical `heal` attacks may author `hostile_damage`. This adds a geodesic bolt
using the same cast range, mana cost and cooldown as healing. The bolt uses
`projectile_visual`, `projectile_radius`, `flight_speed` and `damage_type`.
The Cleric authors both outcomes on `core:mend`.
An optional `minimum_range` in metres defaults to zero and must be below the
authored maximum range. Targeting and the actual first-contact sweep both
check that minimum in native ground distance.
See [matchups](SIMULATION.md#combat-matchups) for the native multipliers.

Map `area_scale` defaults to 1 and may be up to 6. It multiplies the intrinsic
ground disk area at the selected curvature. `keep_ring_fraction` places keeps
at a fraction of the expanded playable radius; zero preserves the legacy
placement. `keep_scale` scales the keep and foundation in native metres. The
three core layouts use 1.45. `rolling_hills` adds smooth local relief. `crypt` admits Hollow
Moor’s separate lower volume and surface apertures. `fog_density`, `fog_color`,
`road_color`, `ambient_light` and `underground_light` tune the atmosphere.
Recipes are under `assets/core/`; Hollow Moor’s assets are in `spooky.json`.
Map `geometry` defaults to `hyperbolic`. A `spherical` map requires an authored
`curvature_radius` in metres. `closed_ground` on a spherical recipe selects the
whole ground sphere. Spherical cap recipes have a 0.75L size limit. Sunward
Basin in `sunward.json` defaults to the closed sphere. The sandbox map picker
can apply hyperbolic, flat, or closed spherical geometry to each core layout.

Open `arena:` maps may declare `arena_controls`: one to three distinct building
indices, each with a `radius` (3–12 metres, default 7) and `capture_seconds`
(2–30 seconds, default 6). Their building centers must have clear supported
ground. The Arena match owns occupation and scoring; the terrain recipe only
describes sites. The `control_points` Arena rule enables the controls and sets
points per held post every two seconds. Zero keeps the map a combat-only field.

`keep_cellar` selects the keep and persistent cellar visuals and shares one
excavation across the active faction keeps. Its optional `ruin_visual` supplies
solid geometry at the keep's scale and orientation until rebuilding. The
ruin's recipe cannot register an outpost. Optional `buildings` lists up to three
neutral sites with a visual, display name, Fermi ground coordinates in metres,
yaw and pad radius. A site can declare its own `excavation`. Each excavation
specifies `bounds` and the smaller `opening` as `[minX, maxX, minZ, maxZ]`, plus
a negative `bottom`. All three are measured in the building's local frame.
The core maps place Hearth Inn, River Forge and Road Shrine in this layout.
`generate_scenery` defaults to true. Set it to false to place only the
authored buildings. Faction homes become open deployment areas, and the
buildings serve as neutral scenery and cover.

The enabled independent Wardens pack supplies a reusable mesh, travelling kit,
and `guardian.lua`. A mod-authored unit can link these by BaseId. The policy
guards an injured allied healer and uses `ignore_injured` to choose a flank.
The default deployment roster contains six core classes. `core:catapult`
remains available for authored content and native diagnostics.

Mods can author a unit's name, health, speed, attack link, colors, equipment,
spawn policies and Lua behavior. Restart to load the edited pack.
Compatible new compositions need no C++ rebuild. A new primitive such as a
mounted charge, spear brace, champion cleave, terrain
collision shape or new spell integrator needs a native capability/evaluator.

Budgets: at most 16 packs, 16 definition files per pack, 2 MiB per JSON file,
64 KiB per script, 64 unit definitions, 64 attack definitions, 86 static visuals
with 128 additional slots when loading a bundled battlefield, 16 posed visuals, 34 sounds with 12 additional slots
for a bundled battlefield, 16 behaviors,
64 faction definitions, 12 active factions per scenario, and twelve map records. Mesh parts, sound ranges and Lua have
additional limits in their canonical contracts. Diagnostics are local; there
is no mod download or network execution feature.

## Custom battlefields and rosters

Add a `sessions` list to an enabled pack's manifest to contribute entries to
the **Battlefields** menu. A session has a pack-namespaced `id` of at most 32
characters, `name`, `description`, and optional `order`. Lower orders appear
first. `map` selects a map recipe by BaseId. With no map, the entry opens the
shared sandbox map picker. A map-specific entry may name a `scenario`. Shipped
packs can also select a native match driver for their dedicated rules and UI.

Session parsing and discovery belong to the matches owner; the existing
`discover_sessions(assets, user, bundled_packs)` API delegates to
`discover_pack_sessions` with the same arguments. `SessionDef::rules_id` carries
the optional prepared match rule identity alongside the existing fields.
Pack rule schemas, validated match operations and native acceptance are in
[MATCHES.md](MATCHES.md).

```json
"sessions": [
  {"id":"example:crossing", "name":"Crossing Duel", "description":"Two armies at the river.",
   "map":"core:three_crossings", "scenario":"example:duel"}
]
```

A named record in `scenarios` lists the faction BaseIds in deployment order.
Each ID can refer to a shipped faction or one defined by the pack. `relations`
is a square matrix in that order with self-allied diagonal entries. The singular
`scenario` record provides the default roster. Existing records without
`factions` use the first declared factions in matrix order. Diplomacy presets
can declare their roster and appear in compatible sessions.

```json
"scenarios": [
  {"id":"example:duel", "factions":["core:iron","core:ashen"],
   "relations":[[1,-1],[-1,1]], "starting_per_faction":12,
   "deployment_script":"duel.lua"}
]
```

A map may provide `home_sites`, an ordered list of Fermi ground `[east,north]`
pairs in metres with one entry per active faction. Omit the list to use the
native ring placement. Native terrain validation checks ground bounds and
connectivity. The optional `deployment_script` is a bounded Lua setup function
that chooses initial counts for the declared roster. [Lua native policy API](LUA_API.md#scenario-deployment)

tools/author-starter-content.py is an optional one-time authoring example.
It writes only missing starter files and never runs during build/gameplay.
The checked-in JSON and Lua are the runtime authoring sources.
