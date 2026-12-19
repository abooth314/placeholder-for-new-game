# Model inspection and remaining evidence

## Approved archive on D:

Implave's public 7-Zip pack contains downconverted WotLK-format WMO world models from many patches. The approved download is [implave-815-1017-wmos.7z](<D:/Battleground Research/Arathi Basin/models/implave-815-1017-wmos.7z>). It is 2,743,209,753 bytes. The MEGA public-share authentication passed, and a separate disk read matched SHA-256 `cdd8902f3b6df1defd2e7c725404979b7726e4685ffb151a6021b6e41d594685`. The archive lists 22,132 members including directories. The extraction selected 37 regular WMO files by Basin-specific names, comprising 15 roots and 22 geometry groups. Both the original archive and selected files are on the removable drive. [Community archive page](https://www.wowmodding.net/files/file/335-815-1017-wmos-downconverted-to-wotlk/)

[Geometry records](models.json) give full filenames, per-axis bounds, group names, indoor flags, triangle and vertex totals, and the actual local vertices of each visibility portal. Each root has an untextured reference sheet in [D:\Battleground Research\Arathi Basin\models\views](<D:/Battleground Research/Arathi Basin/models/views>) with four angled views, a roof plan, two elevations, a horizontal section, and a second section or isolated interior. Cyan depicts exterior geometry, ochre indoor groups, and pink visibility portal outlines. Views are fitted separately. Dimensions are raw model-space bounds and can include auxiliary mesh vertices.

## What the selected geometry shows

| Asset | Groups / visibility portals | Geometry and use |
| --- | --- | --- |
| `townhall01` | 2 / 1 | Trollbane Hall name in both groups. Multi-mass hall with detached tower and connecting elevated span. A compact interior group sits behind a portal about 3.94 × 5.50 local units wide by high. |
| `townhall02` | 3 / 1 | Second named Trollbane Hall shell with an extra `wallV0` group. Its aperture is about 5.66 × 6.28. Both archive variants identify as Trollbane Hall. |
| `alliancefence` | 1 / 0 | Curved Alliance fence mesh with posts and gaps. Gate game object and runtime state require other evidence. |
| `hordefence` | 1 / 0 | Horde start fence enclosure profile. The Defiler's Den main-building evidence comes from footage and comparison photographs. |
| `stables01` | 2 / 2 | Rectangular main enclosure, projecting roofed extension on two supports, and interior group with portals on adjoining sides. Model portals are about 4.79 × 5.18 and 7.58 × 6.41. The actual stable yard and fencing also appear in footage. |
| `mine01` | 2 / 1 | Roofed timber headframe and rough rock-lined indoor geometry with timber bracing and a round-looking bore behind the mouth. The single modeled visibility portal is about 17.58 × 11.83. Longer terrain cuts and rails outside the model appear in footage. |
| `blacksmith01` | 2 / 2 | One rounded furnace volume and gabled side volume, each with distinct roof profiles. An interior mesh links the two exterior visibility apertures along opposite local X sides, offset in Y. They span about 5.43 × 5.22 and 4.86 × 5.00. |
| `lumbermill01` | 1 / 0 | Open work bay and backing wall under an overhanging roof, visible on the horizontal section. The covered work area shares its group with the exterior. The game footage records the working deck, saw wheel and hoist independently. |
| `farm01` | 2 / 1 | Gabled shell with lower stairs, chimney and framed windows. The horizontal section exposes a predominantly rectangular enclosed room and entrance projection. Its portal is approximately 2.64 × 4.15. |
| `shed01` | 1 / 0 | Standalone small shed geometry. Actual location and repetitions need map placement. |
| `silo01` | 1 / 0 | Standalone vertical agricultural structure with separated body and cap geometry. |
| `windmillbase01` | 1 / 0 | Base and standing body. Sail placement, animation and any independent props need separate evidence. |
| `bridge01` | 1 / 0 | Smaller arched deck and rail model. Model bounds 18.32 × 41.21 × 17.42. |
| `bridge02` | 1 / 0 | Larger arched crossing model with different pillars and overhang, 23.03 × 51.49 × 19.79. Exact variants at each of the four crossings need actual placed-instance data. |
| `collision` | 1 / 0 | Coarse boundary fixture, 824 triangles and an approximately 802 × 882 model-unit horizontal envelope. Store it as technical geometry evidence. |

Visibility portals control what the renderer sees between groups. Their widths and heights above are bounding-span measurements from the converted mesh. Walkable access, room connectivity under real collision and gameplay prop placement require a traversed in-game reference. Doodad and material dependencies are recorded by the model roots; the extracted set contains the WMO roots and group meshes. [WMO format source](https://github.com/wowemulation-dev/warcraft-rs/blob/main/docs/src/formats/graphics/wmo.md), [community pack scope](https://www.wowmodding.net/files/file/335-815-1017-wmos-downconverted-to-wotlk/)

## Coverage by site

The 2026 TBC Anniversary client survey adds all seven placed legacy landmark WMOs, two perimeter tunnel placements, four crossings, and both static fence meshes. Its cutaways and prop records give independent reference geometry for the original map. The table names remaining gameplay and view gaps. [Legacy structures and coordinates](offline-survey.md), [boundary atlas](boundaries.md)

| Site | Exterior evidence | Interior or access evidence still needed |
| --- | --- | --- |
| Trollbane Hall | Classic tower and compound; remaster front, side and yard; canopy, gates, legacy placement and remaster meshes. | Modern arch and interior are on film. Legacy entrance, tower, and hall groups have a portal plan. Live access to the upper tower and complete corridor traversal remain open. |
| Stables | Both paddocks and hut profiles; legacy pose and model elevations, modern front opening and reverse. | Modern two openings and room envelope are measured. Full walkthrough and Classic roof access remain open. |
| Gold Mine | Mine doorway, approaches and terrain cut, flag/yard photo, both shells and model plans. | Legacy four-portal chain to the end chamber and its props are mapped. Continuous live traversal, exact usable exits, and full remaster cave extents remain open. |
| Blacksmith | Legacy front and aerial; remaster front, reverse and roof, both model sets. | Legacy two-door floor plan and containment are measured. Remaster room is visible on film. Live door transitions and roof access remain open. |
| Lumber Mill | Both saw houses and plateau, hoist, open work floor; legacy terrain placement and remaster mesh. | Modern work bay on film. Exact playable route around the rear and measured fall outcomes remain open. |
| Farm | Both fields and buildings, both house cutaways, legacy silo and windmill placements. | Live house walkthrough and remaster shed/silo/animated sail placements remain open. |
| Defiler's Den | Both start compounds, courtyard, approach, back fence and side supply house. Legacy hall, fence and rear tunnel are placed. | Legacy hall and tower have a portal plan. Live door-to-door and tower/connector traversal remain open. |

## Follow-up requests the archive supports

- Confirm a hard match clock, a short-handed abort, or a simultaneous cap in the exact live queue that matters. Published Classic rules establish winning by score.
- Verify five-base timing in a standard Retail random match. 2020 Classic, 2022 Shadowlands rated and 2019 BFA Comp Stomp have their own measured footage. Resolve the Classic Fresh 11/10 s report against that realm's HUD.
- Trace each launch lane and stone crossing with live movement and mount times. The survey has legacy ground heights, model envelopes, liquid masks and sampled terrain clearance.
- Capture actual entry and movement through the rear cave, both Blacksmith doorways, tower areas and Farm interior. Compare the observed path to the model envelopes and visibility-portal links.
- Measure environmental sound in a live spatial mix. The archive has isolated legacy event and ambience files. Gate motion, waterfall, forge, saw, reverb and resurrection still need event- or site-specific audio measurements in the target queue.

The Forever terrain viewer offers a height-based landscape view with surface artwork for its recorded client build. Two community recreations offer visual comparison. [Forever terrain viewer](https://www.60.tools/map/terrain/529), [Argoclips's Warcraft III map](https://www.hiveworkshop.com/threads/4-arathi-basin-recreation.351754/), [Arathi Clash](https://www.fortnite.com/@torquetechllc/1137-1444-6568)
