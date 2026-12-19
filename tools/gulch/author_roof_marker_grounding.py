"""Give the Moonwood roof marker a visible basin and buried solid footing.

The terrain shelf and marker placement are native Gulch controls. The stone's
top remains above that shelf while its solid lower footing extends below it.
Only this marker's JSON object is replaced; other scenery recipes are kept.
"""
import json
from pathlib import Path

PATH = Path(__file__).resolve().parents[2] / "assets/gulch/scenery.json"
original = PATH.read_text(encoding="utf-8")
decoder = json.JSONDecoder()
at = original.index("[", original.index('"visuals"')) + 1
edit = None
while True:
    while original[at].isspace() or original[at] == ",":
        at += 1
    if original[at] == "]":
        break
    marker, end = decoder.raw_decode(original, at)
    if marker["id"] == "gulch:moon_roof_marker":
        base, = (p for p in marker["parts"] if p["primitive"] == "box" and p["center"][0] == 0
                 and p["size"][0] == 3.74 and p["size"][2] == 3.49)
        assert (base["center"][1], base["size"][1]) in ((-0.51, 1.17), (-2.46, 5.07), (-2.0, 6.0))
        base["center"][1], base["size"][1], base["solid"] = -2.0, 6.0, True
        indent = original[original.rfind("\n", 0, at) + 1:at]
        replacement = json.dumps(marker, indent=2, ensure_ascii=False).replace("\n", "\n" + indent)
        edit = (at, end, replacement)
        break
    at = end
assert edit is not None, "Moonwood roof marker is missing"
begin, end, replacement = edit
updated = original[:begin] + replacement + original[end:]
assert PATH.read_text(encoding="utf-8") == original, "Scenery changed during authoring"
if updated != original:
    PATH.write_text(updated, encoding="utf-8")
