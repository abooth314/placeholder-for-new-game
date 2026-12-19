# Arathi Basin boundaries

The terrain survey covers map 529 in the installed TBC Anniversary client, build `2.5.6.69546`. The annotated plan puts named terrain areas, hills, water, terrain holes, start fences, bridges, and placed collision assets on one north-up coordinate grid. The data files use WoW world units with X increasing north, Y increasing west, and Z increasing up. [Boundary atlas](<D:/Battleground Research/Arathi Basin/media/images/surveys/legacy-boundary-atlas.png>), [boundary coordinates](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/boundaries.json>), [offline survey method](offline-survey.md)

## Instance, display map, and terrain extents

| Layer | Legacy map 529 | Remaster map 2107 |
| --- | --- | --- |
| Instance and root area | `PVPZone04`, area 3358, Arathi Basin | `ArathiBasin2`, area 10053, Arathi Basin |
| Map shown by the client | TBC Anniversary UI map 1461, map assignment 64432. Retail also has the legacy UI map 93. | Retail UI map 1366, assignment 46027. Area 10440 is an Arathi Basin entry on map 2177. |
| UI map assignment, world coordinates | X 337.50–1508.33, Y 102.08–1858.33 | X 337.50–1508.33, Y 102.08–1858.33, rounded |
| Authored terrain tile extent | Four columns and four rows, tile indices 28–31 inclusive on both axes. X and Y each 0–2133.33 on the tile grid. | Exact tile and collision survey pending. |
| Gameplay limits | Both faction gates, their fence lines, valley terrain and placed collision helpers are documented below. Full live reachability and server enforcement remain unmeasured. | Main valley and launch-gate layout visible in footage. The converted boundary WMO records model-space geometry. Placement and live movement checks remain open. |

The terrain continues outside the hills enclosing the playfield. The display extents are the rectangle used to project the battle map, and the tile extent is the outer edge of the authored terrain grid. Arathi Highlands portals are overworld entry points into an instance. [TBC UI map assignment](https://wago.tools/db2/UiMapAssignment/csv?build=2.5.6.69546), [Retail map assignment](https://wago.tools/db2/UiMapAssignment), [Retail area data](https://wago.tools/db2/AreaTable), [original entrance guide](https://archivecraft.com/townhall/pvp/battlegrounds/arathi-basin/)

For a north-up legacy UI map with normalized screen axes increasing right and down, use `u = (1858.33325 - Y) / 1756.24992` and `v = (1508.33325 - X) / 1170.83325`. These are the TBC Anniversary assignment bounds with the screen directions applied. The atlas image uses its own stated world-coordinate crop.

## Named terrain areas

Each legacy ADT terrain chunk assigns one area ID to a nominal 33⅓ × 33⅓ world-unit square. The survey compares adjacent chunks and records the 144 shared edges where the ID changes. The seven child areas each border the 3358 parent terrain, with strips of parent terrain between the children. Use the segment geometry for an exact chunk-area lookup. The listed envelopes include parent-area notches.

| Area | ID | Chunks | Edges with 3358 | Northwest X, Y | Southeast X, Y |
| --- | ---: | ---: | ---: | --- | --- |
| Trollbane Hall | 3417 | 19 | 20 | 1433.33, 1400.00 | 1266.67, 1233.33 |
| Defiler's Den | 3418 | 16 | 16 | 733.33, 733.33 | 600.00, 600.00 |
| Farm | 3420 | 14 | 16 | 900.00, 900.00 | 766.67, 766.67 |
| Blacksmith | 3421 | 37 | 28 | 1133.33, 1100.00 | 866.67, 900.00 |
| Mill, called Lumber Mill in play | 3422 | 38 | 30 | 933.33, 1333.33 | 733.33, 1033.33 |
| Mine, called Gold Mine in play | 3423 | 19 | 18 | 1233.33, 933.33 | 1100.00, 766.67 |
| Stables | 3424 | 15 | 16 | 1233.33, 1266.67 | 1133.33, 1100.00 |

Of 4,096 chunks, 3,938 carry the 3358 parent ID. Indoor WMO group and name-set lookups add detail at the halls and mine. The `WmoAreaTable` rows join to the placed model's WMO ID, name set, and optional group ID. Trollbane Hall uses WMO 116, name set 1. Defiler's Den uses WMO 138, name set 3. Gold Mine uses WMO 721 with the named mine record under name set 5. The raw placement table also exposes the actual ADT name-set field, so an indoor override association can be checked before assuming runtime selection. Gates and capture flags are gameplay objects with their own state. [Client area table](https://wago.tools/db2/AreaTable/csv?build=2.5.6.69546), [WMO area rows](https://wago.tools/db2/WmoAreaTable/csv?build=2.5.6.69546), [chunk inventory](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/terrain-chunks.csv>)

The modern map table assigns child areas 10514 Blacksmith, 10516 Lumber Mill, 10517 Farm, 10518 Stables, 10519 Gold Mine, 10520 Trollbane Hall, and 10521 Defiler's Den to parent 10053. Their exact boundaries remain open. [Retail area table](https://wago.tools/db2/AreaTable), [Retail map footage](https://www.youtube.com/watch?v=j26tqYzkrcI&t=45s)

## Outer hills and launch compounds

| Sector | Physical evidence |
| --- | --- |
| Northwest, beyond Trollbane Hall | The uphill staging shelf has a curved Alliance fence and an approach to a separate perimeter tunnel shell. Nine adjoining WMO collision placements follow the east side of that shelf, with origins spanning X 1322.57–1388.25 and Y 1259.94–1276.59. Two M2 collision placements cover other points on the shelf. The launch opening to Stables is on the lower southeast edge of the compound. |
| North and northeast | The rim rises behind the open ground between Stables and Gold Mine. The mine cuts down into the northeast bowl. Its terrain opening is separate from the mine structure's one modeled exterior portal. The old perimeter tunnel behind Trollbane Hall is a different WMO. |
| East, Gold Mine through Farm | The mine bowl, eastern bank, watercourse, and ridge frame the downhill approach to Farm and Defiler's Den. There is one narrow WMO collision placement near the Farm house at X 826.25, Y 833.67 and Z −46.28. |
| Southeast and south, beyond Defiler's Den | The staged village sits on a shelf with a separate curved Horde fence. Nine M2 collision placements are clustered east and south of the hall and along the outer southern slopes. The second perimeter tunnel shell has its origin at X 633.08, Y 704.49 and uses the same model as the Alliance-side tunnel. |
| Southwest, behind Lumber Mill | The Mill occupies a raised shelf. Its bluff drops into the interior basin and high terrain continues outward past the named-area limits. The flag ground is around Z 11.53 and the mine flag ground is at Z −110.52. |
| West, Lumber Mill toward Stables | The land falls toward the western crossing and bank, with enclosing hills behind it. The stone deck joins the banks. West and southwest named-area outlines primarily mark terrain labels. |

The eleven M2 placements use FileDataID 200293. That model contains a collision mesh of ten vertices and sixteen triangles, with local dimensions approximately 0.52 × 11.08 × 18.25 before instance scale. The ten WMO placements use FileDataID 1719969, group 56164, with a local envelope 1.19 × 11.08 × 18.25. See the individual origins, rotations, M2 scales, and WMO world bounds in the [collision placements](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/boundaries.json>). The count concerns the two explicitly named collision models. Buildings, fences, cliffs, props and any server-side restrictions provide other physical constraints.

The match starts behind each faction's gate. The remaster tour shows both barriers and their frames. The Classic recording shows movement through the opening at launch. A Wrath 3.3.5 player recording reports an invisible wall behind Trollbane Hall. Blizzard discussed terrain adjustments for Arathi Basin in a 2020 Classic PTR note. These furnish build-specific observations. [Trollbane gate](https://www.youtube.com/watch?v=uoYfP8buKSg&t=155s), [Defiler's Den gate](https://www.youtube.com/watch?v=uoYfP8buKSg&t=576s), [Classic launch](https://www.youtube.com/watch?v=WjZLPJcmPNM&t=72s), [Wrath wall footage](https://www.youtube.com/watch?v=I3JijDeLvkc), [Blizzard Classic PTR note](https://us.forums.blizzard.com/en/wow/t/wsg-map-change-in-the-ptr/707787/19)

## Trigger volumes and faction exits

The Classic and Wrath community server implementations identify two historical faction exit triggers. The current public table still has their volumes under legacy map 529. Their centers lie near the two perimeter tunnel placements. The Classic handler shows the matching faction leaving the battleground on entry. Exact behavior varies by build. [Client trigger rows](https://wago.tools/db2/AreaTrigger/csv), [Classic handler](https://github.com/cmangos/mangos-classic/blob/2c1eee6537e071e46c4fcc96446a4a487777b15c/src/game/BattleGround/BattleGroundAB.cpp#L177), [Wrath handler](https://335.trinitycore.net/d9/d52/battlegroundab_8cpp_source)

| Trigger | Historical role | Center X, Y, Z | Length × width × height | Yaw |
| --- | --- | --- | --- | --- |
| 3948 | Alliance exit | 1394.36, 1303.64, −8.03 | 7.31 × 16.89 × 17.64 | 0.3665 rad |
| 3949 | Horde exit | 627.19, 699.96, −11.99 | 7.89 × 14.22 × 17.28 | 3.3340 rad |

The exact TBC Anniversary snapshot yields seven rows on map 529. Five spherical volumes lie near the pickups at Stables (3866), Farm (3867), Mill (3868), Mine (3869), and Blacksmith (3870). The Mine sphere has radius 5 world units, and the others radius 4. The two stage-site boxes are Trollbane Hall 4020 and Defiler's Den 4021, with unverified live effects. The historical 3948 and 3949 rows occur in the separate Retail legacy-map snapshot. That snapshot also has two further boxes on 529 and yields zero rows for remaster map 2107 in this table. Server behavior and other trigger systems can provide further restrictions. [Anniversary AreaTrigger table](https://wago.tools/db2/AreaTrigger/csv?build=2.5.6.69546), [recorded geometry and action-set IDs](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/area-trigger-volumes.json>)

## Water, bridges, and terrain holes

Blacksmith stands between channels. The north and south Blacksmith stone crossings use legacy bridge 03, and the west and east crossings use bridge 02. The atlas puts four exact WMO placements over the terrain. Bridge cross-section heights in the separate CSV sample underlying terrain at fixed Y to both sides of each crossing. The bridge model sheets supply deck/rail appearance and local measurements. [Crossing placements](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/crossing-placements.json>), [under-bridge terrain transects](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/bridge-terrain-transects.csv>)

The full client grid declares 276 liquid layers. Exact authored cell masks contain 3,868 Slow Water cells and 1,023 Ocean cells on the overall terrain. Slow Water includes several local levels, with the broad central flat water at about Z −66.89. The atlas paints the Slow Water cells where the flat layer is at least 0.15 units above the terrain sample at the cell center. Vertices, waterfall models, bridge geometry, and local object collisions can alter how the edge looks and plays. The source records let an agent query water occupancy and sampled vertical clearance separately. [Liquid layers](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/liquid-layers.csv>), [Slow Water cell centers](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/river-cell-centers.csv>)

There are 44 terrain-hole cells, recorded as 52 outer edges on the 4⅙-unit cell grid. Their three connected clusters have 16 cells at the mine, 16 at the Horde perimeter tunnel, and 12 at the Alliance perimeter tunnel. Terrain holes describe omitted terrain geometry and can be covered by an inserted WMO shell. Arathi Blizzard freezes the water and changes movement options. [Local terrain holes](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/boundaries.json>), [Arathi Blizzard](https://news.blizzard.com/en-us/article/20564524/jump-into-this-week-s-pvp-brawl)

## Remaining movement checks

Exact live walkability along all outer ridges, phase changes and pregame resets, cave collision and tower access, submerged depth beside structures, plus remaster and Frozen Brawl collision need a traversed reference in the matching build. The client data here fixes terrain and object placement at a documented patch. Public match footage establishes some playable paths and gate states.
