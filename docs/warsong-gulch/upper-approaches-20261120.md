# Upper approach follow-up, 20 November 2026

The player identified a diagonal log protruding across the Ember upstairs
opening and asked for a broader pass over the upper exterior approaches at
both bases. The retained source archive is `D:\Battleground Research\Warsong Gulch`; source images
remain reference-only and the native art stays editable procedural geometry.

## Source and adaptation

The archive's `docs/geometry-comparison.md`, `docs/movement-survey.md`,
`evidence/client/legacy-retail-doorway-centroids.csv` and captured frames
`modern-a-upper-court.jpg`, `modern-a-outer-wide.jpg`, `modern-h-high-walk.jpg`,
`modern-h-outer-wide.jpg` and `classic-h-yard-reverse.jpg` inform the pass.
The Silverwing sources show curved stone, planted ledges, purple rooflines and
blue bowls; the Warsong sources show timber, palisade, spikes, fire and red
cloth. The existing named-location and asymmetric-flag fit still places
Moonwood/Alliance north and Ember/Horde south.

Retail Silverwing's upper-hall portal centroids fit roughly W -16 to -21,
N 216 to 265 m in the existing Fermi chart. Warsong's upper-side portals fit
roughly W +17 to +21, N -220 to -267 m. The native roof-side tracks run
nearby but differ in shape, height and connectivity. Those portals describe
render visibility rather than necessarily walkable floors. These coordinate
values are authoring parameters, not native physical distances.

Each native upper ramp now has its own open gateway: curved stone and plants
for Moonwood, heavy bound timber and stockade for Ember. Deep solid supports
are fitted into the bank beneath the raised ramp. Short, individually
grounded stone planters, carved edges, blue fire, palisade, rails, fire and
standards furnish the upper and roof-side approaches where terrain and existing
props permit. The native terrain remains the walking support; low pieces are
physical cover and do not create an invisible deck. The gateways and small
pieces are compact, route-driven interpretations, not measured original
structure positions or a source-exact replacement for the forts.

The immediate upper connector also needs attention independently of the
gateway, which stands farther along the ramp. The Moonwood threshold has
carved bands, small planted ledges and blue bowls attached to its existing
piers. Ember has a timber-framed red portico over the same native threshold;
its posts are on the existing jambs, its canopy has collision, and it does not
introduce another floor. The additions retain the central gate opening and
native landing. The exterior approaches also receive native
woodland or acacia fill only where the existing ground and nearby objects
permit it; these are not claimed as surveyed tree positions.

On the upper deck itself, flowers and a blue bowl sit inside Moonwood's
existing solid planter. Ember has a short solid timber screen on the outside
of an existing parapet; its inward face does not project farther into the
walking loop. It deliberately creates additional sightline cover. Neither
addition creates an extra walking floor.

The old Ember lobby outcrop at W -36, N -271 was visibly detached in the
forecourt view. It is an estimated native prop, not a surveyed landmark. Its
full footprint is now sampled against the native terrain; on a steep bank it
is omitted, and on gentler ground its visual and collision settle together.
The Moonwood blue bowls use tinted beacon geometry and native blue lights:
the ordinary flame shader renders an orange core regardless of tint. This is
a static tapered glow, not a simulation of source fire.

The Ember court recipe included a decorative diagonal beam rising from the
window-room-side balcony floor. Its projected angle and location match the
timber in the player's image when comparing the mirrored diagnostic view. The
beam and its tie were non-solid, so removing them changes neither native
support nor collision. The side timbers and the remaining three wall braces
stay. The Moonwood roof-path marker's old placement left its posts and roof
inside a steep bank. It now sits slightly farther from the path on a small,
smoothly blended native terrain shelf. Its solid stone extends five metres
below the origin and rises one metre above it, so the basin is visible and
the collision matches it. This is an estimated native detail and grading
adaptation, not a surveyed source structure.

Authoring sources are `tools/gulch/author_moonwood_upper_pass.py`,
`tools/gulch/author_ember_upper_pass.py`, `tools/gulch/author_remaster.py` and
`tools/gulch/author_roof_marker_grounding.py`;
the generated recipes are in the corresponding Gulch pack JSON files. The
provenance inventory tracks these as source-inspired recreations.

## Verification

The archive audit checked 310 retained reference hashes. The current native
flag span is 572.558 m against the 572.561 m source fit, with Moonwood north
and Ember south. A one-job normal-client build and a hidden, silent client
diagnostic completed after the final well adjustment. Close views of the well,
both upper approaches and the Horde forecourt were additionally inspected in
a separate task-owned capture using the native `Battlefield`, `Match`,
`CameraRig` and `Renderer`. The well shelf samples differed from its origin by
at most 0.0024 m at the nine checked footprint points.

The final focused Gulch test passed both directions of the tunnel, ramp,
forecourt and roof routes, the upper perimeter, the gateway and connector
sightlines, the Horde screen, and the dense buried-tunnel cover checks. The
explicit native-fallback wave test sent eight soldiers per team toward
midfield and two per team toward their halls.

The full Gulch suite did **not** pass: its default-controller graveyard wave
left both teams at their yards (zero moving toward either destination). The
same scenario passed with the external actor-control source explicitly
cleared, so the evidence points to the concurrent default bot integration,
not an established physical blockage. The full suite stopped there; its
subsequent checks were not reached in that run. Legacy native-order fixtures
explicitly clear the external source, while this default-controller wave test
retains it. Receipts and selected frames are under
`out/gulch-upper-approaches-20261120/`.

An early Moonwood placement-count check and an early client link failed during
the pass; the placements were adjusted and the later focused test and normal
client build succeeded. Their failure logs remain with the receipts.

## Remaining limits

The upper hall, chute, roof heights, base footprints and hillside corridors
are still compressed or differently arranged relative to the source. A full
reconstruction would require changing terrain, excavation, supported stairs,
gates and navigation together. Edition-specific live-server bounds, original
Retail M2 faces, physical controller use and listened audio remain unverified.
