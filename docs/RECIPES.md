# Procedural presentation recipes

## Scenery mesh detail

Static procedural scenery retains three native mesh tessellations. Full uses
the existing 3.2 m triangle-edge target; Reduced and Coarse use 6.4 m and 12.8 m.
All three evaluate the same parts, primitive outlines, openings, colors,
materials, opacity and motion tags. No part is removed and no replacement solid
is introduced. The simulation's colliders, walk surfaces, sight, picking and
navigation keep their original authored geometry.

The renderer estimates curved projection error in actual scene pixels using
the camera lens, placement scale, native bounding sphere and closest forward
depth. Scenery quality selects a .85, 1.6 or 3 pixel budget for High, Medium or
Low. A 20% hysteresis band retains the previous object tier near a boundary.
Models intersecting the eye/near plane retain Full. Kinematic placements and
objects supplying a currently selected scene light also retain Full. Closed
spherical scenes keep their existing Full path pending separate qualification.
Tiers are omitted when they save less than 10% of their predecessor's vertices.
For a field supplying an explicit placement list, only placed recipes receive
extra tiers; unused core scenery keeps its full model without extra LOD buffers.

Each tier retains ordinary instanced drawing and the existing opacity passes.
Instance buffers allocate and grow on demand within the original per-model
admission bounds; adding tiers does not reserve a full stream for every recipe.
Meshes share only vertices whose complete attribute bytes are identical. The
index stream retains the original triangle and opacity order, hard normals,
material boundaries, animation tags and procedural coordinates. Models retain
the unindexed path when indexing would save less than 5% of vertex/index storage.
`CURVED_DISABLE_MESH_INDEXING=1` selects that path for exact framebuffer parity
and timing comparisons; remove the variable to restore ordinary sharing.
`RenderStats` records the instances at each tier and the full versus submitted
scenery triangles. `CURVED_DISABLE_SCENERY_LOD=1` keeps Full for a matched
diagnostic comparison. Remove the environment variable to restore selection.

## Regional terrain color

An authored `TerrainLayout` may provide a regional `surface_color` palette
callback. It receives native Fermi coordinates, normal height, water/road
classification and the existing procedural color. Kilnwater uses this for the
surveyed northern snow region and its surrounding rock palette. Height,
collision, water columns and movement admission continue to use the terrain owner.
The landscape carries the resulting color as optional vertex data; its detailed
ground shader retains procedural relief while applying the same regional hue as
the atlas. Layouts without the callback retain the ordinary shader palette.
An optional `surface_color_weight` field controls how strongly the 3D observer
blends that palette with ordinary ground, from zero to one; omitting it keeps
the earlier full-strength behavior. The color callback remains responsible for
any desired blend in atlas samples. The weight never changes ground support.

Clear sandbox skies use a tangent-frame daylight gradient, a sun disk and
two bands of procedural clouds that drift with simulation time. Rain, snow
and aurora passes retain their own palettes. The ground shader layers fine
relief, tuft marks and gravel over larger color fields. Their projected
footprint fades fine detail before it can dominate distant terrain.

## Riding and interior space

`assets/mounts/designs.json`, `motion.json` and `sounds.json` are the editable
native riding recipes. The native mesh evaluator builds articulated body, head,
tail and leg groups from each design's proportions, palette and features.
Mount/dismount keyframes drive the native humanoid skeleton. Travel uses a
distance-driven four-foot gait, with idle breathing, head/tail motion and a
stationary species flourish. Foot placement observes native structure supports
and terrain heights. The camera follows the observed rider's head or torso.
The mount, saddle, reins and seated rider share an interpolated travel frame.
Its heading follows committed movement through the native tangent space,
including sideways player input, and remains stable at rest. Gait placement
uses that same frame.
Transition keys use shape-preserving cubic interpolation, with standing
endpoints at the physical actor origin. The mount appears after the initial
sidestep and shrinks away after landing; planted rider feet ignore idle bob.
The native mount deadline remains three seconds; the cosmetic dismount lasts
1.8 seconds and still yields immediately to movement or combat.
The shared native audio synthesizer evaluates the mount's layered patches and
routes gait, tack and voice cues at native world positions.

A building visual may provide up to 16 `interiors` entries. Each entry has
`center` and full-dimension `size` triples in the recipe's physical local metres.
For example, `{"center":[0,1.5,0],"size":[8,3.4,10]}` encloses a room whose
floor is near local Y=0. Every placement inherits these volumes under its native
frame, yaw and scale. Volumes can cover separate storeys and wings while leaving
courtyards, balconies and exposed roofs outdoors. Querying uses a retained list
of volume-bearing placements with a conservative native distance bound.
Covered terrain excavations and crypt passages also publish enclosure through
the terrain owner. Riding reads this property through `World::indoors`.

An authored light may provide `daylight_normal`, an outward-facing local XYZ
normal at a real opening. It must be nonzero, have zero flicker and have no
audio emitter. The renderer scales that opening's light by the map's fixed
daylight-sky setting, its orientation relative to the current fixed sun and
clear versus overcast weather. Its glow concentrates on the pane, frame and
interior side of the opening, with a short falloff outside. This is an approximate vertex-lit source, not a shadow map or
moving time-of-day simulation. Collision and sight use the separately authored
wall and aperture; a non-solid glass pane is visual only.

All game models and audio are generated from versioned JSON recipes. There are
no imported finished models, sprite sheets, raster game-art textures or recorded
sounds. UI fonts are rasterized at runtime: Windows uses installed Segoe UI when
available, with ImGui's licensed embedded font as a portable fallback. No system
font is redistributed or required by the build.

Native authored layouts can set `TerrainLayout::mineral_ground` for a mineral
floor/rock material and dark local-water palette. It uses the map's authored
grass, road and water RGB values without meadow pigments. This observer hint
does not alter heights, liquid masks, collision, navigation or excavation. Its
default is false, preserving the existing terrain presentation of other maps.

Visual records have a namespaced ID and 1 to 640 parts. Every part has primitive,
center, size, color, optional tint, motion, sides, finish and opacity. Lengths are local physical
metres and colors are [0,1] linear-style RGB values. Centers/endpoints lie within
[-48,48], size components in [.001,48], tint in [0,1], sides in [3,16].

Bundled battlefields share a bounded allowance of 256 additional static visual
recipes, alongside the core static and articulated-pose budgets. Timberline's
Retail-style scenery uses 45 added recipes split across the remaster, tree and
landmark files, keeping each JSON input inside the catalog's file-size bound.
Its source/removal inventory records
the reference resemblance without treating any original client art as a runtime
dependency.
Coppermere uses this allowance for its site scenery and sixteen separately
fitted procedural waterfall sheets and foam assemblies.

`tools/battlegrounds/author_powerups.py` writes matching Swiftness, Renewal and
Fury recipes into Gulch and Coppermere's independent packs. The shared renderer
observes these non-solid ground-effect tags with a small vertical bob and
rotation driven by simulation time. Pausing freezes the motion. Native contact
positions, hidden state, effects and cooldowns remain with the mode owner.

`tools/gulch/author_tree_layout.py` fits only numeric tree/stump survey records,
retains individual source scales and derives native chart headings. Stump
recipes use a normalized 4 m local authoring height so large instances fit the
existing placement-scale bound; compensating instance scales preserve their
intended world dimensions. Footage-estimated family dimensions and native
clearance omissions are documented in `docs/warsong-gulch/tree-layout.json`.

| Evaluator | Parameters / meaning |
| --- | --- |
| box | center and full width/height/depth |
| cone | center at base; size=[bottom radius,height,top radius] |
| roof | center at eaves; size=[width,height,length] |
| flame | center at the base; size=[width,height,depth] in metres |
| beacon | translucent column, center at the base; size=[bottom radius,height,top radius] |
| beam | center=start, end=endpoint, size[0]=radius |
| ellipsoid | center, size as three radii, optional `latitude_bands` from 4 to 16 (default 4) |
| canopy | center and three radii for an irregular, faceted crown |
| leaf | center at the root, end at the tip; size=[half width, bend, ridge] |
| triangle | two-sided membrane with three points in center, end, and tip |
| gourd | center and three radii, sides gives the number of ribs, optional normalized front carving outlines |

Gourd carvings cut the front shell and expose recessed, flickering candlelight.
The Hollow Moor skins, stems and carving outlines take their cues from
Mandelrift V2's Hollow Harvest menu art.

A visual-only cone with four sides can set `square_profile: true`. Its radii
then give the half-widths of a square aligned with the recipe axes.
Visual-only boxes can set `rise_x` and `rise_z` to the lower and upper face
slopes in metres per local metre along each axis. The faces must stay separated
across the box.
Bridge recipes pair sloped visual sections with explicit walk surfaces and
solid masonry underneath.

Parts produce solid triangle meshes with normals, team tint and motion tags.
The `finish` field selects plain, masonry, boards, shingles, weave, mineral,
bark, birch, foliage, slate or setts. Canopies and leaves are presentation shapes.
The renderer evaluates the repeating patterns from local metre coordinates.
Opacity ranges from .05 to 1 and controls drawing and blending. Beacon columns
use opacity below 1 and fade at the top and edges. The solid field controls
collision. Village windows use translucent solid panes.

For articulated gear and armor, `mineral` gives the part a brushed metal
finish. Its reflected light bands follow the viewing direction across the
facets. Use a darker base on recessed faces and a lighter color on a narrow
bevel. The cutting edges in `assets/core/gear.json` are triangle strips with
coordinates normalized along grip-to-tip Z. Ordinary scenery keeps its
stone pattern for the same finish.

The `waterfall` finish draws moving mineral-noise strands down the local Y
axis of vertical ribbon faces. Use translucent, non-solid primitive sheets
and separate foam shapes. It observes the native animation clock and freezes
with simulation pause. The finish adds no water volume or physical force.
Ward draws the `core:ward_shell` translucent ellipsoid around its recipient.
Tag 0 is static, 1/2 are opposite leg motion, and 3 is legacy attack motion.
Tags 7 and 8 animate front and rear horse legs, with the sign of local X
setting their phase. Tag 9 animates the head and neck.
Tags 4 and 5 animate bat wings and spider legs from the animal poses and travel.
Tag 6 flickers emissive flame parts. The animal death poses fold wings, curl
spider legs or buckle a horse's knees and roll it onto its flank.
Rigged actors attach procedural arms and equipment from native action clocks.
The world and eye-level weapons follow the native blade during the live
stroke. The eye-level model uses its own depth layer and frames the ready
pose in the foreground. Bow limbs, nock and string animate with the
draw; the catapult winch, lever and stone animate with load and release. Hit
tint has an independent damage timer. Simulation pause freezes animation.

The planted boots drive hip load and shoulder counter-rotation. A soft
shadow follows each sole's support plane and fades with foot lift. Damage
light favors the silhouette to keep the team colors and face readable. A strike
shifts the pelvis forward, then checks the body at native contact. The
first-person wrist rolls the blade around its grip-to-tip axis. The raised
shield meets the native plane at full guard. A brief central fade in the
eye layer keeps the sightline legible as the striking glove crosses it.
The eye layer writes depth first so overlapping sleeves blend only once.

The slash is a 64 ms exposure sampled from the native blade in the current
actor frame. It stops sampling at contact and excludes thrusts. Arrow wakes
extend behind the fletching along the observed flight tangent. Both are
bounded render approximations. Collision uses the simulation's swept geometry.
Short-lived flecks use local tangent parabolas anchored to the committed hit.
Spell motes, reflected glints and trails share a depth-tested procedural strip.

Class abilities publish cast gestures, impact locations and links from native
outcomes. The rig blends gestures around the existing weapon contacts and
staff sockets. Ability effects use procedural rings, ribbons and particles.
Ground effects follow the native support at the cast site, and concealment
filters their visibility. Layered cast and impact cues are authored in the
procedural audio bank.

An optional `pose_art` on a rigged unit names its articulated visual recipe.
The unit's `appearance` remains the legacy shape used by native contacts and
compatible content. Pose recipes use opaque, non-solid parts with the `joint`
values `pelvis`, `torso`, `head`, `thigh`, `shin`, `boot`, `upper_arm`,
`forearm`, and `hand`. Limb groups are reused on both sides. The segment
groups use physical X/Y dimensions and normalized Z along their two pivots.
Rigid groups use metres in all three axes. Siege poses use a `root` chassis,
four instances of the `wheel` group, and arm groups for the eye layer. The
catalog budgets up to 16 pose recipes alongside the existing
visual recipe budget. A rigged shield bearer can specify `shield_visual` to
use a different authored shield at the existing native mount. An unshielded
articulated melee unit can specify `offhand_visual` with the same normalized
length convention as its main-hand weapon.

`staff_cast` opts an articulated caster into the native staff mount. The
Arcanist's crystal provides the launch point for both aim tracing and actual
bolts. The Cleric's crosier gem anchors Mend's visual link. The caster's eye
layer projects the same staff in the world lens so the launch aligns in both
views. The native grip keeps the gauntlet and crystal in frame at ordinary aim
angles. Recipe dimensions keep each crystal centered on its native socket.

The observer retains each planted sole in native world space, then swings it
to a sampled support. The sole follows the support's normal on authored ramps
and pitched floors. Where a slab overlaps the ramp, the stride follows the
actor's current support through foot placement. Siege suspension samples each wheel's footing, including
the deck beneath an axle while the chassis is still on the bank. The first-person
winding hand follows the winch handle with its wrist frame transported to the grip.
Independent thigh, shin, arm and wrist frames connect
those points to the body and weapon. The held bow and the camera-relative
arms share the native draw and release clock. The bowstring meets the fitted
nock on the shelf line. The draw wrist turns as hand and string separate
and the stave springs back. An articulated corpse uses the
same joint meshes as its living body. A short blend from its last observed
pose enters a procedural collapse and blends into the settling ragdoll by
1.05 seconds. The collapse uses the ordinary fallen humanoid rig and support
queries so the same body meshes remain above their floor. Lodged arrows retain their
living joint anchors through that blend. Joint-relative mounts
can be reconstructed when a different pose provider supplies the frames.

Parts may declare `solid:true` for boxes, cones, ellipsoids and pitched roofs.
An otherwise valid solid part may declare `collision_only:true`. It retains
its native collider and any walk support while contributing no rendered
vertices. Pair it with an editable visible shell and document any conservative
shape approximation. A non-solid part cannot use this option.
Static solid boxes and roofs can declare `walkable:true`. Boxes supply a top
plane and roofs supply both pitch planes up to the ridge. Roofs accept
`gable_color`, `gable_finish` and `lining_color` to finish their gables and
wood-lined underside independently of the exterior pitch. A visual may also declare
up to 32 surfaces: center, size and rise_x/rise_z. These physical local planes
supply continuous ramps independently of visible tread tessellation. Native
simulation admits floor transitions, headroom and physical movement budgets.

`route_points` adds up to 128 local coordinates within [-48,48] metres per axis
on stair ends, landings and other tight turns. The native graph admits points on real support with body
clearance and checks the connecting segments. `outpost` makes a placed visual
eligible for occupation. It gives the exterior `entrance`, control `radius`
and desired garrison `strength`. Up to 12 `posts` specify a supported `approach`,
a local `pose` anchor, yaw in radians and an activity. `stand` and `lookout` are
garrison duties. `sit`, `eat`, `drink`, `sleep`, `read`, `smith`, `tend_fire`,
`pray` and `stock` are usable by players and can be assigned to a garrison.
A visual without an outpost can declare up to 12 usable posts in `amenities`.
Seat and bed poses anchor the hips to the furniture. Drinking uses a standing
hip anchor. Other activities anchor at floor height and face the work surface
or shrine. Put table props and supplies on their own surfaces, away from the
seat and its approach.

Flame parts draw crossed translucent profiles with animated emissive cores,
curling edges and rising embers. Color tints the outer flame. `motion` sets the
phase and `opacity` controls the flame's density. The solid hearth, logs and
flickering recipe lights are authored separately.

Rendering interpolates between adjacent native simulation snapshots. Actor
positions follow the H³ geodesic between those samples; both facings are
transported to the observed tangent frame before blending. Projectile poses
sample their native flight curves and lodged shafts use the observed pose of
the part they struck. Humanoid corpses render authored torso, head and limb
pieces in the pose published by the ragdoll solver. Teleports, identity changes and
unpaired steps use the current state. This observer history is bounded by the
native actor limit and never writes simulation state or selects a hit. Menus,
console and pause clear the interpolation history.

Long edges subdivide above 3.2 m to at most five levels. A visual can declare up
to 640 parts and generate up to 120,000 vertices. Unsupported new
geometry/animation evaluators need native work. New compatible combinations of
the existing evaluators do not.

Models are cached by BaseId for the immutable catalog lifetime and uploaded
once. Each model retains one vertex buffer, one instance buffer and one VAO,
with at most 1024 submitted instances per model. The terrain mesh/atlas rebuild
only at map replacement. Authored terrain strips sample the trail and optional
cobble and soil weights into a procedural ground mask. Native placement adds
contact shade where scenery meets the terrain. FP64-capable GPUs retain a static high/low coordinate
upload and receive only the native double camera basis as it changes. Shader
Lorentz products occur in double precision before the original float projection.
The CPU double fallback rebases each unique terrain point on a basis change;
an unchanged basis retains its upload. Terrain topology and authored meshes
are not regenerated during a camera move. The atlas is a
generated 256x256 texture shared by the fixed player minimap and the Watch
atlas. Dragging the Watch atlas pans the camera while preserving its orbit
angle and zoom. Context replacement destroys/recreates GPU ownership;
window resize changes the viewport without rebuilding unchanged meshes.

Scene GPU timings use a bounded asynchronous `GL_TIME_ELAPSED` query ring.
Only ready results are read; an exhausted ring skips a sample. CPU submission,
UI, overlays, swap and audio pump timings are reported separately. GPU scene
time excludes UI and presentation, and is not a replacement for measured frame
time or simulation progress per wall-clock second.

Low detail reduces distant effect submissions. It does not change
simulation RNG, movement, populations, projectiles or hit results. World-owned
props publish native references, collision shapes and optional supports. Seeded
tree placement selects editable pine, broadleaf, birch and original recipes with
independent yaw/scale. The renderer plants small clumps of meadow grass, ferns,
sedge, heather and stones on the native surface mesh, clear of trails and
entries. Ground material blends dirt, verge, stone paving and shallow water
from the native ground direction and height. Analytically filtered colour and
micro-relief add detail to grass, packed soil and cliff faces. For authored Fermi strips, the
renderer samples the authored trail function into a mipmapped coverage texture
when it loads the terrain. Dirt follows that coverage at fragment resolution.
Extra render vertices follow the
same height function at banks and sharply curved slopes. The barrow apertures
retain their clipped edges. Castles, watchtowers and wayhouses have traversable stairs,
doors and upper floors. Frontier halls and caravan lodges have furnished side
rooms, four entries, stair flights at opposite sides and a connected balcony.
Tables, racks, barrels, walls and railings can obstruct bodies or weapons.

Solid parts and supports can declare an acoustic `material`. The visual's
material supplies the default for its parts and supports. The choices are
stone, paving, stairs, wood, bridge, rubble, furniture, barrel, rail, grave, and crypt.
Collision and support geometry use the same dimensions with every material.

Visuals can declare up to eight lights with a physical local center, RGB color,
radius, intensity and flicker. A light can declare a torch, candle, or lantern
`emitter` at that same local center. The renderer chooses up to six nearby lights
and evaluates falloff from the native Lorentz product. Opaque materials
compress bright highlights to preserve texture and hue under overlapping lights.
Fog uses native distance and height. The crypt has darker ambient light. Hollow Moor layers moving
low fog, a moon placed at an ideal H³ direction, and brief translucent wisps
near selected graves and entrances. A small batch of soft contact shadows
uses native tangent geometry and the scene depth buffer.

sounds records specify duration [.02,2] s, initial/end frequency [15,12000] Hz,
noise/tone/gain [0,1] and priority [0,10]. Optional brightness [-1,1] shapes
noise from dull to bright; damping [4,36] controls resonance decay. The evaluator combines a
short damped inharmonic strike, filtered deterministic noise and a bounded envelope at
48 kHz. Each record is synthesized/cached once. Swings, bows, siege, healing
and bolt launches have separate cues; contact distinguishes flesh, leather,
mail, plate and masonry. Ground/cover impacts can use each attack's fallback
sound. Hoof is generated for the demo. Mixer voice ranking includes proximity
and priority.

Projectile recipes select a visual, physical radius and magical presentation.
Every recipe shares native sweep/obstruction/damage. The game retains lodged
or spent shafts for up to nine seconds. Stone impacts scatter short-lived fragments
and magic impacts dissipate. Successful healing publishes a bounded source-to-recipient
link with a traveling pulse, wisps and recipient ring. These observe completed
outcomes and cannot themselves heal or hit.

`assets/core/runes.json` authors the emissive rune strokes and placement and
burst sounds. The preview and armed rune share the native trigger and blast
rings. The renderer clips the strokes to the rendered ground triangles in a
local projective chart and lifts them slightly along the ground normal.
Strokes on structures sample the selected native support. The arming trace
and burst observe the simulation's cast and trigger times.

The native client also synthesizes the layered cue bank in `assets/core/audio/`.
Its schema 1 combines filtered noise, resonant partials, envelopes, and
deterministically varied repeats. It admits up to 256 cues and 320 seconds
of mono samples at 48 kHz. See [the cue bank](AUDIO_DRAFT.md) for authoring and
runtime placement. Only JSON recipes are packaged. The core bank, score and
event/attachment definitions are selected through `core/modules/audio.json`.
Enabled packs use the same optional `modules/audio.json` interface. Its format
and native limits are described in [audio pack authoring](../assets/core/audio/README.md).

The forward cut and backhand build air pressure during the native swing.
Contact cues combine a short transient with material-specific resonance,
including mail chatter and shield cavity modes. Bow release layers a string
snap, decaying limb vibration and a feather rush. The native audio content
test writes per-cue levels and 10 ms onset measurements to
`weapon-envelopes.json` under its capture directory.

The eight dedicated battleground packs select their own [scores and objective signals](BATTLEGROUND_AUDIO.md).

The SDL mixer streams stereo float audio with 24 priority voices and up to
12 selected moving or ambient emitters. It protects up to four selected
emitters from transient sounds when the mixer fills. Panning and far-ear delay use the
rendered listener's H³ tangent frame. Source range, native distance, and cover
shape gain and filtering. Same-cue world requests close in time and space
can coalesce. When full, a higher-priority request replaces a lower one.
Master, effects, ambience, music, and mute are independent persisted settings.

The optional `assets/core/audio/music.json` score library associates map IDs and the
reserved `title` key with ordered playlists. The title playlist plays throughout
the hub, including settings, battlefield selection and the lobbies. Each track
plays its full written period before the next one starts. The music bus shares
the stereo output with effects and ambience and has its own volume. The
sequencer advances by output sample, independent of simulation speed. Only the
score recipes are packaged. Menu cues are centered and use the Effects volume.

The schema 1 root has `tracks` and `playlists`. A playlist is an array of
track IDs. Each track declares `id`, `title`, `bpm`,
`steps_per_beat`, `loop_steps`, `gain`, `instruments`, and `notes`.
An instrument is keyed by name and has `wave`, `attack` and `release` in
seconds, and optional `decay` in seconds and `tremolo` as `[Hz, depth]`.
The waveforms are `sine`, `bell`, `reed`, `bow`, `air`, `pluck` (damped string),
`drum` (pitch-bending membrane) and `shaker` (filtered grains). Omitted decay
defaults to 0.7 s for `pluck`, 0.2 s for `drum`, 0.08 s for `shaker`, and zero
for the other waves. Zero decay sustains the amplitude envelope until release.
Notes are `[start_step, instrument, midi_key, steps, gain, pan]`,
with integer steps, MIDI keys 24 through 96, gain from 0 to 1, and pan
between -1 and 1. The final note must release by the track's end.
The period in seconds is `60 * loop_steps / (bpm * steps_per_beat)`.

Windows tries the default SDL audio driver, then DirectSound when opening that
device fails and no SDL_AUDIO_DRIVER override was supplied. Failure is visible
in the inspector/council, never replaced by an assertion that silence passed.
Offline waveform, native-device, generated-stream and human listening evidence
are distinct and reported separately in STATUS.md.

## Directional terrain and hanging fibres

Native terrain owners may author regular directional surface grids with compact
depth samples, missing-sample markers, fixed cell patterns and a small RGB/finish
palette. `Soil`, `Rock`, `Lava` and `Ore` select generic analytic materials; pattern
width and height are in local metres. These are editable numeric controls and
shader recipes. They contain no imported image, UV map or source triangle list.
`docs/GEOMETRY.md` defines their coordinate, lifetime and observer-only contract.

The visual-part finish `filaments` renders narrow, irregular hanging fibres over
project-authored ribbon or triangle geometry. Local planar coordinates generate
the strands, gaps and colour variation analytically; the shader filters fine
striation with the pixel footprint. It uses the ordinary scene lights and frozen
native animation clock and adds no collision or simulation behavior. Existing
`foliage` continues to describe broader leaves. Source-derived flora profiles,
placement controls and publication-review flags belong to their content owner.


## Pack-owned landscape attachments

A selected pack can provide `modules/landscape.json` with `schema: 1` and
`attachments`, `definitions`, `layouts`, and required visual/unit/attack ID
inventories. All paths are relative to that pack and go through the same contained,
snapshotted `PackInputs` reads as its ordinary definitions. Landscape definition
files use the existing strict catalog JSON format. They enter the candidate before
reference validation and fingerprinting. Installed JSON remains authoritative.

CWL1 is the versioned attachment format for measured numeric controls. It stores
regular fields and small native records, rather than imported finished art or
reference mesh topology. An attachment starts with ASCII `CWL1` and a little-endian
u32 table count. Each table has a u16 ID byte count, UTF-8 ID, u8 scalar code,
u8 trailing-dimension count, u32 outer row count, u32 payload byte count, then u32
trailing dimensions and the payload. Scalar codes are 0 for JSON records, 1 u8,
2 u16, 3 i16, 4 i32, 5 IEEE f32 and 6 IEEE f64. Numeric payloads are contiguous,
little endian and preserve their authored precision. Record payloads are JSON
arrays containing finite numbers, booleans, strings and nested arrays. Empty
aggregate arrays retain the native record's initialized defaults.

The reader admits at most 32 MiB per attachment, 96 MiB selected landscape
attachment bytes, 1,024 tables per attachment, two million outer rows per table,
eight million numeric scalars per table, and four trailing dimensions. It rejects
unsupported versions, truncated or trailing bytes, nonfinite values, escaping paths,
invalid strings, wrong typed record shapes, and duplicate table IDs without the
selected pack's replacement permission. The Cinderlock adapter additionally proves
all surface spans, floor-tile offsets and lookup indices fit the prepared buffers
before forming spans. Native terrain validation retains its independent surface
chart, palette, cell-pattern and support budgets.

Typed bindings and native batch caches belong to the immutable selected content
set. Retained terrain fields install that set as a scoped pure evaluation input,
restore the caller on exit, and keep their numeric and string storage alive.
Derived route indices and borrowed-span compositions use the same content owner.
Warm native batch lookups use a bounded, non-owning thread-local memo keyed by
content ownership and table identity. Sampling avoids repeated key allocation
and the publication mutex; catalog replacement and retirement invalidate reuse.
Warm typed reads borrow the active evaluation identity and check the memo's weak
owner, avoiding shared ownership counter contention between navigation workers.
No file reader is retained by a world. Concurrent or replaced worlds keep their
own inputs. Normal battlefield constructors receive the actual selected Catalog.
The original no-Catalog native-tool constructors retain a bundled-source compatibility
path; they do not select enabled user packs.

A `layouts` entry can attach a regular native Fermi grid to an ordinary catalog map:

```json
{
  "schema": 1,
  "attachments": ["landscape/controls.lnd"],
  "layouts": [{
    "map": "example:field",
    "grid": {"columns": 3, "rows": 3, "east": -8, "north": -8,
             "east_step": 8, "north_step": 8},
    "height": "example/height",
    "placements": [{"visual": "core:watchtower", "name": "Lookout",
                    "site": [6, 6, 0], "yaw": 0.37, "scale": 0.5,
                    "snap_to_ground": true}]
  }]
}
```

Height samples are row-major, east varying fastest; the three site coordinates
are Fermi east, chart-v and normal height in metres. Layouts can also bind `trail`,
`water_region`, `water_elevation` and `shallow_depth` tables. Continuous fields use
native bilinear evaluation and disconnected water-region IDs use nearest samples.
The data grid has 2 to 1,025 columns and rows, at most 80,000 samples, and positive
metre steps. Native navigation retains every authored knot and subdivides coarse
axes to at least five knots, within the same 80,000-node budget. This supplies
connected interior vertices behind the physical boundary margin while the field
continues to evaluate the original samples. A layout can declare `curvature_radius` in the native 4 to 1,024 m range and
a map `radius` up to 4,096 m; final representability and native strip admission
remain with Terrain. Unit area scale is required. Spherical maps keep their
existing native evaluator rather than a Fermi strip. Placements retain native yaw, scale, faction and enabled state. Optional
snapping queries the actual native ground. Physical supports, navigation, bodies,
water columns, curved distances and procedural mesh evaluation retain their
native owners. The migrated survey adapters retain their original axes, indexing,
interpolation, source-to-Fermi transforms, layers, routes and removal inventories.

`tools/pack-landscape.py --inspect <attachment> --json <authoring-json>` unpacks a
field for editing. `--pack <authoring-json> --output <attachment>` writes the same
versioned payload without compiling the game. `--verify` checks the shipped
migration payloads against their provenance sidecars. The editable export sources
and existing reference/provenance documents remain beside the small typed adapters;
per-attachment JSON sidecars identify their exact authoring source, original
source annotations/removal references, and stored bytes. Existing numeric authoring
scripts finish by running the pack conversion, preserving the runtime path when
regenerating a survey. Source-derived geometric authoring products use the native
export step below.

Shipped maps retain their editable native geometric authoring recipes. Those
recipes are invoked only in the explicit authoring scope and exported into
`landscape/generated-controls.lnd`. Normal sessions read the prepared attachment.
Stormglass and Saltwake also retain their procedural C++ art authoring tools.
Native generation is explicit: the qualification writer builds
`curved_landscape_content_tests`, then runs it with the repository root and
`--export-recipes`. The exporter evaluates the source-derived control tables with native math,
reloads the maps through their ordinary pack consumers, keeps installed editable
JSON, and writes only the missing generated recipes to bounded JSON chunks under the owning runtime pack,
and records required IDs in its landscape module. Subsequent ordinary loading
validates and hashes these files before a battlefield is constructed. Runtime
field construction reads the prepared definitions; a missing prepared recipe is
an error. The native authoring path is enabled only by the explicit export scope.
Saltwake's previously generated attacks, vehicle units and commander are ordinary
pack definitions in `landscape/arsenal.json`.

The same native tool accepts `--verify-recipes` to reload existing exported
products without authoring or writing pack files. `--verify-mode saltwake`
selects one of the eight map names and performs two catalog/field lifetimes,
which checks that borrowed record strings and derived batches follow the selected
content's lifetime. Both paths print each completed consumer and write their
verification receipt under the landscape task output directory.
