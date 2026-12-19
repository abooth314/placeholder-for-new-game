# Swimming and breath

Water is part of the normal World simulation. The earlier standalone workshop
remains a historical prototype; the active implementation is `src/sim/water.*`
and `src/sim/swimming.cpp`. World owns movement, water entry, breath, damage and
the AI observation. The renderer, actor rig, HUD and audio cues observe it.

## Movement and entry

Walking into shallow water progressively reduces speed. At 65% body immersion,
characters swim at 67.5% of unmounted running speed. They return to wading below
50% immersion once their feet have support. An ascending swimmer above
the bed continues to float even if their feet briefly rise past that
threshold. In shallow water a floating body settles onto the floor in swept
steps. A verified submerged platform can support a wader. Falling bodies
still require the entry checks below. Surface buoyancy holds the mouth
12 cm above the authoritative waterline. Underwater swimmers hold their depth.
Backward swimming is slower, and combined movement axes are normalized.
Land sprint and ordinary mount bonuses do not increase swimming speed.
Entering swimming cancels a mounted state. A swimming body cannot begin a
new mount cast, even on a ford whose bed supports navigation. A wading
body can still mount if it meets the usual conditions. Mechanical bodies lack propulsion
and sink when fully immersed.

While swimming, **Space ascends** and **C dives**, using the existing rebindable
Jump and Descend actions. Forward movement also follows look pitch. Existing
AI Jump choices ascend, and existing AI pitch and movement choices can steer
underwater. Learned policies retain ownership of their choices.

The water owner bridges the shore admission that ordinarily rejects submerged
terrain. It uses bounded physical steps, native frames and full-body sweeps
against terrain, structures and live bodies. Supported bridges remain dry.
Water footprints, disconnected region IDs, authored elevations and the actual
bed determine containment. A below-ground dry tunnel does not inherit the
water above it. No chart displacement owns movement or collision outcomes.

A descending water crossing is processed before a possible floor hit in the
same airborne substep. Water cancels the fall only after a native full-body
sweep proves the actual plunge lane is clear and remains in one water region.
The minimum clear depth is `max(2 m, speed^2 / (2 * 180 m/s^2) + .35 m)`;
the body also needs clearance to assume its floating posture. At the current
30 m/s terminal fall speed, the normal humanoid requires 2.85 m of clear water.
Shallow water retains ordinary solid-impact damage. Cancellation consumes
that fall only, and later collisions and environmental damage remain active.

## Breath recovery research and selected timing

The default meter holds 180 simulation seconds. A submerged mouth drains one
second per second. Air access restores **ten seconds per second**, with a clamp
at full. Re-diving retains the partially recovered amount. From empty this
takes **18 seconds**, while replacing 30 spent seconds takes **3 seconds**.
Pausing does not advance the meter. Camera position never determines breath.
Respawning creates a fresh meter; possession and ordinary relocation preserve
the character's existing meter.

This refill rate is supported by primary source code from TrinityCore, a WoW
server reimplementation. Its current Player implementation selects a three-minute
maximum and changes the breath timer scale from -1 submerged to +10 in air:
[timer capacity](https://github.com/TrinityCore/TrinityCore/blob/master/src/server/game/Entities/Player/Player.cpp#L634-L641),
[timer scale](https://github.com/TrinityCore/TrinityCore/blob/master/src/server/game/Entities/Player/Player.cpp#L24655-L24658).
Its older 3.3.5 implementation also explicitly restores ten times elapsed
time: [breath regeneration](https://github.com/TrinityCore/TrinityCore/blob/3.3.5/src/server/game/Entities/Player/Player.cpp#L717-L725).
This is source evidence for the selected WoW-like timing; Blizzard's live
client was not timed in this task. No external source code was incorporated.

Low and critical warnings occur at 25% and 10% remaining. After exhaustion,
each elapsed second deals the selected game balance value of 10% maximum
health as environmental damage. It bypasses hostile-hit absorption and does
not invent a hostile attacker or combat contact. Existing damage and death
learning outcomes apply. Normal health regeneration is delayed by damage.

## One complex AI observation

There is one new semantic feature, `OwnWater`, represented as:

```text
OwnWater = radius * (cos(angle) + i * sin(angle))
angle = clamp(remaining_breath / 180, 0, 1) * pi/2

radius = 0.5  dry
         1.0  wet / wading / surface swimming
         1.5  mouth submerged
```

Empty breath has angle zero; full breath has angle pi/2. The extra submerged
radius distinguishes having breathable air at the surface from being under
water. Keeping a nonzero dry radius preserves information while the meter
refills on land. The phase has no wrap discontinuity across its valid range.

Full Complex, Duel and Gated receive this as **one complex encoder column**.
Real-valued models store its real and imaginary components in two input columns;
these are the same feature's storage components. No separate water, underwater
or breath scalar channels were added. No enemy breath meter is disclosed, and
the experimental twenty-feature route/advice interface is not installed.

The ordinary GPU inference, replay preparation and training encoders receive
the same pair. Existing movement and aim outputs retain their meanings; no
new action head, mandatory surfacing policy, tactical leash or forced retreat
was added. The input makes the information available for learning.

Checkpoints now save as v19. Existing v18 and older supported checkpoints load
through migration. Every new water-input weight starts at zero when migrating,
while existing dense, recurrent, attention and output weights are preserved.
Learn can train the new feature; Frozen retains its stored response until the
model is trained. Old files are retained; migration writes a current filename
or v19 sidecar. The model library uses the same historical-path resolver.

## Presentation

The normal Renderer applies camera-dependent underwater tint, native-depth
fog, gentle refraction, bubbles, low-air vignette, damage feedback and a short
wet-lens fade. The screen pass runs before ImGui, keeping text and bars sharp.
Depth reconstruction uses the camera's actual flat, spherical or hyperbolic
projection. The lowest Effects setting removes water distortion, animated
bubbles and damage flashes while retaining fog and the breath warning.

The character HUD displays breath seconds underwater and during recovery, then
hides the row when full. Mouth and camera sampling are independent. Swim poses
use procedural leg kicks in the existing rig; native weapon and hand ownership
remain intact. Existing procedural splash, low-breath and recovery cues are
emitted by the simulation. Underwater sound filtering is not added to the mixer.

## Verification

`water_mechanics` exercises native swimming, surface/dive input, speed limits,
partial recovery, drowning, shore entry/exit and deep/shallow falls. Movement
runs in all three geometry modes. A recording compute backend verifies that
real World AI packets carry submerged, surface, dry and recovering states.

The combat-learning tests include fixed historical payloads for all twelve
v18 model families and their v17 predecessors. GPU tests inspect the actual
complex water column, and replay fixtures use nonzero water observations.
`water_presentation` captures the normal Renderer and character HUD through
five scenarios, including a dry camera over a submerged character and gradual
recovery. Evidence is written under `out/water-integration-20261117/`.

Use the standard `tools/build.ps1` and `tools/test.ps1` workflows. New water
cases are part of the required test inventory. The player-owned playtest
profile and active model files are not used for validation.
