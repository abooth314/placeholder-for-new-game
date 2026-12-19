# Spatial and numerical contract

## Hyperbolic maps

Coordinates are unit-hyperboloid points P=(t,x,y,z), t>0,
-t²+x²+y²+z²=-1. Sectional curvature is -1/L². Physical distances are metres;
tangent vector norms are metres. exp(P,V) uses cosh(|V|/L) P +
sinh(|V|/L) V/|V|. log returns a physical tangent vector. No flat plane owns
simulation positions, collision ranges, sound positions or camera orientation.

Distance uses 2 L asinh(sqrt(<P-Q,P-Q>)/2) to preserve close-point precision.
Dot products accumulate in long double before returning double. Unit frames are
constructed through H² transport and the normal lift, not a screen transform.
Parallel transport is along the ambient geodesic. The exposed reflection
isometry preserves Lorentz products and may reverse orientation.

Input points must be finite, future directed, t<cosh(12), with hyperboloid
residual below 2e-8 (1+t²). Invalid points, chart boundary values and invalid
curvature are rejected. Space supports L in [4,8192] m. The upper range supports
survey-guided maps whose landmark distance ratios require gentler curvature.
Saltwake uses L4256.11636 m with a uniform yard-to-metre survey calibration.
Its retained .22 recipes and controls are an authoring basis; native distances,
supports and collision operate on the resulting full-size points and lengths.
Large authored supports retain their corner/centre controls and add intermediate
centre/edge stations at up to 6 m spacing when a physical half-span, including
its rise, exceeds 10.5 m. Saltwake's procedural stair risers are at most .19 m
high after the map conversion. Human body and movement admission stay physical.
Structure-to-ground route links can follow a coarse local terrain edge length,
capped at 32 m; their actual support, slope and collision still require native
continuous validation. Ordinary fine terrain retains its 3.5 m join bound.
Native excavation placements may apply a finite uniform scale in [.05,16]
to a bounded local cut recipe; the physical site and cut are transformed
together. Default scale one preserves existing layouts and authoring bounds.
The lower-body collision clearance retains its existing rule through a 1.3 m
body radius and grows by half the additional radius for larger vehicle capsules.
This allows a wide body to straddle a grade; it does not enlarge the movement
budget or the separate native support step/rise admission window.
The client exposes
hyperbolic L in [30,128] m. Legacy lattice terrain radius/L must be <=3.5.
Expanded ring meshes and authored Fermi strips support up to 4.9. Individual
exp steps are bounded by 12 curvature radii. Spectator orbit pans across the
entire playable disk. Free flight is
bounded to max(180, map radius + 60) m.

Interpolation samples the ambient geodesic at a fraction of its physical
length and returns the stored endpoints at fractions zero and one. In H³,
nonnegative hyperbolic-sine weights keep the interior samples inside the
world-origin bound even when the segment spans more than 12 curvature radii.
The time coordinate is reconstructed from the spatial components, with a
small inward correction if accepted endpoint residuals or roundoff reach
the open coordinate limit.

Bot search volumes reserve numerical headroom from the observer's actual
ground position. In H3, the ground footprint and normal-height bounds together
remain within the world-origin coordinate limit; a locally legal exp-step
length alone does not establish that its endpoint is representable.

Independent tests check known radial distances down to 1e-8 m, 5L separation,
the hyperbolic right-triangle cosine law, lift height, transport, frame
orthogonality, isometry and invalid inputs at L=8,48,160. Specific assertion
tolerances are in tests/domain_tests.cpp; graphics uses float after a double
precision transformation to the camera frame.

For the shared orbit and first-person rig, yaw zero looks toward local south;
local west is then screen right. Positive camera-relative strafe and spectator
pan follow that screen-right tangent, while forward follows the horizontal
view direction. The same basis drives projection, picking and free flight.
Compass tests exercise the convention in flat, hyperbolic and spherical space.
An authored chart may reverse native east while keeping north fixed. Its rig
selects the reflected chart basis: projection, picking, look, strafe, free
flight, spectator views and translucent-face winding all follow that basis.
The underlying native points, simulation and authored map coordinates stay
unchanged. A map should opt in only when its source chart requires it.

Console coordinates use a Fermi chart of the ground slice: X=u=L asinh(B.x),
Y=v=L atanh(B.z/B.t), and Z=normal height, where B is the ground projection.
Its inverse is B=(cosh(u/L)cosh(v/L), sinh(u/L), 0, cosh(u/L)sinh(v/L)), followed
by the native normal lift. The v evaluator uses the equivalent asinh expression
to retain precision near the finite domain boundary. These metre-valued
parameters have ground metric du²+cosh²(u/L)dv², so coordinate subtraction is
not an ambient or surface distance. `getposraw` exposes the internal
dimensionless four-vector separately. `setpos` and `modpos` reconstruct the
native point while preserving the other two coordinates. Direct edits retain
numeric headroom (origin distance <=6L) for subsequent camera, weapon and body
steps. These commands do not query terrain or clearance. Ordinary `moveto`
teleport placement still admits supported, clear positions.

Terrain is a smooth normal displacement h(B) of an H² slice:
P=cosh(h/L) B + sinh(h/L) U. Its induced line element is
ds²=dh²+cosh²(h/L) ds_H²². Versioned map recipes parameterize native
height/river evaluators. River placement uses intrinsic H² Fermi coordinates.
Bridges and their graded approaches use the same height function as actors.
Slopes of 0.95 or more fail terrain admission. The flood line rejects deeper
ground unless an authored layout admits a shallow depth at that Fermi location.
The depth is measured below the visible water surface. Legacy maps retain
the 0.35 m cutoff and 0.18 m visible water surface. Three Crossings and Sunward
Basin use an authored 2.18 m water level
for both the surface and the cutoff. The shallow channels blend into low dry
terraces, with long grades back into the hills. The causeway follows the same
surface with a raised crown and clear approaches between the rails.

Native layouts can supply a per-location `water_elevation` and `water_region`.
These normal elevations can be zero or negative; a positive region and a bed
below its local surface are both required for flooding. Optional
`liquid_triangles` store explicit native ground bases and a normal surface
height per face, or optional per-vertex normal elevations for sloping water.
They preserve small, partially submerged survey cells that
coarse terrain tessellation would otherwise miss. The rendered depth and the
simulation water column still query the same terrain bed and local surface.
An optional `surface_detail` requests a local physical edge size for render
refinement; it does not add navigation samples or alter terrain admission.
`surface_detail_passes` bounds its shoreline refinement to 1–8 passes, default
five. A layout without a detail callback retains the existing two passes.
This observer budget changes the displayed triangle approximation only; terrain
height, liquid masks, navigation samples and movement admission keep their owners.
During one mesh build, pure detail samples are retained at native render vertices,
and each shared edge's split decision is evaluated once per pass, including a
decision to keep the edge. This changes evaluation cost, not the chosen triangles.

An optional `TerrainLayout::ground_rim` supplies a physical ground footprint.
Positive values retain terrain; nonpositive values are real voids. The native
top mesh is clipped at the same rim used for ground support and admission.
It creates no underside. Suspended land can additionally provide its own
thickness and closed underside; layouts without either option keep their
ordinary complete top mesh. A UI map rectangle does not define this footprint.

The ground disk area is 4πL² sinh²(R/(2L)). An authored `area_scale` adjusts
the radius to 2L asinh(sqrt(area_scale) sinh(R/(2L))). The three core layouts use
scale 6 and a 94 m reference disk in hyperbolic mode. This ratio applies to the ground
disk; water, slopes, buildings and elevated floors change the usable surface.
The tactical atlas uses azimuth and distance from origin to show the new land.

An authored Fermi strip samples explicit north stations and transverse offsets
from a winding centerline. Its ground footprint integrates `cosh(u/L)` between
the left and right edges along the north axis. The strip's atlas uses the Fermi
coordinates to display the bends. Its terrain mesh, navigation edges, and
distance checks use the same lifted hyperboloid points as other layouts.

Legacy recipes sample a 73x73 Klein lattice. Expanded recipes sample radial
rings no more than 3 m apart with at most 2.8 m arc spacing and stitch adjacent
rings into native triangles and graph neighbors. This keeps the outer rim
locally navigable even when the Klein chart compresses it heavily. The original
inner lattice remains as additional navigation samples with verified short
links to the rings. Rendering uses the ring mesh once.
Edges are legal only after continuous recipe checks at <=0.35 m spacing.
Surface length is accumulated from short ambient chords on the **lifted**
curve, with at least eight panels and normally <=0.5 m spacing. A* uses ambient
H³ distance as a lower bound, not chart distance. Components are explicit;
spawns and graph goals resolve in the fortress's component. Snapping is a
documented local chart policy, not a promise of globally exact nearest points.

Terrain movement fits physical surface length with a safeguarded secant and
12-iteration bisection fallback (at least four panels) to fit speed*1/30 s.
Every accepted lower bound is measured on the lifted curve. Structure movement intersects authored local
physical planes with the requested H³ normal ray. Multiple support heights can
share the same ground point. Continuity, step height, headroom and native body
clearance select a support; a chart or UI layer never selects an actor's floor.
Visible stair treads approximate a continuous inclined support recipe. Movement
integrates short physical chords along that support and fits the remaining
per-tick budget. Small risers use a native transitional support target over as
many ticks as the physical movement budget needs. It cannot jump directly between stacked floors.

Hollow Moor has real holes clipped from its upper terrain triangles only at
the entries. The upper surface remains continuous over the barrow, the two
branch tunnels and the distant chamber. The entry cuts and building excavations
share split vertices with adjoining triangles so the visible ground stays
closed around the openings. Native support planes own the lower
floors and ramps. Terrain volume queries distinguish buried air, solid earth
and the open shafts for movement, line of sight, camera and projectile sweeps.
Each branch has a continuous floor, ceiling and side walls in the same native
frame. Its frame follows the geodesic between the two chamber thresholds.
Entrance cuts are measured in the ramp's own ground frame, and the upper grade
meets the tread at the lip. The lower route uses the same clearance and
per-radius navigation as stairs.

Timberline Gulch's complete lower tunnels and speed rooms use connected covered
excavations, with separate native paving supports below a continuous upper
height field. Only the field mouths and the side exits clip the surface. The
solid earth above participates in the same body, camera, enclosure and sight
queries as other terrain. Route targets inside these volumes retain their
lower support height; querying the upper terrain is a different operation.
The earth below each upper crossing is capped against the crossing's native
geodesic plane, with a small walkable step at its ends, rather than a constant
chart height which can intersect the paving.

Support root finding precomputes the requested normal ray's Lorentz products
with the object's orthonormal frame. Its scalar logarithm uses
`L asinh(s)/s`, where `s` is the norm of those three tangent components. A
log plane through its origin has an exact geodesic-plane intersection. Large
boosts retain the generic exp/log evaluator. Both paths reconstruct an H³ point
on the original ground ray; no chart plane substitutes for native support.
An actor's support verdict is reused only at exactly the same four-coordinate
position and static-geometry revision. A movement result can retain its admitted
support; unknown proofs take the full query path. Terrain reuse additionally
checks the original dense sweep fractions, legality and rise limits. Static
solids and nearby bodies still participate in each accepted movement sweep.
Cached, tolerance-expanded normal-height intervals can reject a whole floor
patch which cannot satisfy the current native rise limits. The logarithm's
differential contracts lengths; comparison to a same-height normal-ray point
therefore bounds the difference between vertical log rise and normal-height
change by `cosh(h/L)` times ground distance. Signed interval bounds include
footprint, residual and numerical padding. Large boosts or wider unit-residual
inputs use unrestricted queries. Surviving floor brackets and solver iterations
are unchanged.

Unit body capsules remain separated at spawn and along swept movement, including
on stairs; vertically separated storeys can share a ground projection. Static
solid boxes, cylinders and pitched roof prisms use the object's physical logarithmic frame, including
orientation and scale. These are bounded shape approximations to the authored
meshes. A small lower-body step allowance admits stair risers; overhead clearance
still uses the full standing height. Unsupported bodies integrate normal
velocity under 14 m/s² gravity up to 30 m/s downward. A jump-capable body receives
its authored upward impulse and bounded horizontal air control. Vertical movement
out of an initial riser overlap keeps the same floor-relative lower-body clearance
as walking and tests the full head sweep. The first swept
support contact supplies the landing speed for damage. Swept full-body checks
reuse nearby static and actor candidates. Descending feet cross a support top to land.
Side contact cannot promote a body onto a higher floor. Navigation retains the
sampled terrain graph and adds indexed, locally connected support/portal nodes.
Its finite sampling can reject a very thin route which exists continuously.

An authored layout can declare `structure_portals` between verified terrain
landing samples. These union conservative component labels so the World route
search can consider the opposite bank. They add no terrain edge, support or
collision. A terrain-only path still cannot cross open deep water; the World's
structure graph must prove an actual supported route across the bridge.

Possessed steering and camera yaw carry their horizontal direction along the
ground projection by parallel transport. A held direction on clear footing
follows the ground geodesic through either metric's local frames. The same
heading carries across normal height changes and across multiple simulation
ticks between render samples. Third-person look can aim upward to the same
1.35 radian elevation as first person. Below the ordinary orbit angle, the
lens tilts independently while the boom stays above the target; look input
does not push it into the ground. When an obstruction leaves less than 1.5
metres for an on-foot character orbit, the view uses the actor's eye and aim
elevation until there is room to restore the orbit. Mounting and riding retain
a third-person orbit even under obstruction.

Directional movement can leave an authored floor across a clear ledge. The
full body sweeps the horizontal step at the old height and keeps its momentum
as gravity takes over. A downward solid contact can ground an actor at the
last clear point of the sweep. If a wall or rim catches the body while the feet
are over open air, the sweep looks for nearby clear space to continue the fall.
This local footing can disappear when the actor moves or the geometry changes.
Authored tops and static solid contacts both use incoming speed at the swept contact.
Contact with another actor deflects the descending body toward nearby clear
space. A jump becomes available again on terrain or solid geometry.

The nearby grid is a conservative broad phase. Fermi projection to H² is
1-Lipschitz. The projected metric ball uses conservative Klein coordinate bounds
computed from the geodesic planes tangent to that ball. A plane for coordinate
`k` has unit normal `(k,1,0,0)/sqrt(1-k²)` (or the equivalent Z axis); solving
the squared signed-distance equation gives the two extrema. The same bound
serves static queries after the shape-expansion allowance. Candidates are
filtered by actual H³ distance. The actor grid is rebuilt before
planning and after movement; spawn inserts immediately. Movement queries include
the maximum bounded displacement of both bodies during the ordered movement
phase. Static structures use a separate conservative projected index, built
once from stable object geometry. Queries visit nearby buckets and deduplicate
only collected candidates. Floor footprints reject cheaply before exact normal-ray
solves. No all-unit/all-structure pair scan runs for each movement/projectile.

In H³, the Klein projection of an ambient sight geodesic forms a straight
segment. It clips against probe-expanded structure bounds, then converts the
retained spans back to native arc lengths for the usual collision samples.
Procedural terrain uses lower and upper bounds in the monotone chart coordinates
`B.x` and `B.z/B.t`. Each interval encloses the recipe across its whole cell.
Samples above the upper bound are clear. The combat GPU can also reject samples
below the lower bound. An excavation suppresses that lower bound in any cell it
can reach. Samples within the interval use the terrain recipe and its cutouts.

Arrows and stones follow a ground geodesic and lift along an arc. A bow starts
with a native tangent velocity and follows constant downward acceleration in
normal height, calibrated from the authored arc at its reference reach. Its
flight continues until swept contact or the numerical geometry boundary.
Stones use the authored endpoint lift h(t)=(1-t)h0+t h1+4 A t(1-t).
Arcane bolts instead travel at
constant speed on the ambient geodesic chosen at launch. Player launch
velocity combines the aim direction, including any controller correction,
with bounded shooter momentum. AI bolts use their initial lead. Bolts
follow that geodesic throughout the flight.
Each step is subdivided into approximately 0.08 m ambient chords for
terrain/body/structure checks; collision is an approximation to that sampled
trajectory. One enclosing sweep query gathers nearby bodies and structures per
projectile tick. Arrow, stone and magic recipes share this collision owner;
visuals cannot bypass a wall. Direct damage uses the struck handle, with no
end-of-life nearby-target substitution. Splash rechecks diplomacy and obstruction.

The rendered shaft follows the tangent of the native arc at the observed
flight time, including the derivative of its normal height. Articulated
arrow contacts use posed limb bounds and store the tip and shaft in local
part coordinates. Placement uses the same limb, shield and corpse poses as
the renderer. Unsupported spent shafts accelerate along the local downward
normal and reuse the swept contact path when settling.

Mesh recipes describe local physical tangents, exponentiated into H³ in the
GPU. Terrain is already embedded. Instances use CPU double-precision rebasing.
When ARB GPU FP64 is available, terrain retains high/low float pairs of each
native coordinate (about 48 significant bits) and reconstructs shader double
vectors. The camera's native double Lorentz basis evaluates the same four
products before conversion to float. This avoids per-frame terrain uploads
without using single-precision world coordinates. CPU double rebasing remains
the fallback and `--cpu-terrain-rebase` comparison path. Perspective uses qx/qz and qy/qz in this
orthonormal Lorentz frame; depth uses projected Klein z=qz/qt, with a 0.2 m
near distance and a 280 m forward-axis far bound. Static triangles and long
model edges are controlled tessellation approximations. Lighting uses local
normals; no claim of exact global illumination is made.

## Spherical maps

The map selects its metric for the lifetime of the world. Spherical points are
unit vectors in Euclidean four-space with curvature +1/L². Straight ambient
motion follows a great circle. Physical tangents still use metres, and the
logarithm returns the shortest arc tangent where it is unique. The spherical
normal lift is P=cos(h/L) B + sin(h/L) U over the equatorial S². Its induced
terrain metric is dh²+cos²(h/L) ds_S²². Walking integrates length along the
lifted surface and path search uses ambient distance as a lower bound.

Spherical mode on the core layouts covers the entire equatorial ground. The playable
radius is πL and the reference area is 4πL². The final mesh ring joins one vertex
at the opposite pole, which also participates in the terrain route graph.
Authored local rivers and crypts blend into continuous global relief before the
Fermi longitude wraps. Fortress sites on the spherical ring are spaced by
intrinsic distance. In the sandbox map picker, the signed curvature slider runs
from −30 to −128 m on the hyperbolic side, through zero curvature, then from
+128 to +20 m on the spherical side. Each curved half interpolates in curvature
magnitude `1/L²`. Sunward Basin's authored spherical radius is 96 m.

Below 80 m, a closed sphere compresses the large-scale terrain layout and
adapts building placement to the available ground. Buildings, door openings,
stair flights, crypts and their excavations keep their authored dimensions.
The placement search allows crowded pads and uses available sites for repeated
village and outpost buildings. Actor collision dimensions, movement and weapon
reach remain physical metres.

Fermi X/Y parameterize the equator and Z measures normal height. Spherical
longitude Y wraps at ±πL. The closed
world admits both ground hemispheres and bounds free flight by normal height.
The camera uses spherical angular depth across the camera-relative hemisphere,
so upward sight along an S³ great circle can reach the opposite ground. Native
render projection, overlays and picking use the same depth and screen shift.
The renderer clips spherical props and actors using their native bounds. It
selects actor rig and equipment detail by projected size, which grows again
near the camera's antipode as the viewing rays reconverge.
Legacy cap recipes remain supported for domain consumers with a playable
radius of at most 0.75L and reference area 4πL² sin²(R/(2L)).

Expanded keeps sit on a native tangent foundation plane. The terrain pad
follows that plane with 7.5 cm of clearance across the paving and blends
gradually back into the surrounding relief.
Castle, house, tower and waystation foundations extend below the native
surface around their footprints. Their walking surfaces stay at the authored
floor heights. The opposite-pole beacon has its own graded pad.

Cellar excavations use a bounded local log-frame cavity. Only the stair
opening clips the grade triangles and removes grade navigation admission.
The slab covers the rest of the cavity, and native walk surfaces own the
stairs and lower floor. Terrain queries keep earth solid below the cavity.
The keep's cellar and foundation remain supported when its upper keep falls.

An authored terrain excavation can set a ceiling to retain solid ground above
the chamber. Rimegate's starting caves use this volume for overhead cover and
clip the terrain across the approach trench. The exposed rock faces follow the
same clipped edge up to the ridge and leave clearance below the cave ceiling.
Native walk surfaces connect the chamber floor to the road verge.
Native layouts can join covered cuts to an entrance excavation. A covered cut
requires a ceiling and leaves the upper terrain mesh and ground contact intact.
Walkable pitched roofs supply two native log-frame planes. Body contact allows
standing feet on the pitch while camera and projectile queries keep the solid
roof volume.

Spherical buckets use the orthographic coordinates of the ground projection.
The projection expands near its poles, so a metric ball window divides the
ambient chord by a lower bound on the projected vector lengths. The normal
components and angular radius give that bound through the cosine addition
identity. Actor buckets distinguish the two ground hemispheres and include
both when the query reaches their boundary. A ball reaching a normal pole
visits the full chart. Static shape windows enclose the normal projection
of their authored tangent geometry and check the third ground coordinate
to reject candidates on the other hemisphere.
The shared floor solver intersects the native normal ray, and the shared body
and projectile sweeps use the active metric for physical contact. Walking
transports the actor's heading across local frames. The camera and held player
intent carry horizontal directions along the ground projection, including at
the far-pole frame switch. Routes use intermediate
native graph points when the endpoints alone do not select a unique short arc.

Local walking queries reject floor intervals that cannot meet the native rise
limit. The cached interval encloses the authored patch and solver tolerance.
At angular distance `a` from the previous foot, the spherical logarithm can
stretch a tangent by `a/sin(a)`. For `a < 1`, the normal leg plus ground arc
bounds `a` and `1/(1-a²/6)` bounds that stretch. This bounds the difference
between normal height change and the actual vertical log rise. Queries without
those bounds use the complete normal-ray solver.

Repeated terrain movement attempts can reuse a bounded per-thread memo of the
exact start, goal, movement budget and descent policy. Entries expire when the
World epoch or geometry revision changes. The cached result includes the native
lifted-curve distance and dense terrain-support proof; it contains no actor or
object pointers. Each attempt still checks current structure admission before
reuse, and its caller still sweeps static obstacles and current live bodies.
Moving or removing a blocker therefore admits movement on the next step without
waiting for the memo to expire. The structure-floor solver is not memoized here.

Terrain sight traces likewise retain a bounded set of exact endpoint pairs per
thread and World revision. Visibility still checks current actor concealment and
current native structure occlusion; no actor identity or visibility state enters
the terrain memo. Changed endpoints and replacement worlds require a fresh ray.

## Authored observer surface grids

An optional `TerrainLayout::surface_grids` collection describes quantized regular
depth fields in native Fermi coordinates. Height charts parameterize east/chart-v;
east charts parameterize chart-v/normal height; chart-v charts parameterize
east/normal height. Each sample reconstructs an authoritative native point through
`Space::from_fermi` and normal lift. The owner retains the storage referenced by
the sample, fixed-cell, material and palette spans for the recipe's lifetime.
The total budget is 16,384 charts and two million stored samples, including
missing samples. Grid dimensions, cell patterns, material indices and finite
scalars are validated before use.

These fields supply observer geometry only. They do not add support, collision,
navigation edges or server admission. A height sample can explicitly follow the
simulation's existing height field. Ground-designated charts join the renderer's
ground triangle range for projected rune presentation; rock walls and roofs are
outside that range. `render_ground=false` replaces the ordinary visible top mesh
without removing its native terrain nodes or admission graph. Existing layouts
default to the original visible ground and no additional charts.

`Renderer::set_terrain_cut` optionally clips observer terrain by native normal
height for source-matched diagnostic cutaways. It leaves physical geometry and
interactive camera/input behavior unchanged. Chart control-fit distances,
normal-height differences, ambient geodesic distances, induced walking lengths
and pixel comparisons require distinct evidence.

## Flat maps

Authored native layouts may provide a `fatigue_region` field independently of
their liquid footprint and shoreline. Positive values select offshore exposure;
the water simulation owns the fixed-step fatigue clock and damage. A surveyed
terrain-zero contour does not establish a server-enforced boundary.

Kinematic props retain stable native identities. The structure broad phase keeps
a bounded moving set outside its fixed buckets and evaluates its current bounds
for support, body, ray and sight queries. `World::set_prop_pose` publishes a native
pose and carries grounded occupants through the old/new physical frames. Moving
supports are excluded from the static route graph; boarding is a mode command.

The middle of the sandbox slider selects Euclidean space with sectional
curvature zero. Native points have `t=1` and Cartesian spatial components in
fixed 256 m coordinate units. Tangents have `t=0` and are measured in metres.
The exponential adds physical displacement, the logarithm subtracts positions
and converts to metres, and parallel transport keeps the same direction.
Fermi X/Y and normal Z reduce to Cartesian metres. Camera projection uses
relative position and ordinary perspective.

The terrain remains a heightfield over a disk with radius `R sqrt(area_scale)`.
Its hills, rivers, excavations and structures retain their recipes. Walking
measures the induced surface length over the heightfield. Visibility uses
the native CPU terrain and structure probes.
