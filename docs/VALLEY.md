# Rimegate Valley

Open the main game and choose **Battlefields → Rimegate Valley**. Choose a role
and join the Iron Banner or Ashen Court. The AI fills the other field slots.
Open **Battle map** from deployment to inspect routes and objectives before joining.
**Watch the battle** lets both armies fight autonomously. **Return to title**
closes the Valley session and goes back to the front menu in the same window.
The Valley shortcut opens this session directly. Each army starts in a chamber
cut into the ridge off the pass road. The soldiers move up to their gate during the ten-second
countdown. [Build and private playtest workflow](BUILD_WORKFLOW.md)

Ground guards patrol short circuits within sight and reach of their flags.
Tower archers fire from their elevated posts. The stabled horses are neutral
actors that walk within the garrison grounds.

## Match rules

- Each side fields 40 playable soldiers. A separate allied garrison faction supplies the captain, four marshals, general and objective guards. Kill the opposing general or reduce its finite reinforcement stock to zero to win. Each field casualty costs one reinforcement. Losing the captain costs 24. Ordinary guard casualties cost no reinforcements.
- Approach an eligible flag and press **E**, **Xbox X**, or **PlayStation Square**. Stay within reach for two seconds while the flag is clear of opposing soldiers and guards. A contest or change of claimant restarts the channel. The assault then has its own timer. Defenders can reclaim their flag before it finishes.
- Graveyards secure after 15 seconds. Soldiers return in nine-second waves at the nearest secured graveyard to where they fell. An assaulted graveyard stops serving its former owners. The base muster is the fallback.
- A fortification burns after a 25-second assault. Its defenders lose 18 reinforcements, the matching marshal leaves the fight, and the general loses one tower ward. The ruin remains for the rest of the match.
- Both mines start neutral. Mines secure after 10 seconds and add two reinforcements every 14 seconds of control, up to the team's cap.
- Each held tower or bunker posts two longbow guards on its lookout floors and one shield guard at the flag. The longbow reaches 52 m. A field bow reaches 24 m. Each secured graveyard posts four shield guards, and each secured mine posts two.
- When an assault starts, any surviving garrison withdraws immediately. A successful defense posts a fresh garrison for the defending team. A captured graveyard or mine posts the new owner's garrison when its timer ends. A burned tower stays empty. This follows the ownership transitions in TrinityCore's Alterac Valley recreation. The Valley's 45-second recovery applies to guards killed at a site that stays held, once the flag perimeter is clear. [Alterac Valley node logic](https://github.com/TrinityCore/TrinityCore/blob/3.3.5/src/server/game/Battlegrounds/Zones/BattlegroundAV.cpp)

Set each side's starting stock on the deployment screen. The default is 160,
and `-1` makes an army's reinforcements unlimited. To change the current stock
and its cap in an active match, open the console with backtick and run `var` to
list the available settings. For example, `setvar valley.iron.reinforcements -1`
makes Iron unlimited, and `setvar valley.ashen.reinforcements 240` gives Ashen
240 tickets. These caps carry into a rematch in the current session.

Iron Banner's **Castellan Halvek** defends his courtyard with a warhammer, shield and Aegis. He has 1,000 HP. Ashen Court's **Cinder Warden Sereva** has 1,100 HP and fights with ranged cinder bolts and runes. Every standing tower multiplies damage taken by 0.8 and adds 12.5% of base attack damage. With four towers intact, a general takes 59% less damage from that protection and deals 50% more. Burning a tower removes its contribution immediately. The boss health bar shows remaining wards, and either general's death ends the battle immediately.

The objective layout comes from Blizzard's Classic description of the 40v40 battleground. Reinforcement attrition follows the later ruleset. The objective timers and stock were scaled for this prototype. [Blizzard's Alterac Valley guide](https://worldofwarcraft.blizzard.com/en-us/news/23237900) · [Blizzard's reinforcement tuning notes](https://worldofwarcraft.blizzard.com/en-gb/news/10048859)

## Controls

- **WASD** moves, mouse looks, **Shift** sprints, **Space** jumps. Use **left mouse** or **X** for the primary ability and **Ctrl** or **right mouse** for the secondary. **F1** switches view.
- **E** or the west face button (**X / Square**) activates a flag. **Tab** or the controller's **Back** action opens the battle map with objective ownership and assault timers.
- **Esc**, **F6** or **F4** opens the battle menu. **F10** opens Send Feedback. Choose a class and select Iron or Ashen to take over an existing soldier. If that class is waiting to respawn, you join its next reinforcement wave. **Watch the battle** returns your soldier to AI. The menu also has battle speed, volume and health bar controls for the current session.
- The character's pools, general health and reinforcements have fixed HUD positions. **Overhead resource bars** are on by default and follow nearby characters.
- In Watch, click a soldier or press **T** to cycle field soldiers, then press **P** to take control. **P** also releases your soldier. **WASD** pans, hold **right mouse** to look, and scroll to zoom. **F** focuses your selection and **O** returns to the overview. Click the atlas or an objective to move the camera there.
- Press **V** or click the left stick for free flight. Move with **WASD**, arrows or the left stick. **R/C** or **D-pad right/left** changes altitude. Scroll or hold **RB/LB** to zoom. Hold **Shift/RT** for 3× speed or **Ctrl/LT** for one-third speed. Hold both for normal speed.
- Press **backtick** to open the native console and pause the match. Click a world object to inspect it, type `help` for commands, and press **Tab** for completion. `possess` takes control of a field soldier and `release` returns to Watch. **Backtick** or **Esc** closes the console. [Native console commands](CONSOLE.md)

## Back passages and landmarks

Painted wayposts mark the branch entrances. Both ends of every branch meet
the main road. The battle map and exported atlas draw these routes in lavender.
Choose a district for a closer view, or select a landmark in the **Passages**
tab to jump to its district. In Watch, selecting an objective or landmark also
moves the camera there.

| Landmark | Route |
| --- | --- |
| Frostglass Grotto | Cross the middle on the west through a covered ice passage beyond the bridge approaches. |
| Mirror Tarn | Cross the middle on the east on a dry shore trail with a stone overlook. |
| Stonewake Ruins | Cut through a ruined courtyard on the inner side of the northern switchback. |
| Emberpine Camp | Follow the southern shelf through a winter camp with shelters and a hearth. |
| Northwatch Watergate | Follow the masonry aqueduct passage around Northwatch's main gate to the rear approach. |
| Cinderhold Postern | Follow the palisade passage around Cinderhold's main gate to the rear approach. |

## Authoring and validation

Export a north-up SVG atlas from the current battlefield layout with
`curved_world.exe --valley-atlas --output out/valley/atlas`. It shows the
main road, side trails, back passages, crossings, landmarks and objectives.

`src/modes/valley/landform.cpp` authors the rolling road, shelf trails and ridges
on a Fermi strip in the native hyperbolic metric. The generals' spacing uses the
roughly 1.92 km between their spawns in TrinityCore's published recreation of
Alterac Valley. District streets and building footprints keep their metre-scale
dimensions. Shelters, shrines, snow-covered pines and roadside stonework mark
the long bends. [TrinityCore's Alterac Valley spawn data](https://335.trinitycore.net/d3/dd4/battlegroundav_8h_source)

| Native measurement | Result |
| --- | ---: |
| Footprint length along the Fermi north axis | 2,120 m |
| Transverse width at a fixed north station | 640 m |
| Ground footprint | approximately 1.85 km² |
| Ambient geodesic between the generals | 1,914 m |
| Main road measured along the terrain | 2,950 m |
| Shortest route on the terrain graph | approximately 2,596 m |
| Main road elevation span and maximum grade | 53.6 m and 14.5% |

The Fermi chart gives a 2,804 m planar estimate for the same road. Its native
surface length includes the effect of curvature and elevation. The route
receipt also counts blocked samples along the direct ground geodesic.

`src/modes/valley/battlefield.cpp` places the forts, crossings, graveyards and mines. The mode reuses the castles, watchtowers, halls, stables, forge, shrine, houses and graveyard pieces. The gatehouse, bunker, mine, memorial arch, banner, burned tower, bridge deck, frosted pine and scree are editable recipes in `assets/valley/structures.json`. The guard units and longbow are defined in `assets/valley/guards.json`.

`src/modes/valley/woodland.cpp` dresses the lower woods with mature spruce and
silver birch, and the higher ridges with stunted pine, slate, and juniper.
Timber yards, quarry frames, and canvas camps mark the longer climbs. Their
recipes live in `assets/valley/woodland.json`. A fixed Fermi grid scatters the
woodland and understory in patches across the slopes and valley floor. Native
footing and route clearances keep the roads, passages, and flags accessible.

The six back passages share one authored centerline each across terrain grade,
trail surface, scenery clearance and atlas export. `src/modes/valley/landform.cpp`
contains their Fermi knots. `src/modes/valley/landmarks.cpp` places the scenery
from editable recipes in `assets/valley/landmarks.json`. The match receipt
reports each branch's measured surface length, maximum grade and greatest
transverse separation from the main road. The Valley test samples native
clearance and nearby connected graph nodes across each branch, then steers
infantry both ways through the three covered passages.

Frostbrook runs below two timber bridges with native deck support and graded
approaches. Driftstone occupies a wide courtyard by the stone causeway. The
chapel and crossing lodge remain on the banks. Coppervein's approach now
leaves the road behind Northwatch toward the northeast; Emberdeep joins the
southern Emberpine passage. Both have an interpreted short, bent gallery. The
interim mine and home-tower relationships, source evidence, and remaining 1:1
reconstruction work are in [Valley source-fidelity notes](VALLEY_SOURCE_FIDELITY.md).

Whitecap and Blackfrost sit on opposite outwork trails from the timber bridges.
Their flags and doors face the road. Icefall and Ashdrift sit on the opposite
side of the road from their respective towers, about 72 m from Driftstone and
60 m from the nearest tower flag. The two farmsteads are farther up the banks,
below the graveyards. The tower lookouts cover their own approaches. The
forward cemeteries give reinforcements a march back to either fight.

The gravel paths outside both bridges descend into shallow fords. Soldiers can
wade across and climb the opposite bank. Ripples follow soldiers on submerged
ground. The deeper channel under the decks keeps its separate bridge support.
Frostbrook continues from the western ravine
to Mirror Tarn, flowing under the Driftstone stone causeway between the timber
bridges. The measured main road follows the causeway deck at that crossing.

Memorial roofs provide solid cover through their eaves. Snow dusts the shingles, and the lanterns light the gate and nearby ground.

The generals' unit stats, attacks, articulated armor and weapon art are authored in `assets/valley/generals.json`.

Valley uses falling snow. The sandbox has a saved **War council (F2) → World → Weather** setting for Clear, Snow or Rain. Visible particles are depth-tested and check for solid cover above their own position. Snow remains visible through open doorways from inside.

```powershell
& .\tools\valley.ps1 -Capture
& .\tools\valley.ps1 -SimulateSeconds 240
```

Captures and match receipts go under `out/valley`. Capture audio uses the silent device. The capture verifies the runtime reinforcement command, takes a graveyard with an SDL virtual controller, and checks roster handles across a restart. `ctest -R '^valley$'` exercises route measurements, bridge and ford traversal, siege approaches, entrance and floor clearance, class and team transfers, observer mode, interrupted flag channels and reclaim, garrison allegiance, longbow hits, mine timing, every tower ward tier, boss attacks and both win conditions. It also marches a fresh field soldier from each deployment to Driftstone, secures the graveyard, and checks the soldier's next respawn there.
