# Spell presentation packs

The optional `modules/visuals.json` file in each selected pack names visual
definition files and an optional vector icon book. The catalog prepares core,
the selected battlefield and enabled user packs in order. Paths are contained
within their declaring pack. Inputs contribute to the content fingerprint.
Preparation validates the complete candidate before publishing immutable
`VisualsContent`; the live renderer retains no loader or pack path.

```json
{
  "schema": 1,
  "files": ["presentation/spells.json"],
  "icons": {"recipes": "presentation/icons.json", "frame": "presentation/frame.svg.in"}
}
```

Each definition file has `schema: 1` and optional `effects`, `gestures`,
`bindings`, `runes` and `projections` arrays. IDs are namespaced lowercase
letters, digits, underscores and hyphens. Duplicate records require the pack's
`replace: true`; replacement replaces the entire record. Missing references,
duplicate JSON keys, unknown fields, invalid scalars and exceeded budgets fail
preparation. A later pack may supply a reference declared by an earlier pack.

## Definition identity and observation

`VisualEffect::presentation_id` and `AbilityGesture::presentation_id` reference
immutable definition storage for the world's lifetime. A nonempty ID resolves
exactly. A missing explicit ID does not borrow an unrelated ability's art.
Only older producers that send an empty ID use the authored `legacy_kind`
observation alias. New content does not extend `AbilityKind` or select an
ability-specific renderer branch.

Bindings select `cast`, `impact`, `gesture`, `icon`, `rune`, `projection` and `fallback`
records independently. Omitted bindings produce no corresponding artwork.
Ability and status metadata may supply a separate `presentation_id`; the HUD
resolves that identity before selecting its icon or projection.

```json
{
  "schema": 1,
  "bindings": [{
    "id": "example:aurora", "cast": "example:arrival", "impact": "example:bloom",
    "gesture": "example:open_hand", "icon": "example:aurora_icon"
  }],
  "effects": [{
    "id": "example:arrival",
    "operations": [{"op":"ring", "radius":".4+.3*t", "y":0.3,
                    "color":[1,0.15,0.55], "width":1.2, "sides":12}]
  }, {
    "id": "example:bloom",
    "operations": [{"op":"particle", "repeat":8,
      "a":[".65*cos(i*pi/4+age*3)",".6+i*.12",".65*sin(i*pi/4+age*3)"],
      "size":0.22,"color":[0.15,1,0.85]}]
  }]
}
```

This excerpt requires the referenced gesture and icon records. The complete
independent acceptance pack is under `tests/fixtures/visual-proof`; a prepared
installation also lives under `out/content-migration-20261118/visuals/fixture/mods/visual-proof`. It installs
`visual-proof:weaver`, equips `visual-proof:aurora` on the normal right-bumper
slot, and provides contrasting art without a native kind alias.

## Typed visual operations

`ring`, `rays`, `stroke`, `cross`, `particle`, `link` and `surface` are native
evaluators. `a` and `b` are triples in physical local metres. `color` and
`spark_color` are RGB triples. Ring/ray `sides`, `radius`, `inner`, `outer`, `y`,
`rotation`, `size`, `width`, `spokes`, `spark_rise` and `tail_fraction` accept
numbers or bounded scalar expressions. `repeat` is a fixed integer. `visual`
optionally selects an existing procedural mesh; default strokes and particles
use `core:rune_stroke` and `core:effect`.

`facing: true` selects the observer's camera-facing native tangent frame.
`ground: true` applies ground-normal lift after the ground offset.
`tail_fraction` connects a stroke's start to a fraction of the intrinsic
geodesic from the event point to its end. Links use the committed origin and
point, enforce native visibility and a 40 m bound, and reject the spherical
antipodal interval. Surfaces query the real support layer and leave gaps at
missing footing. `spark_rim` selects the surface rim instead of the inner spoke
for its particle. Recipes marked `field: true` consume the persistent-field
render budget. Ordinary effects retain the shared fade envelope; `envelope:
false` permits an authored envelope such as the original Judgment flash.

Scalar source is compiled into bounded arithmetic instructions during catalog
preparation. It is not Lua, a shader or an outcome program. Operators are `+`,
`-`, `*`, `/`, `%`, unary signs and parentheses. Functions are `sin`, `cos`,
`min`, `max`, `if(condition,a,b)` and clamped smoothstep `ease(x)`. The only
variables are normalized event age `t`, age in seconds `age`, the observed
ability `radius`, repetition index `i`, `impact`, `low`, `pi`, and observed rune
`blast`/`trigger` radii. Surface spark expressions read the native segment
index. Division or remainder by a near-zero divisor evaluates to zero.

Positions, colors, widths, particles and submitted command counts are bounded
by the native evaluator. Content cannot alter event positions, visibility,
simulation resources, hit tests, culling, collision, surface evaluation or GPU
instance ownership. Native primary attacks and equipment sockets retain
priority over cosmetic gestures.

## Gestures, glyphs and projections

A gesture has `preparation` and `release` poses. Each pose has `right` and
`left` hands with `offset` and `rotation` triples, and `torso` as twist, pitch
and bank. Offsets are physical metres; rotations are radians. `prepare_at`
defaults to .24 and `release_at` to .58 of the observed gesture's lifetime.
The shared smooth interpolation returns to neutral at expiry. Optional
`allow_staff_recovery` permits the free-hand release pose during native staff
recovery; the crystal, shield and active weapon remain on native sockets.

A rune has `blast_radius`, `trigger_radius`, optional `blast_tuning` and
`trigger_tuning` references to prepared combat numbers, and ring/stroke
operations. Its scalar `blast` and `trigger` variables are native projective
chart radii converted from those physical values. `rim: true` participates in
the existing arming trace. Preview, invalid-placement and active colors are
authored as `preview_rim`, `preview_glyph`, `invalid_rim`, `invalid_glyph`,
`active_rim` and `active_glyph`. The existing triangle intersection and authored
support draping remain native. The core glyph follows the same combat tuning
that controls its trigger and damage radius.

A projection has `anchor_height` in physical metres and a bounded `strokes`
list. Each stroke has pixel-coordinate `points`, RGBA `color`, `width`, and
optional `closed`. Its `type` is `polyline` (default), `circle` (one center point
and a `radius`), or `bezier` (four control points). `segments` sets circle
tessellation, and `minimum_width` can retain a physical pixel stroke at small
sizes. The native UI projects the observed actor or contact point
and applies its existing viewport/UI scale. Judgment, Ward and Radiance retain
their original diamond/cross dimensions and colors through these records.
The same typed drawer retains the 18 monochrome ability fallback glyphs and the
two prior generic HUD fallback symbols. Fallback recipes use normalized icon
coordinates and keep the original line, circle and cubic Bezier evaluators.

## Vector icons and session integration

Icon books retain the existing schema-1 100-by-100 vector format and frame
template. Class, ability, status and mount subjects become prepared SVG strings.
All 172 stock source recipes remain in the copied book, including the 49 HUD
subjects consumed by the existing vector rasterizer. Mount subjects retain
their established bare design IDs. A pack can add a namespaced icon subject and
bind a different ability ID to it.

`UiIcons::prepare(catalog)` runs before `ImGui::NewFrame` when a session's
catalog changes. It uploads a bounded replacement set into the existing atlas,
then retires the previous pack rectangles. Normal draws use current atlas
coordinates and the selected catalog. Existing keyboard labels, controller
labels, pointer activation, costs, cooldowns, tooltips and semantic requests
are unchanged by icon selection.

## Bounds and qualification

The module is at most 64 KiB, with at most 16 definition files of 2 MiB each.
An icon book is at most 1 MiB and its frame is at most 4 KiB. Combined limits are
256 effects, 256 bindings, 128 gestures, 32 glyphs, 128 projections and 256 HUD
icon subjects. An effect/glyph has at most 64 operations, fixed repeats of
1–128, an expanded work estimate of at most 4,096, and the complete visual set
has at most 262,144 scalar instructions. Scalar text is at most 512 bytes,
nesting 24 and instruction count 128. One sampled effect emits at most 1,024
commands; one draped rune emits at most 8,192 strokes.

Run `python tools/content/verify-visuals.py` for inexpensive transfer/content
checks. `curved_visual_content_tests <root>` exercises prepared recipes,
transactional failures, an installed independent pack, real semantic player
slot commands, bot casts, gesture observation and rune draping. Its optional
`--render <output>` mode captures four bounded native frames: independent cast,
independent impact, the stock projected rune, and all current HUD icons. Use a
silent SDL audio device. The batch's qualification owner is the only compiler
writer and records native results separately from these preparation checks.
