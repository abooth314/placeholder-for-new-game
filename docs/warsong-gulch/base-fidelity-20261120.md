# Base fidelity follow-up, 20 November 2026

This pass compares the existing `gulch` native mode with the retained research
in `D:\Battleground Research\Warsong Gulch`. The archive's `docs/reconstruction-audit.md` compares
named Alliance and Horde safe locations, flags and asymmetric field pickups
under eight axis/sign fits. Alliance/Silverwing is the north, blue end and
Horde/Warsong is the south, red end. The current Moonwood and Ember owners
already match. This conclusion does not depend on the orientation of a camera
or online picture. The fitted flag axis is about 4.3 degrees from geographic
north; Fermi chart differences below are not native walking distances.

The original flag coordinates are 626.16 source yards apart in plan. The
prototype targets 572.56 m of native separation with a 256 m curvature radius.
The archive's fitted native chart gives the north Speed-floor sample about
W -3.48, N 200.81, H 39.05 m; its existing entry is W -3.43, N 199.5,
H 38.92 m. The south Speed source anchor is approximately W 6.24, N -201.83,
H 32.83 m; the existing entry is W 6.55, N -199.5, H 32.58 m. The native
collectible is recessed inside its chamber and is not the entry coordinate.

## Two distinct adaptations

- Retail Silverwing's `SmallRoom` has two visibility connections with the flag
  room, near source (1522.3, 1456.6, 355.7) and (1529.9, 1462.2, 356.1).
  In the compact native hall, a solid centre pier divides the existing broad
  court-to-corner-room arch into two supported openings. Their layout is an
  adaptation, not a claim that the portals match the source positions or
  dimensions. The corner room, glazed side window and upper support remain.
- Retail Warsong has a lower hall and a named saw area near source
  (965.7, 1416.0, 350.5), fitted to approximately W -20.19, N -239.59,
  H 46.18 m. In the smaller native compound that location is beside the upper
  approach. A timber work bay, saw bench, solid cover and supported landing
  provide a compact, open-front adaptation on the ramp side; two estimated
  scenery props occupying its footprint are disabled. Its source counterpart
  is an interior recess, so this does not claim matching room topology. The
  native bay is not the separate lumber shed in the external yard. The
  rendered observer records its recipe origin at W -24.734, N -239.048,
  H 46.401 m: about 4.58 m away in chart coordinates and 0.22 m above the
  cited source group sample. These are different kinds of reference point,
  not a measured floor-to-floor or travel-distance error.

The added bay is authored in `tools/gulch/author_base_fidelity.py` and
`assets/gulch/base-fidelity.json`; its floors, walls and bench are physical
native solids. `tools/gulch/author_silverwing_rooms.py` records the editable
Moonwood hall alteration. The retained source geometry is reference-only and
no original finished mesh, texture or recorded audio is used at runtime.

The native Gulch fixture walks both Moonwood openings in both directions and
walks from the Ember ramp through the bay and back. It checks the bay's
supports, doorway and solid wall/ceiling cover. The complete Gulch fixture
also passes its main approaches, upper perimeters, roof drops, bidirectional
tunnel bots, flag rules and wave traffic. The measured native flag span is
572.558 m. These are native simulation checks, not claims about current live
server traversal. Seven filtered native frames were inspected, followed by
three after visual refinement. The latter changed only non-collision detail,
lighting and color; the solid/support recipe and route points retained the
same digest as the tested version. Compact frames and receipts are in
`out/gulch-base-fidelity-20261120/`.

## Remaining material differences

The original forts are substantially larger and asymmetric. Silverwing's
source upper connection and hall span approximately N 216–265 in the fitted
chart, with visibility-aperture bottoms around H 57.3–57.5 m. The existing
native connector is at about H 51.5 m and is much shorter. The source
tunnel/flag-room aperture at approximately W -19.05, N 248.05 also differs
from the native tunnel threshold near W 0, N 256.7. Source aperture bounds are
not floor probes or proof of traversability. Correcting these discrepancies
requires a coordinated rebuild of the halls, excavation, roof, terrain,
navigation, starting gates and objective approaches; this pass preserves the
existing network rather than presenting these adaptations as full parity.

The Warsong source's higher chute and side branches are not represented at
their surveyed position or height. Retained footage establishes a descent
from the raised passage, but does not establish a reverse climb through the
historic chute. Missing Retail M2 shapes, exact material appearance, the
waterwheel, edition-specific server restrictions and physical-device evidence
remain as qualified in the earlier audit. See the archive's
`docs/geometry-comparison.md`, `docs/movement-survey.md`,
`evidence/client/legacy-retail-doorway-centroids.csv` and aligned-section
atlases for the original observations and measurements.
