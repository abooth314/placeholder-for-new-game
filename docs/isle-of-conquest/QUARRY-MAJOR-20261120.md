# Quarry icebreaker and transverse landing replacement

The independently authored `saltwake:quarry_ship_major` recipe in
`src/modes/saltwake/content/quarry-major.json` replaces the earlier Quarry
rectangle and its additive detail overlay. The recipe uses editable native
primitives, explicit walk supports, collision and route points. The generator
`tools/isle/author_quarry_major.py` writes that JSON without reading the source
archive. The earlier recipes remain available but must not be placed together
with the replacement.

## Evidence and interpretation

The controls are the retained Retail 12.1.5.70783 WMO 308261, its sole
exterior group 308262 and placement 4192897; the untextured model sheet; and
the retained PTR/2026 frames cited in `QUARRY-DETAIL-20261120.md`. Source
coordinates are transformed as `native x = -source Y * .22`,
`native y = source Z * .22`, and `native z = source X * .22`. The landmark
origin and yaw `2.28638` are unchanged. The world-space Quarry banner remains
at its existing historical anchor; its approximate ship-local control is
`(-2.97, -1.765, -7.19)`, with curved-frame transport and its original source
height separate from this approximate alignment.

The numerical upper mast envelopes cluster around x `-2.95`, at z `-1.42`
and `3.31`; their measured top heights are approximately `7.902` and `6.851`.
At deck height, selected vertex slices narrow around the negative-z bow and
broaden amidships. The replacement uses those controls and the model-sheet
silhouette to independently design a tapered hull, strakes, two spars and
rigging. Its station widths and visual timber/metal treatment are authored
approximations, not copied triangles. The pointed visual bow continues to z
`-10.8`; its small unsupported tip is not a walking surface. The historical
banner remains on the supported main deck at y `-1.765`.

Upward-face bins show a crosswise candidate near y `-4.51`, with a combined
bounding envelope x `[-6.97, 5.42]`, z `[-0.51, 4.16]`, and another near y
`-4.07` extending to x `-9.13`. Vertical face intersections sample varied
heights across these regions; neither bin is a single proven, level rectangle.
The independently fitted outer port landing is at `-4.07`, the inner port and
starboard landings at `-4.51`, and a short sloped piece joins the port levels.
Each wing is divided around the hull and has structural timber, pilings and
braces. These rectangles are design approximations of the visible crossing,
not a claim that every measured bounding-box cell is supported in the source.

The source connection between the lower landing and upper deck is unproven.
The two 1.4 m-wide slopes from z `1.70` to `7.70`, their rail gaps and their
upper landings are **native access adaptations**. Both rise from y `-4.51` to
`-1.765`, a grade of `0.4575`; they are not evidence of original stairs or
original server collision. They use the established sloped visible boxes,
explicit walk surfaces, and underlying bounded solid treads, with supported
upper landings. The shore gangway is likewise a native connection. The recipe
does not change the surrounding blue terrain, water, banner identity or world
position.

## Physical fit and integration

All coordinates below are physical metres in the existing ship-local frame.
The taper uses narrower collision-only walk slabs inscribed within the visual
deck. Their x and z ranges are:

| x range | z range | top y |
| --- | --- | --- |
| -3.80 to -2.10 | -9.71 to -8.39 | -1.765 |
| -4.30 to -1.60 | -8.41 to -7.09 | -1.765 |
| -4.65 to -1.25 | -7.11 to -5.49 | -1.765 |
| -5.20 to -0.70 | -5.51 to 6.21, with a seam at 4.8 | -1.765 |
| -4.85 to -1.05 | 6.19 to 8.61 | -1.765 |
| -4.60 to -1.30 | 8.59 to 9.51 | -1.765 |

The accessible port landing occupies x `[-9.15,-5.38]`, z `[0.1,4.05]`,
with the `-4.07` outer slab ending at x `-8`, a slope to x `-7`, and the
`-4.51` inner slab. The starboard slab occupies x `[-0.52,5.42]`, z
`[0.1,4.05]`, at `-4.51`. The port ramp is centered on x `-6.20`; starboard
on x `0.55`. The corresponding deck-height turn landings cover x `[-6.9,-4]`
and `[-1.9,1.25]` over z `[7.60,8.75]`.

To integrate, load `quarry-major.json` from the Saltwake pack, require
`saltwake:quarry_ship_major` in the landscape module, and place it once at
`landmarks[4]` with yaw `2.28638` in place of both `quarry_ship` and
`quarry_ship_detail`. Keep the previous definitions unplaced for compatibility.
Retarget the Quarry shore gangway to local `(-2.95,-1.765,-9.6)`; its former
endpoint `(0,-1.765,-10.95)` is outside the supported replacement. Use the
separate `quarry-gangway-major.json` recipes described below, with placement
prefix `quarry_major_gangway_`, rather than reusing the geometry authored for
the old shorter connection. Preserve the original shore endpoint and banner
anchor. Update any earlier circulation waypoints based on the old hull.

Recommended local route controls, in order, with native support and collision
still requiring live verification:

* Shore gangway endpoint `(-2.95,-1.765,-9.6)` to banner vicinity
  `(-2.95,-1.765,-7.2)`.
* Along port side of both masts: `(-3.80,-1.765,-5.2)`,
  `(-4.15,-1.765,-4.5)`,
  `(-4.15,-1.765,-1.42)`, `(-4.15,-1.765,3.31)`,
  `(-4.15,-1.765,7.70)`.
* Port: turn to `(-6.20,-1.765,7.70)`, descend to `(-6.20,-4.51,1.70)`,
  move through `(-6.20,-4.51,0.8)`, `(-7,-4.51,0.8)`,
  `(-8,-4.07,0.8)`, and `(-8.55,-4.07,0.8)` to
  `(-8.55,-4.07,2.075)`. This route turns before the rising stair treads.
* Starboard: from the upper deck turn through `(-1.75,-1.765,7.70)` and
  `(0.55,-1.765,7.70)`, descend to `(0.55,-4.51,1.70)`, and traverse to
  `(3,-4.51,2.075)`. Reverse both routes to check return travel.

The ramp treads and masts carry solid colliders; decorative shell and rope
do not claim accurate source collision. Model-sheet views do not establish
source sail cloth, interior behavior, precise cargo, collision or access.
The starboard collision-only hull and rail faces beside the banner were moved
0.15 m outward after a native body was blocked between the flag and rail. The
visible deck and flag remain in place; this is a native-clearance adjustment.
The integrated mode and circulation suites pass after these changes. A native
possessed body crosses the shore gangway, walks the banner deck and travels to
and from both lower pier wings. The full mode test also routes a native body
from the land approach into interaction range of the Quarry flag. The bow route
points turn along the centerline before passing the rail and flag mast; their
collision remains solid. Rendered diagnostic frames were inspected. These are
bounded checks rather than a physical-controller playtest or a claim that the
source's obscured pier connections are known.

## Isolated gangway authoring

`tools/isle/author_quarry_gangway.cpp` is a narrow native author. It loads the
current Saltwake landscape, constructs the same terrain and samples the same
shore position as `Battlefield::build_landmarks()`. It computes the new ship
endpoint, divides the actual H³ geodesic using the existing 11 m rule, and
uses the same native midpoint, heading, frame and projections as `pier()`.
It requires exactly two segments, checks both projected endpoint errors and
the seam to within 2 cm, and writes only the two uniquely named visual recipes
to stdout. Diagnostics go to stderr. The planes include 0.15 m of sloped
overlap at each end; the original segment endpoints and midpoint are explicit
route points. Source terrain and old recipes are not written.

Compile and run only after the coordinated build of the current domain
libraries. For the present LLVM/MinGW cache, a single compiler/linker process
can be invoked from the repository root (replace `<task-output>` with an
existing task-specific directory under `out/`):

```powershell
$quarryCompiler = '.tools/llvm-mingw-20260616-ucrt-x86_64/bin/x86_64-w64-mingw32-clang++.exe'
& $quarryCompiler -std=c++20 -O2 -DCURVED_CONTENT_COMBAT=1 -Isrc `
  tools/isle/author_quarry_gangway.cpp `
  out/build/src/modes/saltwake/libcurved_saltwake_domain.a `
  out/build/libcurved_domain.a out/build/libcurved_lua.a `
  -flto=thin '-Wl,--thinlto-jobs=1' '-Wl,--threads=1' `
  -o out/<task-output>/quarry-gangway-author.exe
if ($LASTEXITCODE -ne 0) { throw 'Gangway helper did not compile' }
& out/<task-output>/quarry-gangway-author.exe (Get-Location).Path `
  1> out/<task-output>/quarry-gangway-major.json `
  2> out/<task-output>/quarry-gangway-receipt.txt
if ($LASTEXITCODE -ne 0) { throw 'Gangway authoring failed' }
```

Read the receipt and parse the candidate JSON before copying it into
`src/modes/saltwake/content/quarry-gangway-major.json`; do not overwrite an
existing file without inspecting it. Then add that file to the pack, require
the two IDs in the module, and use `pier("quarry_major_gangway_", ...)` with
the new destination. Run this author before the pack or module requires the
not-yet-generated file or IDs, because it must first load the catalog. The
installed old gangway recipe and `--export-recipes` are left untouched.

The old saved recipe independently predicts a shore normal height of about
`0.89484` m and a new total distance of about `11.57665` m, implying two
segments. This inversion is a cross-check only; the native author samples the
current terrain and rejects a different segment count rather than trusting it.
