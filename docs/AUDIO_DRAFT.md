# Procedural audio draft

The numbered cues have editable recipes under `assets/core/audio/` and are
synthesized by the native client at startup. The offline renderer uses those
same recipes with its own deterministic noise and phase sequence.
Render them with Python 3 from the repository root.

```powershell
python tools/render-audio-draft.py
Start-Process out/audio-draft/index.html
```

The renderer uses the Python standard library and writes 48 kHz, 16-bit PCM
previews under `out/audio-draft/`. Each numbered cue has a mono WAV. Three
stereo scenes audition a siege flyby and dirt impact, a walk from Hollow Moor
into the crypt, and a courtyard skirmish. Use headphones for the stereo
examples. The page supports search and automatically repeats marked loops.
`manifest.json` records channel counts, sample lengths, levels, and SHA-256
hashes. Use `--output out/audio-draft-comparison` to keep a second render.

## Editing

- `patches.json` defines the source sounds using filtered noise and resonant
  partials. Attack, release, and decay are in seconds. A tone can sweep
  between two frequencies. Optional modulation controls amplitude variation.
- `cues.json` sets the duration, playback placement, preview peak, and layers
  for each numbered cue. Layer offsets and repeat spacing are in seconds.
  Playback speed shifts pitch and duration together. Repeats vary timing,
  pitch, and gain with a deterministic seed. Loop boundaries are crossfaded.
- `tools/audio-draft/scenes.json` stages offline tracks from the cue bank. Each path keyframe gives
  time relative to the start of the track, stereo pan from left to right
  in [-1, 1], and distance in metres. The audition mixer uses distance
  attenuation, ear delay, and filtering. Preview peaks are authored for
  auditioning. In-world levels would depend on distance and priority.

The diplomacy preview plays the ally, neutral, and enemy motifs in succession
at 0, 0.72, and 1.44 seconds. Pattern previews such as sprinting and company
marching demonstrate cadence using repeated layers.

## Runtime routing

The layered bank has its own schema. The legacy pack recipes remain available
for existing attack and mod sound references.

| Placement | Runtime source |
| --- | --- |
| Point | Completed contact, prop, or creature origin in native H³ coordinates. The stone hit stays at contact even as the camera moves. |
| Moving | Actor, weapon, or projectile pose. Flight uses the rendered interpolation fraction and close passes use the nearest point on a completed native segment. |
| Area | River reach, grove, ridge, or battle cluster near the listener. Composite sounds represent distant groups. |
| Listener | HUD, menu, and selected first-person feedback. An off-screen hit can carry its incoming direction. |

Footsteps use completed stride travel and the resolved floor or terrain at
the alternating foot plant. Landings use the admitted support and downward
speed. Projectile impacts use the sweep contact, collider material or struck
armor, and the attack kind. Moving loops have stable identities and fade when
the emitter leaves range. The renderer and mixer share the exact light
position for each torch and lantern.
Siege flight transitions to a speed-dependent rumble while the stone rolls.
The rumble fades at rest. Muting clears pending sounds, voices and queued
audio frames. River sources use the terrain's actual channel and bridge state.
The distant melee crowd follows recent blade or shield contact. Arrow hits
use individual contact sounds. A loop readmitted after voice eviction starts
from its current mix-time phase.

The mixer pans from the rendered listener's H³ tangent frame, softens
occluded sources, and limits the active mix to 24 voices. Up to 12 selected
sources provide ambience and motion. Use `--capture-audio` with a bounded
native playtest to capture the mixed stereo stream and source positions.
The weapons and Hollow Moor diagnostics add walking, arrow-on-plate,
siege pass, and torch turn checks when capture is enabled.

Use `--title-capture --capture-audio` with an isolated profile to capture the
native title mix, score position and centered cues from scripted menu navigation.
