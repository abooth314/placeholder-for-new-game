# Coppermere

Run [Playtest_Prototype.bat](../../../Playtest_Prototype.bat) and choose
**Battlefields → Coppermere**. Pick a role and join Blue Watch or Red Company.
The other slots are filled by the native AI.
**Watch battle** runs both teams. **Tab** opens the map, **F2** opens the scoreboard,
**F1** changes the character view, and **Esc** opens the pause menu. The
deployment, pause, and result screens have a **Return to title** action.
**Backtick** opens the console on every screen. The character's pools and team
resources are anchored to the HUD. **Overhead resource bars** are on by default
and can be toggled in Interface settings.

The top-center resource bars follow the paired layout in the 2020 Retail
reference. Blue Watch's tower crest is on the left and Red Company's
spear crest is on the right. Each team's landmark symbols sit below its
bar. An amber ring marks a contested base beside the claimant and solid
team-colored symbols mark bases that are earning resources.

Blue Watch gathers below Watch Hall above the Stables road. Red Company
gathers below Company Den above the Farm road. The 15 soldiers on each side
run to their gate during the ten-second countdown. Both halls are open on foot
through their front stairs and arched entries.

Stand within reach of a flag and press **E** to channel for eight seconds. Moving,
jumping, attacking, or taking damage interrupts the channel. A completed assault
puts the flag in contention for sixty seconds. The former owner can restore a
contested base immediately by completing a defense channel. The battlefield
feed names the soldier who claimed, assaulted, or defended each flag and the
team that takes it after contention. Synthesized brass cues accompany those
messages. Owned bases earn
10 resources every 12, 9, 6, or 3 seconds for one through four bases. Holding all
five earns 30 each second. The first team to 2,000 wins.

Fallen soldiers return in 30-second waves at the closest friendly base graveyard.
The camp graveyard serves teams without a secured base. Each district has a
rotating Swiftness, Renewal, or Fury pickup. Supplies return after three minutes.
Winged boots mark Swiftness, a green healing orb marks Renewal, and an armored
red fist marks Fury. These editable powerup recipes are shared with Gulch.
The scoreboard records team resources, eliminations, and local match rewards.
The deployment screen can enable bonus weekend rewards.
The prototype's classes use the shared native movement and water systems for travel.
The horses in the camps and at Stables are neutral actors that walk near
their pens.

**Enter** opens team chat. Send a message with **Enter** or close the composer
with **Esc**. Type `inc lm 3` to call three incoming at Lumber Mill. The
site names for calls are `st`, `bs`, `farm`, `lm`, and `gm`. An incoming call
marks a defended objective on your team's map. With a frozen team-chat model
installed locally, you can send natural requests like `need a healer at farm`
and corrections like `I mean GM` or `nvm`. Nearby teammates weigh those
messages against their orders, local threats and existing coverage.

Bots watch their approaches and call groups whose visible movement leads
toward a base the team is holding or contesting. Terrain, buildings, facing
and stealth affect what each observer can see. A call draws nearby reserves
while existing guards keep their posts. Reports expire 24 seconds after the
last sighting. Repeat messages for a sustained force are spaced by at least
28 seconds. A larger force can prompt an earlier update. Local combat uses
its own shorter range.
The character map shows allied soldiers and objective state.

## Development

The five flags, two gates, graveyards and supply points use native hyperboloid
positions with a 256 m curvature radius. The basin uses ground control
heights, trail profiles and water bounds in a Fermi chart with east drawn to
the right and north up. The mode tests compare ambient anchor distances
separately from traversed surface distances. The [research index](../../../docs/arathi-basin/README.md)
links the visual references and numeric legacy survey. TBC Anniversary
2.5.6.69546 supplies the placement, area and structure measurements. The
existing coarse terrain fit also used a later Classic-derived viewer.
Coppermere's authoring east is negative native Fermi X, so its 3D camera uses
the shared reflected-chart basis. The north-up view and battle map both place
east on the right without moving the surveyed anchors.

The perimeter follows the basin's outer rock faces, with a shorter playable
rim behind the camp shelves. The minimap for a controlled or followed actor
uses the seven surveyed terrain-area outlines with Coppermere between them. Those area transitions
are labels. The perimeter governs both ground and airborne admission.
An additional 1.25 authoring-chart-metre margin keeps actor centers away
from the fitted boundary. This affects admission only; the surveyed terrain
grade continues to use the original outline. The edge still contains visible
sloping terrain, so the margin should not be read as a rebuilt cliff wall.
The outer band now uses original ADT fans sampled at 3 m authoring-chart
spacing, quantized to 0.1 m normal height. This replaces the invented additive
outer ridge. The blend preserves interior route grades and foundations, then
applies the exact water beds. Eighty measured probes separately cover the
eight playable rim sectors and dry collars around the higher pools.
The lakeside track drops into the dry Gold Mine bowl, and the Mill stands
high above the lake. `hydrology.cpp` reconstructs all 19 freshwater mask
components at their 17 measured surface elevations. The four-triangle cell
fans retain the full surveyed bed, including the main lake's 12.55 m maximum
depth, the eastern pool's 26.00 m depth and the southeastern pond's 9.65 m
depth. The main lake surface is -0.0054 m in the native normal-height datum.
These heights use the existing 0.9144 m per source-unit conversion and the
map's horizontal fit; this is a curved-world reconstruction of the survey.

Explicit liquid faces clip each source fan against its own bed. This retains
the tiny corner-only pools and dry islands. The wholly buried mask remnant
stays dry. A separate type-2 boundary strip has zero measured depth and is
inventoried without adding a background ocean. A one-cell dry ring blends
the shoreline beds into the surrounding native terrain. The compiled data
and source hashes are recorded in `water_survey.json`; the external archive
is not needed to build or run. The shared simulation queries these same
bed heights, regions and surfaces for swimming. Swimming controls and
movement behavior are owned outside this water and terrain pass.

The worksite recipes in `content/worksites.json` use local physical metres.
Their foundations and entrance bearings are in `landform.hpp`. Stables
has a turnout and rail paddock. Blacksmith has two entrances across its
workroom, with an offset back doorway and a separate hearth. Farm has a
tripod windpump and a braced grain tower at surveyed prop positions above
the furrows. The Mill deck climbs under the saw roof and a timber hoist
stands by the workyard. Inside the mine, two ramps descend to a gallery
that turns through a braced passage into a broader rear chamber. One
surface opening serves the route. Connected covered cuts and authored
floors keep the hillside and mine walkable at their respective heights. The
rear chamber now has a 32 × 30 m floor and a higher stone roof, with its
excavation and side walls refitted together. Its existing fitted fixtures are
retained, with procedural ties to the raised ceiling.

The Farm, Stable and Forge windows have apertures in the native walls and
matching interior/exterior frames. Their translucent panes are visual only,
so sight and projectiles can pass through the openings. Local daylight is an
approximation driven by the fixed daylight direction and weather; it is not a
moving shadow simulation. Four Farm loft barrels and two Stable torches use
active legacy attachment families. Farm's X/Z dimensions were fitted by
0.86/1.12 and Forge's by 0.90/1.35, with corresponding foundations and Forge
fixtures; the resulting buildings still differ from full source envelopes.
The Farm's shaped roof has conservative hidden collision sections to shelter
the room and stop shots from above; they approximate the visible curved roof.
The Mill has a walkable rear arch, a stone work floor and a raised wooden saw
platform. Its timber, lanterns and stock are editable procedural parts. Some framing and
firebox details draw on the separately identified 2019 artist portfolio, not
on a claim of exact legacy furnishing parity. The Farm tool shed is shifted
4.5 authoring-chart metres east from its survey-fitted point to clear the
fitted farmhouse wall and window.

The two starting halls in `content/camps.json` use the same local frame for
facades, steps, doorways and room floors. The entry turns through the
tower-base room before reaching the hall. This follows the legacy portal
sequence at a scale fitted to the starting shelves. Their later 1.40 × 1.18
horizontal expansion also refits the foundation, entrance stairs, tower and
hall-side rails while preserving the gate locations; the retained source
portals motivate the approximately 4.196 m exterior opening. Company Den's
rear floor and enclosure extend farther than Watch's, with matching roof,
footing and rail adjustments; the existing dais and lights stay in place.
Furnishings draw on
the placed legacy active set: two entry lanterns and four chandeliers per hall.
The earlier analogue furniture was removed after confirming that its source
variants are inactive. Active Forge and Mine fixtures use room-fitted editable
recipes in `content/interior_fixtures.json`. `content/uppers.json` adds compact
tapered towers with broad clock chambers, a bent sawmill roof with dormer and
open ridge turret, and a capped, bent Forge flue. These modules are measured
independently from the compact usable ground-floor plans. The tower and Mill
preserve source-like silhouette ratios at the native room scale; their full
source height remains underfit. Their visual envelopes do not establish
reachable upper storeys or source roof collision.
The Mine entrance's measured excavation rim has a solid procedural rock
cover above the existing gallery ceiling; it is an adaptation, not a copy of
the original mesh.

The Stables and Farm crossings use the higher stone arch. Both island
crossings use the lower arch with chipped parapets. Each uses one native
frame for the bridge, graded landings and map marker.
The Stable bridge's corrected landing grade blends only above the local water
surface. Both high arches have short supported stone approach aprons. These
meet the restored banks while preserving the surveyed submerged bed and the
clipped zero-depth shoreline.
Bridge widening updates the procedural solids, walk surfaces, dry approaches
and scenery clearance together. High-bridge base width is 16.082 m; the low
base is 14.500 m with fitted 1.12/1.10 instance scales. The low bridge's later
longitudinal fit also updates its surfaces, navigation points and graded
landings together; see the [fidelity continuation](../../../docs/arathi-basin/crossing-forge-continuation-20261120.md).
The source/native dimension table records base and placed widths separately. Manual native
crossing tests cover both directions and two additional lanes on each bridge,
and source-bed assertions extend beneath the wider deck.
The battlefield samples procedural cobble coverage around the workyards and
soil between the Farm rows. Shore rocks, verge plants and the props at each
worksite have native placements. The iron camp gates leave both approach
sightlines visible during preparation. Their open leaves stand clear of the
crossing after the countdown. Team-colored flag beacons follow the same
visibility delay as the banners.

`details.cpp` and `detail_placements.inc` add 374 small-object placements
fitted from the legacy survey. All seven graveyards have varied headstones
and burial mounds. The five objective graveyards have broken stone enclosures
and monuments. Field fences follow the irregular surveyed runs. Their rail
variants and starting-compound rails fit local ground grades in 1/8 increments;
short collision sections approximate the same slopes. Mutually nearest field
rail ends separated by less than 0.8 physical metres are joined, and nearby
loose field posts are fitted to rail ends. Larger route openings and distant
markers remain. The Farm's
well, scarecrows and wagons, the small tool sheds and privies, the Mine's
water wagon, and the Mill's stumps, bare trees, workbenches and loose timber
use editable recipes in `content/details.json`. Native terraces keep the
graveyards and the Farm's rear boundary grounded. One Mine wagon is offset
four metres from its reference origin to leave its pickup accessible.

The two rear camp mouths use short, closed native alcoves with supported
floors, terrain cuts, stone walls and lanterns. They do not recreate the
reference exits. Sixteen waterfall links use layered translucent procedural
ribbons, lip curtains and foam in `content/waterfalls.json` and
`content/waterfalls-east.json`. Their endpoints meet the surveyed upper and
lower water surfaces. The profiles follow the surveyed benches before
descending the cliffs. The links and sheet widths are
inferred visual connections between the northwest and southeast pool chains;
original sheet geometry and flow behavior remain approximate. The water
finish animates procedurally. `detail_landform.cpp` owns the tunnel aprons;
`hydrology.cpp` owns the measured beds, liquid masks and surface levels.

The grass blade layer repeats short procedural tufts in patches on meadow
ground, banks and the shoulders of paths. The placements follow the render
surface and leave paths, active yards and cultivated rows clear. For a later
winter variant, construct `Battlefield(false)` to omit grass blades, sedge,
shore reeds and the grass blade marks in the ground shader. Trees, shrubs and
the authored farm props are independent. To compare the bare terrain in the
existing diagnostic, add `--coppermere-no-grass` to `--coppermere-diagnostic`.
Source-positioned scenery in `fidelity_placements.inc` includes 156 living-tree
origins and 2,255 plant origins before native clearance admission, plus floats
and small work props. Its three editable oak families use measured full mesh
heights and source minimum-Z root offsets. Building, objective, spawn and
crossing clearances omit conflicting instances rather than moving their source
origins. Per-run metadata records admitted and omitted counts.

```powershell
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-diagnostic')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-match-diagnostic')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-water-diagnostic')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-fidelity-diagnostic','layout')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-fidelity-diagnostic','exteriors')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-fidelity-diagnostic','bridges-forge')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-fidelity-diagnostic','fine-review')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-fidelity-diagnostic','fence-light')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-fidelity-diagnostic','lighting')
& .\tools\playtest.ps1 -Agent -GameArguments @('--coppermere-entry-diagnostic')
& .\tools\build.ps1 -BuildDirectory out/build -Target curved_coppermere_tests -Jobs 4 -NoInstall
$toolchain = (Resolve-Path .tools/llvm-mingw-20260616-ucrt-x86_64/bin).Path
$env:Path = "$toolchain;$env:Path"
& .\out\build\src\modes\coppermere\curved_coppermere_tests.exe (Get-Location).Path
```

Use the shared build gate with one coordinated writer and at most four compiler
jobs across all map owners. Agent evidence belongs in a separate task directory.
The same native test executable accepts bounded `--terrain-audit input.csv
output.csv`, `--grade-audit input.csv output.csv` and `--liquid-audit output.csv`
inspection modes. `curved_coppermere_visual_audit` measures the actual CPU
landscape triangle planes without a window or GPU context. The CSV schema,
source derivation, bank-stage residuals and observer cost comparison are in the
[local detail study](../../../docs/arathi-basin/local-detail-20261118.md).

The main client loads the mode's pack when entering a match. For a build
without Coppermere, configure with `-DCURVED_BUILD_COPPERMERE=OFF` and install
into a fresh runtime directory. This omits the native match, client and tests,
the battlefield menu entry and its content pack. Clean runtime installs also
exclude the research index. Existing runtime directories can retain stale
files after an overlay install.

[Provenance and removal inventory](provenance.json) names the remaining
publication cleanup, including shared synthesized cue recipes, shared icon
records and aliases, and source and documentation references. Review the
listed project recreations and external research with the owner before
publication. The mode uses repository recipes and compiled authoring data at
runtime. The archive on `D:\Battleground Research\Arathi Basin` supplies reference evidence.

Research and validation for this battleground use offline client data, public
sources, footage, reference viewers and the prototype renderer. Do not launch
World of Warcraft, directly or through a launcher, or enter the game for this
work. Offline reading, parsing, scraping and extraction of installed client
files are permitted by the owner's instruction.

The survey records client geometry and placement. Classic live collision,
the original perimeter tunnel exits, precise roof and ledge traversal,
and original walkable upper rooms remain unverified. Selected attachment
identities are measured; their positions are adapted to the compact native
rooms. The documented prep timer,
movement, lake traversal, native HUD, and synthesized signals use the
prototype's implementations. Remaster footage provides context where
identified in the research index.
