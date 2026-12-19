# Timberline Gulch

Open **Battlefields → Timberline Gulch** from the prototype's title screen.
Choose a class and join Moonwood Guard or Ember Axes. Native AI fills the other
slots on both teams. **Watch the battle** starts a match as a spectator.

- **B** interacts with a flag by default. Take an enemy flag, return a dropped
  friendly flag, or drop the flag you are carrying. The shared **Activate /
  interact** binding takes precedence when it has a key assigned.
- Carry the enemy flag back to your stand while your own flag is home. Three
  captures win. Both flags reset after a capture. Defeated soldiers return in
  waves about every 30 seconds at their team's graveyard.
- **Tab** opens the battle map. The tunnel runs into the flag court beside the
  corner room, where a clear pane looks out over the hillside. The graveyard
  path leads to the lower lobby door. From midfield, the outer ramp branches
  to the right of the tunnel mouth and curves counterclockwise up to the
  terrace. Just inside the mouth, the tunnel passes beneath walkable terrain
  and the fence along its crest. Farther uphill, the ramp crosses above the
  tunnel at the height of the upper connector and balcony. A short rise
  outside the lobby and the indoor ramp also reach the connector. The balcony
  overlooks the flag court above the window-room doorway. A separate path
  branches from the tunnel and climbs around the rock shoulder to the roof.
- Each tunnel has a recessed room with a winged-boots speed pickup. Restoration
  orbs and armored Fury fists are inside the four midfield huts.

Both tunnels run through complete excavated volumes below continuous hills.
Their paving owns the lower walking supports; the terrain above remains solid
and can be walked on independently. The mouths and the two side exits are the
surface openings. The speed rooms remain inside the covered volume. The upper
galleries have collision-backed canopies, balustrades, inset paving, planted
ledges or logging supplies, and approach lights. The balcony drop and the
right-hand roof route remain open. Earth beneath the two upper crossings is
fitted to the native paving planes, so the hill cannot protrude through the
deck. Loose boulders settle across their footprint and avoid near-vertical banks.

Quieter side areas include carved woodland stones, planted grave markers and
rear boundaries, provisions near the forest camp, and dressed logging workyards.
All four pickup huts have decorated rear walls, roof headers, side shelves and
small corner stores. Their centre routes stay clear. The hoists have bound timber,
winch drums, pulley housings and rigging, and the mill has tools fitted to its
existing bench. These details are placed in `src/modes/gulch/details.cpp` using
native ground samples, route clearance and the existing structures' frames.

The woodland uses the pinned Retail tree/stump survey fitted to the existing
flag-aligned chart. Each accepted instance retains its fitted origin, heading
and source scale. Native route, resurrection and structure clearances can omit
an instance; diagnostics record that decision rather than shifting its origin.
Broad layered woodland crowns, rounded violet crowns, flat golden acacias and
field stumps use consistent procedural family shapes. Family heights remain
footage estimates because the archive does not supply original Retail M2 faces.
The fitted data and qualifications are in `warsong-gulch/tree-layout.json`.
Two surveyed WMO trunks use separate broad hollow-stump recipes, including
their buried-root offsets. Render-face measurements place the cut near the
top, so these have shallow supported cuts and thick rims rather than deep
shafts. The living tree families use smaller irregular leaf clusters within
their existing crown envelopes, and keep the source's individual instance scales.
Five surveyed camps have locally smoothed native entry grades, longer buried
pole feet, cloth seams, ropes, bedrolls and corner stores. Elevated source bowls
whose original support is absent are explicitly omitted from the native aisle.
The [finer-detail follow-up](warsong-gulch/fidelity-followup.md) records these
adaptations and the remaining M2 proportion limits.

The [source placement audit](warsong-gulch/reconstruction-audit.md) independently
checks axes, ownership, graveyards, camps and workyards. Both base owners were
correct. The graveyards now use the retained Retail positions and lower shelves,
with corrected downhill and homeward branches. A separate open gazebo stands
on the high woodland shelf east of Moonwood; the curved graveyard-side gateway
remains its own landmark. Source-fitted tents, hoists and small furnishings
replace estimated arrangements. Explicit clearance omissions retain their
source origins in diagnostics. The terrain uses 2,340 Retail relief controls;
the native tunnel, crossing and roof supports retain their separate contracts.
Small exposed intersections of the surveyed liquid cells remain shallow and
walkable. A decorative waterwheel is still an unverified visual gap.

The [base follow-up](warsong-gulch/base-fidelity-20261120.md) records the
source's two Silverwing corner-room connections and the Warsong saw area. The
native corner arch now has two physical openings; a supported Ember work bay
stands beside the upper ramp. Both are compact adaptations of the larger,
asymmetric source forts.

The [upper-approach pass](warsong-gulch/upper-approaches-20261120.md) adds
distinct stone-and-plant and timber-and-palisade gateway details to the two
upper roads. Individually grounded walls, planters, lamps and rails follow the
existing approaches without replacing their terrain support. The Ember timber
that projected into the upstairs opening has been removed. The Moonwood
roof-path well now sits on a small native terrain shelf with its stone base
above ground and its solid footing below it.

Gulch and Coppermere use the same editable powerup shapes, generated by
`tools/battlegrounds/author_powerups.py` into their own packs. Their non-solid
models bob and rotate with native simulation time. Contact, disappearance,
buffs and respawn timing remain owned by each match.

Open the console with **Backtick** and enter `var` to see the current match
values. The two capture counters and the winning target are writable.

```text
getvar gulch.moonwood.captures
setvar gulch.moonwood.captures 2
setvar gulch.ember.captures 1
setvar gulch.captures_to_win -1
```

Use a positive target for a finite match. With `-1`, flag captures keep
counting and resetting both flags. **New battle** clears the captures and
keeps the selected target until you leave Gulch.

Bots use the same flag reach and line of sight as players. Runners attack the
flag rooms, teammates escort a carrier, and recovery groups use recent team
sightings to intercept a stolen flag. When both flags are away, more bots
push toward the opposing flag room. After resurrection, the hall guards
head back through the side lane while the other bots spread out on the
downhill path to midfield.

Use `coc fieldgulch` for a spectator match with **Field • Trained squad**
on Moonwood. The console exhibition uses temporary team settings.

**Autonomous Complex v1** and **Field** each choose their own objective and
movement. The adapter supplies flag stands, flag state, supplies and carrier
sightings, and validates the exact object selected for an interaction. It does
not assign a runner route or take or return a nearby flag for these pilots.
Carrying a flag keeps the model's normal controls active. The native mount,
concealment, reach and capture rules still apply. Supply buffs collect on native
physical contact. An unseen hostile carrier's current position is excluded:
public stolen-flag state retains the stand, while carrier movement requires a
visible contact or its aged observation. Other bot models keep the existing
native assignments.

## Reference and scale

The presentation targets the Retail remaster, using the
[Warsong Gulch research archive](warsong-gulch/README.md). Native routes and
stacked supports retain the Classic-derived layout fit. The two reference flag
positions are 626.16 yards apart in plan, or 572.56 m at 0.9144 m per yard.
The native flag locations are fitted to that separation with a 256 m
hyperbolic curvature radius. The terrain is authored in a flag-aligned Fermi
chart. The chart stretches across the valley, so a coordinate difference
away from the flag axis is an estimate of travel distance. The simulation
measures walking, collision and interaction in native metres.
[Reference flag and supply coordinates](https://github.com/azerothcore/azerothcore-wotlk/blob/master/src/server/game/Battlegrounds/Zones/BattlegroundWS.cpp#L443-L453)
[Graveyard coordinate table](https://trinitycore.fandom.com/es/wiki/WorldSafeLocs.dbc)
[Terrain survey](https://www.60.tools/map/terrain/489)

| Reference view | Detail used |
| --- | --- |
| [Horde base at 04:30](https://www.youtube.com/watch?v=hCdzetaf1yY&t=270s) | Heavy timbers, spiked perimeter, dry banks and the low stone-and-timber approach |
| [Midfield at 06:10](https://www.youtube.com/watch?v=hCdzetaf1yY&t=370s) | Long open sightlines with stumps and broken equipment |
| [Alliance hut at 08:55](https://www.youtube.com/watch?v=hCdzetaf1yY&t=535s) and [base at 11:10](https://www.youtube.com/watch?v=hCdzetaf1yY&t=670s) | Purple roofs, forest cover, green rock and pale grave markers |
| [Druid entering the upper connector at 00:46](https://www.youtube.com/watch?v=cqGyXkFGr_s&t=46s), [Horde tunnel at 09:50](https://www.youtube.com/watch?v=cqGyXkFGr_s&t=590s), [speed pickup at 09:55](https://www.youtube.com/watch?v=cqGyXkFGr_s&t=595s) | Connector approach and balcony drop, braced tunnel with a pickup recessed beside a post |
| [Druid entering the Horde tunnel at 09:44](https://www.youtube.com/watch?v=cqGyXkFGr_s&t=584s) and [Classic ramp and forecourt at 04:04](https://www.youtube.com/watch?v=FPhhUcmxShc&t=244s) | Open ground in front of the tunnel, pitched entrance with tusks and braziers, separate ramp gate, and raised terrace with distinct lobby and connector openings |
| [Classic battleground guide at 03:30](https://www.youtube.com/watch?v=FPhhUcmxShc&t=210s) and [Horde flag room defense](https://www.youtube.com/watch?v=h1FtWPTtxyg&t=4s) | Recessed flag stands, window room, lower lobby, upper connector and balcony below the open roof rim |
| [Xyth's roof and hut footage](https://www.youtube.com/watch?v=HY_7Navr6yo) and [annotated Classic map views](https://www.wowhead.com/classic/guide/classic-wow-warsong-gulch-advanced-map-strategies-wsg) | The roof path turns around a rock shoulder. The two roofs use different cover, and the graveyard path and outer ramp approach the halls at different elevations. |

The terrain atlas supplies coarse relief controls. Covered floors, the two
side chambers and the grades at the connector and roof are hand-fitted from
the footage. The upper ramp uses a native support where it crosses over the
tunnel. The flag-room and exterior spans are estimates. The structures and
props are editable procedural recipes in `assets/gulch/scenery.json` and
`assets/gulch/remaster.json`, `assets/gulch/trees.json` and
`assets/gulch/landmarks.json`. These add swept
purple and red roof skins, carved courts, towers, gateway, gazebo, camp tents,
rooted forest trees, hollow stumps and logging-side acacias.
The [provenance/removal inventory](../src/modes/gulch/provenance.json) records
intentional Warsong resemblance and shared references that need review before
distribution. The [parity qualifications](warsong-gulch/README.md#qualification)
explain the remaining differences from the source map.

The 10-player teams and three-capture rule follow the Classic announcement.
The prototype uses its own combat classes, a ten-second preparation phase
and native movement. [Blizzard's Classic announcement](https://worldofwarcraft.blizzard.com/en-gb/news/23237900)

## Verification

`tools/test.ps1` includes the Gulch domain fixture. It checks flag return and
reset ticks, score admission, player and bot respawn waves, supplies, and
possessed movement on all six main approaches. It also walks the window room,
each lobby and connector, both forecourts, both roof paths, both drops into the
flag court and the two pickup chambers. It walks the terrain over both tunnels
and attempts to jump the crest fences. Native bots exercise the connector and
exterior roof paths. Dense tunnel checks verify clear lower air, separate
support, intact ground, solid cap thickness and blocked upward sight. A native
Archer jumps off both sides of each tunnel landing and walks back. The
excavation fits inside the paving and its exposed shoulders meet the bank.
The test covers a fall that left a flag carrier four metres below the path.
A possessed soldier walks both complete upper perimeters in both directions
beneath the canopies. Separate native bots traverse each complete buried tunnel
outward and homeward with the alternative hall exits closed. Both upper crossing
decks have dense support and terrain-clearance checks.
The furnished hut loops, mill floor, shallow stump cuts, all five camp entries
and woodland alcoves also have possessed walking checks. Diagnostic side-area
views cover every perimeter sector, rear roofs, side windows, the gazebo
underside, all five camps, graveyards, glades,
all four hut interiors and backs, the mill, hoists and the broken-cart corner.

```powershell
& .\tools\playtest.ps1 -Agent -GameArguments @('--gulch-diagnostic','--width','1440','--height','900')
```

The diagnostic saves the deployment screen, tactical map, field, entrances,
flag rooms, lobbies, window rooms, tunnels, pickup chambers, roof paths,
balconies, graveyard pavilion, logging yard, both compound approaches, the forest,
logging terraces and an unlimited match after a fourth capture to its isolated run directory.
Additional views inspect both buried passages, their hills, the upper galleries,
the roof courts and the upper approaches.

```powershell
& .\out\build\curved_gulch_tests.exe (Get-Location).Path ai 489057 1200
& .\out\build\curved_gulch_tests.exe (Get-Location).Path unlimited 489057 1800
```

The optional fixture arguments set the simulation seed and duration in
seconds. They log captures, flag actions, waves, pickups and failed path
searches. Add `moonwood` or `ember` to reserve one slot for a stationary
player while the rest of the roster uses native AI.
