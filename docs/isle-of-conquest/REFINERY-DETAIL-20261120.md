# Refinery structural detail, 2026-11-20

The resource site diagonally opposite Quarry is the northwestern Refinery.
The retained source identifies oil platform WMO 107091 at placement 4306533;
its local bounds include deep legs and an elevated deck. The existing
`saltwake:brine_station` owns the platform, hut, floors, supports, collision
and routes.

`src/modes/saltwake/content/refinery-detail.json` provides the separate
`saltwake:refinery_detail` presentation recipe. Its 134 non-solid parts add
wood-colored deck surfaces, metal edging and bolt heads, a cap around the
existing well rails, five pipes extending below the well, repeated braces on
the existing deep columns, and timber framing inside the control hut. It has
no walk surfaces, lights, route points, colliders or interior volume. Details
are editable procedural boxes, beams and ellipsoids. The number and exact
placement of girders, bolts and pipes are independent approximations rather
than a reproduction of source mesh topology. Hut framing is an interpretation;
the retained source confirms the separate room, doorway and equipment, not the
precise location of each new timber.

Evidence consulted:

- `D:/Battleground Research/Isle of Conquest/docs/keeps-and-objectives.md` and
  `D:/Battleground Research/Isle of Conquest/docs/models/107091.md` identify the site, placement,
  model bounds and group/attachment inventory.
- `D:/Battleground Research/Isle of Conquest/evidence/atlas/build-12.1.5.70783-models/107091.png`
  depicts the untextured deep cross-braced frame and descending elements.
- `D:/Battleground Research/Isle of Conquest/evidence/frames/ptr-2009-second-look-V-M7gsp9A6E/t00500.jpg`
  is PTR footage of the Refinery area showing plank decking, metal margins,
  visible fasteners, red drums and coastal rock. It does not prove precise
  geometry or current live-server collision.
- `D:/Battleground Research/Isle of Conquest/evidence/textures/thumbnails/198371.png` is the retained
  `oildrum01` material preview. The existing procedural Refinery drum recipe now
  uses an independently authored rust-red palette informed by that preview;
  its geometry and collision are unchanged.
- `D:/Battleground Research/Isle of Conquest/evidence/native-reconstruction/detail-20261118b/`
  contains earlier native overview and hut views. Current installed JSON has
  since gained additional equipment, so those images are not a current render.

The overlay uses the `brine_station` local basis and is placed at `landmarks[3]`
with `refinery_heading` and unit scale. The metal and wood boxes below are
entirely within existing walkable slab rectangles, and their tops are 0.019 m
and 0.006 m above those slabs, respectively. Their shapes and bolt rows are
clipped clear of the following local X/Z bounds, which are the six existing
ramp footprints expanded by 0.15 m:

- X[-3.600,-2.200] Z[5.050,8.050]
- X[-8.325,-6.875] Z[0.850,6.250]
- X[-0.500,1.600] Z[-0.225,1.625]
- X[0.450,2.250] Z[-3.850,0.400]
- X[1.100,3.450] Z[2.725,4.475]
- X[-10.350,-8.250] Z[1.025,2.975]

There are no wood or metal deck rectangles inside the rail-defined well at
X[3.20,6.35], Z[-3.73,-0.05]. The five visible pipes extend below deck height
inside that region. A previously overlapping `brine_station` slab is now
split into three supported pieces around the rail-defined opening; the
surrounding deck retains its original top height. The under-deck braces start
below the lowest deck.

The hut's upper floor previously projected in front of the ramp top. A native
full-size body struck that exposed face while climbing; the floor's leading edge
is now aligned with the ramp at local X 3.30 m. This is a small clearance
adaptation to the reconstructed layout. A possessed-body route now crosses the
ramp and doorway into the hut and returns, around the existing source-positioned
barrel near the lower approach.

| Overlay | Local X | Local Z | Top Y |
| --- | --- | --- | --- |
| Wood | -6.875 to -3.600 | -1.610 to 6.270 | -2.089 |
| Wood | -7.970 to -6.875 | -1.610 to 0.850 | -2.089 |
| Wood | -2.200 to -0.500 | -1.610 to 6.270 | -2.089 |
| Wood | -3.600 to -2.200 | -1.610 to 5.050 | -2.089 |
| Wood | -6.175 to -3.925 | -2.180 to -1.650 | -2.089 |
| Wood | 3.450 to 9.570 | 0.080 to 3.520 | -1.604 |
| Wood | 2.250 to 3.450 | 0.080 to 2.725 | -1.604 |
| Wood | 1.600 to 2.250 | 0.400 to 2.725 | -1.604 |
| Wood | 1.130 to 1.600 | 1.625 to 2.725 | -1.604 |
| Wood | 2.250 to 3.095 | -3.025 to 0.025 | -1.604 |
| Wood | 6.435 to 9.525 | -3.025 to 0.025 | -1.604 |
| Wood | -3.370 to 0.450 | -5.620 to -3.080 | -1.604 |
| Wood | 2.250 to 3.200 | -5.620 to -3.080 | -1.604 |
| Wood | 6.350 to 8.570 | -5.620 to -3.080 | -1.604 |
| Wood | 3.200 to 6.350 | -5.620 to -3.730 | -1.604 |
| Wood | 0.450 to 2.250 | -5.620 to -3.850 | -1.604 |
| Wood | -6.870 to -2.130 | -0.220 to 2.620 | 0.856 |
| Wood | -3.990 to -2.250 | -1.270 to -0.270 | 0.856 |
| Wood | -7.430 to -4.050 | -1.180 to -0.270 | 0.856 |
| Wood | 2.250 to 2.970 | -0.170 to 2.725 | 0.856 |
| Wood | 1.600 to 2.250 | 0.400 to 2.725 | 0.856 |
| Wood | 0.230 to 1.100 | 1.625 to 3.870 | 0.856 |
| Wood | 1.100 to 1.600 | 1.625 to 2.725 | 0.856 |
| Metal | -6.875 to -3.600 | 6.015 to 6.265 | -2.076 |
| Metal | -2.200 to -0.225 | 6.015 to 6.265 | -2.076 |
| Metal | -7.985 to -7.735 | -1.575 to 0.850 | -2.076 |
| Metal | 3.450 to 9.575 | 3.300 to 3.540 | -1.591 |
| Metal | 9.360 to 9.600 | 0.150 to 3.450 | -1.591 |
| Metal | -3.300 to 8.500 | -5.590 to -5.390 | -1.591 |
| Metal | -6.825 to -2.175 | 2.435 to 2.625 | 0.869 |

A static check verified JSON parsing, one installed visual ID, finite and
bounded geometry, non-solid parts, slab containment, and no deck rectangle
inside the expanded ramp or well footprints. The isolated native client loaded
the recipe and rendered the deck and hut. A possessed actor traversed the hut
ramp and doorway in both directions; a separate support query checked the open
well and its adjacent deck. The full mode test also reached the Refinery's
objective approach. Receipts and frames are in
`out/isle-resource-detail-20261120`; physical controls were not exercised.
