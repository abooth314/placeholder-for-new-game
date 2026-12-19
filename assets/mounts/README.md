# Mount Atelier and native riding

These are eight original procedural mount designs. The native game loads these
design, motion and sound recipes for riding. Its six playable humanoid roles
use the class-matched designs below. Every humanoid class can be selected with
every mount in the standalone workshop.
Matching editable portrait icons live in `assets/icons/icon_recipes.json`, with
their subjects set to the mount IDs below. The native character HUD uses them
for the mount button.

| Design | Suggested rider | Distinctive features |
| --- | --- | --- |
| Ironbound Destrier | Swordsman | Dark draft horse, steel barding and blue battle cloth |
| Mossrunner Hart | Archer | Branching antlers, dapples and a field roll |
| Dawnbell Ram | Cleric | Spiral horns, fleece and bronze bells |
| Starveil Lynx | Arcanist | Ear tufts, crystal horns and constellation tack |
| Sunvow Courser | Oathkeeper | Pale coat, warm plate and sunburst crest |
| Gloamfang | Infiltrator | Dark coat, fangs and long balancing tail |
| Flinttusk Boar | Any class | Tusks, bristles and weathered field plate |
| Cinderwing Drake | Any class | Folded wings, scales, horns and a barbed tail |

## Open and operate

Open `out/mount-atelier/Mount Atelier.html` in a local browser. No server or
network connection is needed. Choose a mount and rider, drag to orbit, and
scroll to zoom. The Mount and Dismount buttons play the authored transitions;
the timeline can pause or scrub them. Idle has breathing, a head and tail
motion, and an occasional weight shift. Move plays an in-place four-foot gait.
Use the cardinal buttons or combine the Strafe and Forward sliders to preview
arbitrary movement directions and magnitudes, including backwards diagonals.

With movement stopped, press Space or the **Space · Call** button for a
species-appropriate flourish and call. A moving mount must be stopped first.
The preview starts silent. Pressing a sound audition button or triggering a
call enables sound; the Sound control can explicitly mute it. Individual
footstep, tack and voice cues can be auditioned there as well. Automatic
footfalls are heard only after sound has been enabled. Keep the generated
`sounds/` directory beside the HTML file.

## Edit and rebuild

From the repository root:

```powershell
python tools/mounts/build.py
node tools/mounts/test.js
node tools/mounts/test-browser.js
```

The first command validates the input, generates the offline HTML and renders
18 deterministic 48 kHz mono WAV auditions. It needs Python 3, but the
already-built preview does not. The second checks the actual JavaScript pose
and gait evaluator with Node. The optional last command uses Windows Chrome's
local headless browser, software WebGL and muted audio to exercise the controls
and capture review frames. Set `MOUNT_CHROME` to an alternate Chrome path.
This is separate from the supported native C++ build.

- `designs.json` contains proportions, colors, visual features, gait tuning,
  class affinities and sound IDs. The body axis is +Z forward, +Y up, with
  mounting from -X, in local physical metres.
- `motion.json` holds distinct mount and dismount keyframes, shared gait
  timing, idle tuning and the stationary flourish. The animation evaluator
  and anatomical construction are editable source in `tools/mounts/`.
- `sounds.json` holds layered tone/noise patch and cue recipes. The offline
  builder uses the project's existing audio-draft evaluator. Generated WAVs
  are audition artifacts; the source recipes remain authoritative.
- The rider uses the existing six `assets/core/actor_art.json` recipes; those
  files are read when building the standalone HTML, not modified.

The native integration uses C++ procedural mesh and articulated-pose evaluators,
native terrain and structure footing, and spatial synthesized audio. Its
simulation owns stationary mounting, movement speed, dismounts, indoor admission
and Dazed. The canonical behavior is in `docs/SIMULATION.md`.
The Three.js viewer remains a flat, in-place authoring preview. Cinderwing uses
ground locomotion. Native physical-controller and audio-listening qualification
require separate device evidence.
