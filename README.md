# Curved-world native prototype

An independent, exploratory C++20 battle sandbox by **Asterhallow Games**.
The title is provisional; the repository remains `placeholder-for-new-game`.

Windows x64 uses the free LLVM/MinGW toolchain, CMake and Ninja. Visual Studio,
an IDE subscription, a proprietary game engine and paid SDKs are unnecessary.
The original HTML is a reference, not the runtime.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools/test.ps1
.\Playtest_Prototype.bat
```

The build script downloads hash-verified tools into `.tools` and dependencies
into `.dependencies`; the first build needs internet access. Subsequent builds
reuse them. Normal output is `out/build`, with a runnable distribution in `dist`.
Compatible CMake configurations are reused; Ninja checks dependencies and only
recompiles changed source/header consumers. Compiler jobs are capped at four.

`Playtest_Prototype.bat` follows **Mandelrift V2's** source-copy workflow: it
builds a private source snapshot, retains incremental objects, and launches a
verified frozen runtime with separate persistent settings. Unchanged source
reuses a hash-verified bundle without recompiling. `-PrepareOnly` prepares it
without opening the game; `-Rebuild` makes a fresh private compilation. Details
and workflow tests: `docs/BUILD_WORKFLOW.md`.
The desktop launcher owns the player's playtest. Agent validation uses
`tools/playtest.ps1 -Agent` with a separate profile, cache and reports.

Choose Battle sandbox, Rimegate Valley, Coppermere or an enabled custom
battlefield from the same application. Backtick opens the developer console in
the hub and during play. **Rimegate Valley Playtest** and `Playtest_Valley.bat`
open the same game directly at Valley deployment. [Rimegate Valley](docs/VALLEY.md)

Battlefields share the same centered deployment and pause menu. Choose a
character, watch the battle, adjust team settings, or open **Settings**; during
play, **Battle actions** contains the actions available in that battlefield.
Escape returns through menu pages before resuming the battle.

Choose **Battlefields → Combat Arena** or type `coc arena` for a compact
five-kingdom fight with a cottage, a forge, and stone cover. Use **Team
settings** to run Scripted, Learn, or Frozen bots by faction.

Open **Settings → Graphics → Display mode** to choose **Windowed** or
**Borderless fullscreen**. **F11** toggles fullscreen when that key is unassigned.
The game remembers the display mode and restores the previous window size when
you return to windowed mode.

**Graphics** also has presets, scene resolution, scenery, actor and effects
detail, frame rate, and the FPS readout. A new profile starts with a
recommendation based on the active OpenGL adapter, CPU, RAM and display size.
**Apply Recommended** reruns the recommendation for an existing profile.
The battlefield menus also expose Graphics. Scene resolution applies to the
3D view while menus and HUD stay at the window's native resolution.

Open **Battlefields → Battle sandbox** and set **World curvature** above the map
list. The center is flat. From left to right, the signed radius goes from
−30 m to −128 m on the hyperbolic side and +128 m to +20 m on the spherical side.
Each geometry gets stronger toward its outer end. Flat space keeps the map's
authored hills and structures. Small spherical maps fit the authored terrain and
buildings onto a more compact globe. **Use map defaults** restores each map's own
geometry, including Sunward Basin's 96 m closed sphere.
Open **Battlefields** during a sandbox battle to apply a new curvature when
loading the next map.
Press **Tab** or controller **Back** to toggle the tactical map and see team kills,
live units and who holds each outpost.
**War council → World** has a **Weather** setting for Clear, Snow, and Rain.

`Launch_Prototype.bat` opens the existing distribution (builds it if absent).
For a portable package, run `tools/package.ps1` after a successful build and use
the executable in the ZIP without installing developer tools.

The main menu lets you **Play as character** or **Watch the war**, choosing a
battlefield, a faction from the active roster and a role. **Escape** opens the
menu. **F10** opens Send Feedback and saves reports to the active user profile.
Open the console with Backtick and type `coc testingroom` to practice or `coc`
to list available locations.
Select a unit and press **P** to possess it. **WASD** moves the unit.
**Left mouse/X** swings or casts the Cleric's Radiance, which heals an aimed
ally or fires a weaker damaging bolt at an aimed enemy. Hold and release
to draw a bow, charge an arcane bolt or load and launch a catapult. A short draw
looses a weaker arrow. The braced catapult shows first contact and holds its stone
if you aim inside 8 m. **Left Ctrl** raises a shield, zooms a drawn bow, or wards
an aimed ally. As an Arcanist, hold **Left Ctrl** or **right mouse** to preview
a rune on the ground and release to place it. A rune lasts 75
simulation seconds and triggers when a grounded enemy steps inside it. Each
Arcanist can keep one live rune. Tap **Left Ctrl** as an Oathkeeper to cast
Judgment at an aimed enemy within 10 m. Tap it on the Infiltrator to enter or
leave Sneak. A timed shield raise opens a counter. Hold **Left Shift** to sprint
and attack during a forward sprint to thrust. Reverse input
backpedals. **F1** toggles the saved first-person or third-person view. **Space** jumps
over low cover and onto courtyard stone tiers; **F6** pauses. Jumping has native
air control, ceiling collision and landing/fall damage. Siege equipment cannot jump.
The character HUD includes resource bars and a fixed whole-world minimap.
Hold and drag the tactical atlas in Watch mode to pan the camera. Character mode
holds the view at your fallen body and respawns you after five simulation seconds.
Choose a safe outpost or the castle exterior in the deployment menu. **P** returns
it to AI, retaining health, equipment and cooldown and ending automatic respawn.
The same transfer works for compatible modded units. Controls can be rebound.

**T** cycles units. With a controller: left stick moves, right stick looks,
**A** possesses while watching and jumps while possessed; **X** cycles targets,
**RT** swings or casts Radiance. Hold and release it to shoot a bow, charge a bolt or
launch a loaded stone. **LT** raises a shield, zooms a drawn bow or casts Ward
according to the equipped weapon. Hold **LT** to aim an Arcanist rune and release
to place it. Tap **LT** for Judgment or Sneak. **Y** recenters your character or
focuses the battle. **LB/RB** zoom the ground Watch camera. **Start/B** opens or
closes menus. D-pad/A navigates them.
D-pad down pauses; up opens maps. Hold the left stick button to sprint and
click the right stick to switch view while possessed. **View/Back** opens the
council. Controllers can connect during play.
Physical-device verification remains outstanding.

While watching, press **V** or click the left stick for free flight. Move with
**WASD**, arrow keys or the left stick. Use **R/C** or **D-pad right/left** to
rise or descend, and scroll or hold **RB/LB** to zoom in or out. Hold **Shift/RT**
for 3× speed or **Ctrl/LT** for one-third speed. Holding both gives normal speed.
Hold **right mouse** or use the right stick to look. **O** or the right stick
click returns to the overview.

Release a controlled body explicitly with **P**, its Release button, or Watch
the war in the menu. Focus, stick clicks and Escape preserve your character.
The upper-right counter updates its measured FPS and frame time average about
every three quarters of a second, in menus and play.
New preferences use unlocked rendering; VSync remains available in settings.
The inspector and session performance report identify the actual OpenGL GPU.
**Settings → Bot behavior** can train combat bots during play or use a
saved policy on the four regular maps, Rimegate Valley and Coppermere.
[Adaptive combat AI](docs/COMBAT_AI.md)

The **backtick (`)** key opens a dedicated developer console. Try `help`,
`units`, or `stats`; Up/Down recalls history, Tab completes and `clear` clears its bounded log.
It shares the native inspector's validated commands for spawning, possession,
actor values and diplomacy. The menu and console pause the world while open.
Click the visible world above the console to select any positioned RefId. Try
`player.getav health`, `player.restoreav stamina 25`, `player.setarmor heavy`
or `player.modpos z 2`. `setpos` and `modpos` edit one coordinate directly.
The complete supported command subset and object capabilities are in `docs/CONSOLE.md`.

Text starts at a readable 20px logical base, follows resolution/DPI and has a
persisted Text size slider in the main menu and council. Clerics and arcanists
have authored mana pools; martial units and catapults do not. The expanded
battlefields have larger, more widely spaced keeps and enterable villages with
glazed windows. Hollow
Moor has fog, fenced graveyards and a connected crypt with real surface
openings. Two lower tunnels link the barrow to a distant mausoleum. Explore
rooms and balconies, or watch companies muster and scout alternate routes.
Armor classes change damage and impact sounds; arcane bolts follow a straight
native line of aim, while arrows and stones arc. Landed siege stones roll,
push actors and lose speed on contact. Swords must cross a body
with the blade. Shields stop blade and arrow contacts, including while carried
at rest. Eye-level play has dedicated arms and equipment; the HUD shows
nearby damage, healing and blocks as floating text.

Controls, implementation status and measured evidence are documented in
`docs/STATUS.md`. Architecture: `docs/ARCHITECTURE.md`. Geometry and simulation:
`docs/GEOMETRY.md`, `docs/SIMULATION.md`. Content: `docs/CONTENT.md`. Native API
and actor values: `docs/LUA_API.md`, `docs/ACTOR_VALUES.md`. Procedural recipes:
`docs/RECIPES.md`. Dependency provenance: `THIRD_PARTY_NOTICES.md` and
`cmake/dependencies.lock.json`.

No project license has been chosen. Third-party components retain their own
licenses, distributed with the executable. All project changes remain local
until the owner explicitly authorizes publication. Generated builds, validation
output, downloaded tools and personal settings are excluded from source commits.

The normal client's primary interface is an editable package in
`assets/ui/interface/`. RML/RCSS define its elements and layout; Lua owns its
navigation and drafts. Set `CURVED_UI_PACKAGE` for a replacement directory and
use Ctrl+Shift+F5 to reload without recompiling. Native owners still validate
settings, deployment and player commands. See [the interface contract](docs/INTERFACE.md)
for the current production adapters and retained specialized tools.
