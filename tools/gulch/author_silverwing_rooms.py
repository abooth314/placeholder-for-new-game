"""Add the compressed Silverwing court-to-corner-room twin arch.

The two adjacent openings adapt the two measured Retail SmallRoom links to
the prototype's existing, smaller hall. They are not source-positioned portals.
Only the Moonwood hall recipe is changed; floors and upper supports stay intact.
"""
import json
from pathlib import Path

PATH = Path(__file__).resolve().parents[2] / "assets/gulch/scenery.json"
data = json.loads(PATH.read_text(encoding="utf-8"))
hall, = (v for v in data["visuals"] if v["id"] == "gulch:moon_hall")
parts = hall["parts"]
pier = {
    "primitive": "box", "center": [12.35, 1.475, 3.85],
    "size": [0.72, 3.75, 0.83], "color": [0.265, 0.285, 0.365],
    "finish": "masonry", "solid": True,
}
assert any(p.get("center") == [12.35, 3.555, 3.85] and p.get("solid") for p in parts)
if pier not in parts:
    parts.append(pier)
    # Fine bands are visual only; the pier above owns collision.
    for y, size in ((0.34, [0.82, 0.24, 0.96]), (2.85, [0.82, 0.20, 0.96])):
        parts.append({"primitive": "box", "center": [12.35, y, 3.85], "size": size,
                      "color": [0.32, 0.36, 0.40], "finish": "mineral"})
routes = hall["route_points"]
for old, new in (([12.35, 0.17, 2.8], [11.05, 0.17, 2.8]),
                 ([12.35, 0.17, 7.85], [11.05, 0.17, 7.85])):
    if old in routes:
        routes[routes.index(old)] = new
    else:
        assert new in routes
for p in ([13.65, 0.17, 2.8], [13.65, 0.17, 7.85]):
    if p not in routes:
        routes.append(p)
PATH.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
