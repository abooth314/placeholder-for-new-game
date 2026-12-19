# Coast and terrain detail pass

The Island is oriented with the Horde keep north, Alliance keep south, Hangar
east and Docks west. This pass keeps the surveyed objective anchors and the
existing height and water surfaces. It adds procedural, editable visual recipes
and selected source-position scenery. It does not import finished models,
textures, or source mesh geometry into the runtime.

## Offshore ice

The retained research archive's numeric placements and bounding boxes identify
39 offshore instances of six iceberg families, model IDs 194597 through 194602,
that were omitted by the prior scenery reduction. `tools/isle/author_coast_icebergs.py`
generates six independent faceted procedural forms, a numeric placement table,
and a survey receipt. Their source positions, scales, and headings are retained
in `coast-icebergs-survey.json`; their silhouettes, materials and facets are
approximations. Original source mesh collision is not recreated: these shapes are
presentation only, and do not add traversable ice or physical barriers.

## Quarry and vegetation

`tools/isle/author_quarry_scatter.py` selects 39 candidate mineral stones from
five additional source families and makes new procedural blue rock recipes.
It preserves source horizontal positions, yaw and scale while seating them on
the native terrain. Road, water and objective clearance can omit candidates at
runtime. The previous generic Quarry stone has also been recolored blue, while
the existing brighter Quarry terrain material is retained. These small rocks are
visual only; they are not modeled as obstacle collision.

`tools/isle/author_extra_trees.py` selects 33 additional pine and tree candidates
from source positions that survived ground and separation checks. Placement uses
the existing path, building, keep and objective exclusions; those trees use the
existing native tree collision, and runtime clearance rules can omit candidates.
These figures are candidate counts rather than a promise that all are displayed.

## Exposed slopes

The terrain material now uses a smooth, computed slope weight from the existing
fine height survey to reveal gray stone on steeper slopes and reduce grass there.
The normal heightfield, liquid, and walking physics are unchanged. This is an
appearance reconstruction, not a claim that cliffs or all obscured terrain match
the original at full resolution. Quarry coloration remains a separate mask.
