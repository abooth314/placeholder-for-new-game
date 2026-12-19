# Map and camera handedness, 2026-11-21

The retained 2.5.6.69546 survey and faction anchors from
[the preceding pass](crossing-forge-continuation-20261120.md) place Watch and
Stables northwest, Company and Farm southeast, Gold Mine northeast and Lumber
Mill southwest. The existing battle map showed that ordering, but a normal
north-up 3D camera showed its mirror. The user's concrete ground-level check
was the Company/Farm-side Blacksmith bridge appearing on the right when looking
toward the Blacksmith; it should be on the left.

The Coppermere authoring chart uses east = -native Fermi X and north = +native
Fermi Z. The ordinary camera's native frame uses the other transverse
orientation. The camera therefore has a shared reflected-chart option, selected
for Coppermere, Gulch, Tideglass and Kilnwater, whose existing tactical maps
also use the reversed chart. The option changes the camera's screen-right
tangent, the sign of interactive look and camera-relative strafe, and the
winding of culled translucent geometry. Picking, orbit pan, free flight,
spectator cameras and their audio listener use the same selected basis.
Stormglass and other charts with east = +native X keep the ordinary basis.

The shared generic atlas previously put native north downward while its
ordinary camera uses native east to screen right when facing north. The atlas,
its markers, watch-camera click/drag and the Arena preview now consistently
use north-up screen coordinates. Coppermere's source-aligned map itself was not
flipped or redrawn.

These are presentation and input-coordinate adaptations. They do not relocate
terrain, objective anchors, routes, collision, gates, stairs, props or faction
starts, and do not change the source-versus-curved-distance qualifications in
the preceding report. The shared camera test exercises both chart orientations
in flat, hyperbolic and spherical geometry. The Coppermere-specific test uses
the live field and battle-map projection to check the five sites, both starts,
the bridge, marker rotation, actual controlled-character strafing and spectator
views. A camera-relative controlled actor also traversed the Company-side low
bridge toward the Blacksmith. The measured bridge projection is 163.155 pixels
left of the Blacksmith at the retained test pose; right strafe moved the actor
1.847 m to its physical right. Those are native diagnostic measurements, not
source distances. Four 1440 × 900 native frames covering the overview, battle
map and Company approach were retained alongside the test receipt. Physical
mouse/controller operation and a human listening test remain separate
qualifications.
