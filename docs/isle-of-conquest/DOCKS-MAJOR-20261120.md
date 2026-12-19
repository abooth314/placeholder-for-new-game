# Docks reconstruction: source geometry and native fitting

This is a procedural reconstruction of the western Docks in the retained Isle of
Conquest research archive. The editable presentation and physical floor recipes
are `src/modes/saltwake/content/docks-major.json`. They do not contain source
models, textures or copied source triangles. These notes distinguish measurements
from the native access adaptations; the archive remains read-only.

## Evidence and measurements

- Retail 12.1.5.70783 WMO 306811, placement 4307060, is rooted at source
  `(795.48503, -225.43099, -4.86606)`, ADT yaw 223 degrees. Its group 318309
  contains the piers and group 318313 the ship exterior. The aft stairs,
  captain cabin and hold are separate visibility groups. Archive references:
  `D:/Battleground Research/Isle of Conquest/docs/models/306811.md`,
  `evidence/client/build-12.1.5.70783/world-geometry.json`, and
  `evidence/atlas/build-12.1.5.70783-models/306811.png` under that archive.
- The archive's 2009 second-look footage around 02:40 shows broad open timber
  boarding, low posts and water underneath. A visibility portal or a near-level
  source triangle alone does not establish an accessible route.
- After applying the archive's placement transform and the prototype's 0.22
  scale, source horizontal patches show a shore-parallel spine approximately
  `x=19..24, z=-32..19` in east/north axes about the WMO root. There are
  seaward branches near `z=-29`, `-8` and `16`; the northern branch continues
  north and turns west near `(x=-3,z=29)`. The middle branch continues to a
  lower pier at `x=-20..-9` with a sloping connection to the upper deck.
- Broad upper board faces center around source world elevations 12.5–13.25,
  or approximately 2.75–2.92 native normal metres. Their parallel lower faces
  near 10.5–11.0 are underside candidates, not additional walking levels.
  The lower outer section has an upper face near normal elevation 1.7 m. Source
  pieces have small variations and slight rotations; this fit uses regular
  axis-aligned slabs and common heights for a connected native route.
- The existing ship is recentered at source `(631.7,-260.3,-4.86606)` without
  changing the source WMO origin. It lies alongside the southern branch. Its
  authored deck is local Y 4.6, approximately 0.76 m above the fitted pier.
  The existing lower hold, cabin, stair, furniture and their access adaptations
  remain as authored. Two additional visual masts and rigging are informed by
  the source exterior's high points; their sail shapes and individual ropes are
  procedural approximations.

The retained diagnostic `out/docks-major-20261120/source-deck-levels.png` plots
the source group's horizontal candidate patches after placement and scaling; it
is research evidence, not imported runtime geometry. Fermi coordinates and local
physical tangent coordinates are close at this scale, but they are not identical.

## Placement and connectivity

Add `docks-major.json` to the pack, register the four IDs in the landscape
module, and place them through the native world owner. With the existing
`origin`, `local`, `space`, `landmarks` and `docks_heading` in `build_landmarks`:

```cpp
const auto dock_root = origin(795.48503, -225.43099, -4.86606);
place("docks_major_complex", "Docks piers", dock_root, 0.);
const auto shore_mid = local(dock_root, 0., 25.5, 4.415, -15.2);
place("docks_major_shore", "Docks shore ramp", shore_mid,
      space.transport_yaw(dock_root, shore_mid, 0.));
place("docks_major_shipwalk", "Docks ship gangway", landmarks[1], docks_heading);
place("docks_major_ship_detail", "Docks ship rigging", landmarks[1], docks_heading);
```

Remove the *placements* produced by the old `dock_gangway_`, `dock_west_` and
`dock_north_` calls. Their IDs may remain in existing content for compatibility;
placing them as well would produce duplicate, disconnected or intersecting
floors. Do not suppress the Quarry or Refinery gangways or the retained ship.

The complex has solid walkable board slabs; its lower-jetty slope, the separate
shore ramp and ship gangway have visible sloped boards, exact walk surfaces and
solid treads. Piles, tie beams, mooring stubs and rigging are visual-only. This
avoids inventing large underwater colliders or blocking bodies at branch
junctions. Every pictured deck has a native floor; navigation must still prove
support, clearance and transitions in the running world.

Useful points for native movement and route checks, in the complex's root frame
and stated as `(east, up, north)` physical local metres, are:

| Path | Waypoints |
| --- | --- |
| Objective approach | Ground at the Docks flag; shore ramp centered at `(25.5,4.415,-15.2)` runs approximately from `(30,4.99,-15.2)` to `(21,3.84,-15.2)` |
| Spine | `(21.4,3.84,-29)`, `(21.4,3.84,-15.2)`, `(21.4,3.84,-8)`, `(21.4,3.84,16.3)` |
| Ship-side branch | `(17,3.84,-29.25)`, `(10,3.84,-29.25)`, `(4,3.84,-29.25)` |
| Lower middle branch | `(2,3.84,-7.8)`, `(-3.9,3.84,-7.8)`, `(-9.25,2.8,-7.8)`, `(-19,2.8,-7.8)` |
| North dogleg | `(10,3.84,16.3)`, `(2.3,3.84,16.3)`, `(2.3,3.84,26)`, `(-2.6,3.84,26)`, `(-6.3,3.84,26)`, `(-6.3,3.84,29.4)` |

The ship gangway is attached in the ship frame at local `z=3`; its supported
plateau overlaps the ship's forward deck from `(2.6,4.6,3)` to `(4.4,4.6,3)`.
The slope runs from `(3.8,4.6,3)` to `(7.6,3.84,3)` on the southern pier.
Reverse travel should also be tested.
The shore endpoint coincides with the historical objective's adapted terrain
height; its endpoint and every branch junction need native circulation tests,
because overlapping supports, terrain contact and curvature are not proven by
the schematic. The source uses varied board heights; the common upper level,
slightly widened routes and the 0.76 m gangway are deliberate native-body
access adaptations, not claims of exact original collision or clearance.

The outer dogleg passes a source-positioned oil tank (placement 4307105).
To preserve the tank and allow a native body around its full collision box,
the final deck slab extends 1.8 m farther south and 0.9 m farther west than
the first source fit; the route points follow that side of the tank. The shore approach similarly goes around the Docks
flagpost rather than through its solid center. These are access adaptations;
the native circulation suite confirms the shore-to-spine, lower branch, dogleg
and ship gangway in both directions after those adjustments.

The older native vehicle row was an approximate placement, and its westernmost
pad overlapped the restored pier spine. The five Docks vehicle pads are shifted
10 native metres east toward the shore, without moving the objective, pier or
ship. Vegetation is excluded from a small boarding aisle around those pads.
The original vehicle positions are not claimed to be extracted source spawns.
The full native mode check boards and exits each of the five Docks vehicles.
