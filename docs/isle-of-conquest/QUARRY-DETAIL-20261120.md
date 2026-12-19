# Quarry ship detail and source controls, 2026-11-20

`src/modes/saltwake/content/quarry-detail.json` is an independently authored,
additive procedural overlay for the stationary Quarry icebreaker. It adds a
second mast, yards, rope shrouds, hull-edge trim and small deck cargo. The new
parts are presentation-only. The existing icebreaker retains its deck,
collision, supported gangway and capture-banner position. The overlay has no
floor, interior, collider or route of its own.

The Saltwake pack loads the new file, the landscape module requires
`saltwake:quarry_ship_detail`, and the landmark placer uses `landmarks[4]`
with yaw `2.28638`, the same point and orientation as `saltwake:quarry_ship`.
It uses only editable native boxes, cones and beams; it copies no source
vertices, mesh, textures or recordings.

## Source and native fit

Reference: Retail build 12.1.5.70783, map 628, WMO 308261, placement 4192897,
and its exterior group 308262, from the optional `D:/Battleground Research/Isle of Conquest` archive.
The source WMO origin is north 219.38737, west -1175.15169, up 25.25979;
its ADT Y rotation is 49 degrees. This is separate from the historical Quarry
banner at north 251.016, west -1159.32, up 17.2376. Source local coordinates
map to native recipe coordinates as x = -source Y * .22, y = source Z * .22,
z = source X * .22. The existing ship uses the established native yaw
`pi - 49 degrees`. Converted through that frame, the banner is approximately
(-2.97, -1.765, -7.19) metres relative to the ship origin. Differences caused
by curved-world frame transport are small but need native verification.

The source model sheet and its group vertex-height clusters show **two** masts.
For source vertices above local Z 25 within the central mast clusters, the
native upper extents are x [-3.019, -2.874], z [-1.481, -1.363], top y 7.902,
and x [-3.019, -2.874], z [3.248, 3.367], top y 6.851. These are numeric
envelopes, not a reconstruction from source triangles. The current native
ship is centered at x 0 and has one mast at (0, 1.5), with top y 7.735 and a
12-metre yard. The overlay puts its shorter second mast at (0, 6.23), top y
6.85: it retains the source 4.73-metre mast separation while adapting both
assemblies to the existing centered hull. The existing mast and its wide yard
remain visibly displaced from the measured original. The legacy triangular
cloth panel is also an approximation; the source model sheet shows exposed
yards and does not establish an equivalent sail.

The source's selected attached props include 13 barrels, two cargo-net boxes,
eight lanterns, a mop and a bucket. The overlay interprets two small box bundles
and three barrels and lifts them to the current flat deck at local y -1.765;
the original source attachment positions are lower in places. The nearest
new cargo centre is about 1.95 m from the banner centre in the local plan;
this is a design clearance, not a simulation or interaction test. The dressing
adds no colliders and does not establish exact source prop sizes or placement.

## Transverse dock and remaining work

The source model sheet and 2009 PTR footage at 580 seconds show a crosswise
timber pier/landing on posts around the ship. An upward-facing triangle-area
survey of group 308262 gives one broad candidate around source local Z -20.5,
with source X [-2.327, 18.911], source Y [-24.640, 31.687] and area about
342.27 source square units. In native local coordinates its *bounding envelope*
is x [-6.97, 5.42], z [-0.51, 4.16], y about -4.51 metres. Another source
candidate near Z -18.5 reaches x about -9.13 at z 0.32..5.45 and y about -4.07.
Those are disconnected face-bin bounds, not a promise that each entire
rectangle is solid, supported, level or reachable. They are 2.3–2.7 metres
below the existing native deck. Existing continuous hull-side walls and rails
also block a direct lateral transition. No decorative floating deck is added by
this overlay. A future physical pier needs separately fitted supported slabs,
appropriate rail openings, a source-evidenced or explicitly adapted approach,
and native actor/route checks from shore through the ship and back. Do not
infer a source stair, connection or original server behavior from the bounds.

The PTR footage at 560 seconds and 2026 footage at 330–339 seconds show a dark
Quarry floor, large blue faces, small blue ore rocks, machinery and water.
The source placement inventory includes multiple crane and wagon anchors. The
terrain now receives a locally blended, project-authored charcoal and blue
palette, with reduced grass and cobbling in the basin. The color region's
placement and falloff are visual approximations of the retained views, not
extracted texture or alpha boundaries. Surveyed heights, water and physical
terrain support are unchanged. The small ore props now read as low blue rocks
instead of tall free-standing crystals; their original base colliders and
approximate placements remain. Analytically generated lighter mineral veins,
finer local render tessellation and subtle steady blue ore lights make the
faces more luminous without importing a texture or changing walking geometry.
The lights have no flame or sound emitter. Source-scale cargo and precise pier
connectivity need separate examination.
Footage build, lighting, colors, visibility and live collision are qualified;
the pinned source mesh is not runtime data.

## Reproducibility and checks

The optional authoring helper `tools/isle/expand_fidelity.py::floors` bins
near-horizontal upward faces by half-unit source height. The mast envelope is
measured from `tools/isle/measure_rooms.py::group_mesh` vertices using the
height and lateral filters stated above. Reference files and SHA-256:

- `evidence/client/raw/build-12.1.5.70783/308262.bin`:
  `5e8192293c4f0c8f265b5c23d922c1d4e17f4880a2f2f69e41dda4c78ea5c213`
- `evidence/client/build-12.1.5.70783/models.json`:
  `d0d37720221c9a1500d0e8184f3663d880ea82f603c419ee1b0d14a4a51cb328`
- `evidence/atlas/build-12.1.5.70783-models/308261.png`
- `evidence/frames/ptr-2009-second-look-V-M7gsp9A6E/t00560.jpg` and
  `t00580.jpg`; `evidence/frames/retail-2026-match-AEmsV_hjV7s/`
  `timing-continuous/t00330.000.jpg` and `t00339.000.jpg`

The native catalog loaded the new JSON, and the final isolated client frames
show the blue banks, two-mast adaptation and deck. A possessed actor crossed the
existing supported deck near the banner and returned. The broader mode test
also reached the Quarry objective approach. These checks do not establish an
original transverse pier connection or exact source color and dimensions.
Receipts and representative frames are in `out/isle-resource-detail-20261120`.
