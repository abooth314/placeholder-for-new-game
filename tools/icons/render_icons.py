#!/usr/bin/env python3
"""Validate icon recipes and render an offline HTML/SVG review sheet.

Only the Python standard library is required. Raster screenshots of this sheet
are review evidence; the assets themselves remain editable vector recipes.
"""
from __future__ import annotations

import argparse
import html
import json
import math
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ASSET = ROOT / "assets/icons/icon_recipes.json"
FRAME = ASSET.with_name("frame.svg.in")
CATEGORIES = [("class", "Classes"), ("ability", "Abilities & actions"), ("mount", "Mounts"),
              ("neutral", "Animals & objects"), ("structure", "Structures"),
              ("tree", "Trees")]
COLOR = re.compile(r"#[0-9a-fA-F]{6}\Z")
PATH_DATA = re.compile(r"[MmLlHhVvCcSsQqTtAaZz0-9.,+\-\s]+\Z")
TRANSFORM = re.compile(r"(?:translate|scale|rotate)\([0-9.,+\-\s]+\)(?:\s+(?:translate|scale|rotate)\([0-9.,+\-\s]+\))*\Z")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate_layer(layer, depth=0):
    require(isinstance(layer, dict) and depth <= 5, "Invalid or excessively nested layer")
    kind = layer.get("type")
    if kind == "group":
        require(set(layer) == {"type", "transform", "children"}, "Invalid group fields")
        require(bool(TRANSFORM.fullmatch(layer["transform"])), "Invalid group transform")
        require(isinstance(layer["children"], list) and 0 < len(layer["children"]) <= 100, "Invalid group children")
        for child in layer["children"]:
            validate_layer(child, depth + 1)
        return
    geometry = {"path": {"d"}, "circle": {"cx", "cy", "r"},
                "ellipse": {"cx", "cy", "rx", "ry"},
                "rect": {"x", "y", "width", "height", "rx"}}
    require(kind in geometry, "Unknown layer type")
    require(set(layer) == {"type", "fill", "stroke", "stroke_width", "opacity"} | geometry[kind], "Invalid layer fields")
    for color in (layer["fill"], layer["stroke"]):
        require(isinstance(color, str) and (color == "none" or COLOR.fullmatch(color)), "Invalid layer color")
    require(isinstance(layer["opacity"], (int, float)) and 0 <= layer["opacity"] <= 1, "Invalid opacity")
    require(isinstance(layer["stroke_width"], (int, float)) and 0 <= layer["stroke_width"] <= 12, "Invalid stroke width")
    if kind == "path":
        require(isinstance(layer["d"], str) and len(layer["d"]) <= 1000 and PATH_DATA.fullmatch(layer["d"]), "Invalid path data")
    else:
        for field in geometry[kind]:
            value = layer[field]
            require(isinstance(value, (int, float)) and math.isfinite(value) and -100 <= value <= 200, "Invalid geometry")


def load_and_validate():
    data = json.loads(ASSET.read_text(encoding="utf-8"))
    require(data.get("schema") == 1 and data.get("view_box") == [0, 0, 100, 100], "Unknown icon schema")
    icons = data["icons"]
    require(len(icons) <= 256 and ASSET.stat().st_size <= 1024 * 1024, "Icon book exceeds the native reader's limits")
    ids = set()
    appearances = {}
    for icon in icons:
        require(set(icon) == {"id", "category", "subject", "also_represents", "name", "palette", "layers"}, "Invalid icon fields")
        require(icon["category"] in dict(CATEGORIES), "Invalid icon category")
        require(icon["id"] == icon["category"] + "/" + icon["subject"] and icon["id"] not in ids, "Invalid or duplicate icon ID")
        ids.add(icon["id"])
        require(isinstance(icon["name"], str) and 0 < len(icon["name"]) <= 50, "Invalid label")
        require(isinstance(icon["also_represents"], list), "Invalid subject aliases")
        require(len(icon["palette"]) == 3 and all(COLOR.fullmatch(c) for c in icon["palette"]), "Invalid palette")
        require(isinstance(icon["layers"], list) and 0 < len(icon["layers"]) <= 100, "Invalid layer list")
        for layer in icon["layers"]:
            validate_layer(layer)
        appearance = json.dumps([icon["palette"], icon["layers"]], sort_keys=True)
        require(appearance not in appearances, f"Identical artwork: {icon['name']} and {appearances.get(appearance)}")
        appearances[appearance] = icon["name"]

    files = list((ROOT / "assets").glob("*/*.json")) + list((ROOT / "src/modes/coppermere/content").glob("*.json"))
    authored_ids = set()
    map_buildings = set()
    neutral_animals = set()
    for file in files:
        if file == ASSET:
            continue
        content = json.loads(file.read_text(encoding="utf-8"))
        for item in content.get("maps", []):
            map_buildings.update(site["visual"] for site in item.get("buildings", []))
        neutral_animals.update(unit["id"] for unit in content.get("units", []) if "animal" in unit)
        for records in content.values():
            if isinstance(records, list):
                authored_ids.update(record["id"] for record in records if isinstance(record, dict) and "id" in record)
    for icon in icons:
        for subject in [icon["subject"], *icon["also_represents"]]:
            require(subject.startswith("action:") or subject in authored_ids, "Unknown content subject: " + subject)

    ability_records = json.loads((ROOT / "assets/core/class_abilities.json").read_text(encoding="utf-8"))["abilities"]
    available = {icon["subject"] for icon in icons if icon["category"] == "ability"}
    require({a["id"] for a in ability_records} <= available, "A cataloged class ability has no icon")
    class_sources = [ROOT / "assets/core/definitions.json", ROOT / "assets/core/classes.json"]
    classes = {unit["id"] for file in class_sources
               for unit in json.loads(file.read_text(encoding="utf-8")).get("units", [])
               if unit.get("menu", True) and "animal" not in unit}
    require(classes <= {icon["subject"] for icon in icons if icon["category"] == "class"}, "A playable class has no icon")
    require(neutral_animals <= {icon["subject"] for icon in icons if icon["category"] == "neutral"}, "A neutral animal has no icon")
    mount_records = json.loads((ROOT / "assets/mounts/designs.json").read_text(encoding="utf-8"))["mounts"]
    mount_ids = {item["id"] for item in mount_records}
    mount_icons = [icon for icon in icons if icon["category"] == "mount"]
    require(len(mount_ids) == len(mount_records), "Duplicate mount design ID")
    require({icon["subject"] for icon in mount_icons} == mount_ids and len(mount_icons) == len(mount_ids),
            "Mount icons must cover each standalone mount exactly once")
    require(all(not icon["also_represents"] for icon in mount_icons), "Mount icons cannot alias another design")
    structure_subjects = {subject for icon in icons if icon["category"] == "structure"
                          for subject in [icon["subject"], *icon["also_represents"]]}
    require(map_buildings <= structure_subjects, "An authored map building has no icon")
    return data


def render_layer(layer):
    kind = layer["type"]
    if kind == "group":
        return '<g transform="' + html.escape(layer["transform"], quote=True) + '">' + ''.join(map(render_layer, layer["children"])) + '</g>'
    geometry = {"path": ["d"], "circle": ["cx", "cy", "r"],
                "ellipse": ["cx", "cy", "rx", "ry"], "rect": ["x", "y", "width", "height", "rx"]}
    fields = geometry[kind] + ["fill", "stroke", "stroke_width", "opacity"]
    attributes = ' '.join(f'{field.replace("_", "-")}="{html.escape(str(layer[field]), quote=True)}"' for field in fields)
    return f'<{kind} {attributes} stroke-linejoin="round" stroke-linecap="round"/>'


def render_icon(icon, index, frame):
    dark, middle, light = icon["palette"]
    layers = ''.join(map(render_layer, icon["layers"]))
    label = html.escape(icon["name"], quote=True)
    return (frame.format(dark=dark, middle=middle, light=light, layers=layers)
            .replace("icon-bg", f"bg{index}")
            .replace("<svg ", f'<svg role="img" aria-label="{label}" ', 1)
            .strip())


def gallery(data, only=None):
    frame = FRAME.read_text(encoding="utf-8")
    sections = []
    index = 0
    for category, title in CATEGORIES:
        if only and only != category:
            continue
        selected = [icon for icon in data["icons"] if icon["category"] == category]
        cards = []
        for icon in selected:
            cards.append('<div class="card">' + render_icon(icon, index, frame) + '<div class="label">' + html.escape(icon["name"]) + '</div></div>')
            index += 1
        sections.append(f'<section><h2>{title}<span>{len(selected)}</span></h2><div class="grid">' + ''.join(cards) + '</div></section>')
    return '''<!doctype html><html lang="en"><head><meta charset="utf-8"><title>Procedural icon review</title><style>
*{box-sizing:border-box}html,body{margin:0;width:900px;background:#151c24;color:#f6edda;font-family:"Segoe UI",Arial,sans-serif}
main{padding:34px 38px 40px}header{padding:0 4px 20px;border-bottom:1px solid #596265}
h1{margin:0;font-size:35px;letter-spacing:.2px}header p{margin:7px 0 0;font-size:18px;color:#b9c4bd}
section{margin-top:34px}h2{font-size:24px;letter-spacing:.4px;margin:0 0 14px;padding-bottom:10px;border-bottom:1px solid #48535a}
h2 span{font-size:16px;font-weight:400;color:#adb9b5;margin-left:14px}.grid{display:grid;grid-template-columns:repeat(2,1fr);gap:10px 14px}
.card{height:180px;background:#202b34;border:1px solid #34444a;border-radius:9px;display:flex;flex-direction:column;align-items:center;justify-content:center}
.card svg{display:block;width:135px;height:135px;flex:none}.label{font-size:22px;font-weight:600;text-align:center;line-height:29px;white-space:nowrap}
</style></head><body><main><header><h1>Game icon collection</h1><p>Procedural artwork · labeled review sheet</p></header>''' + ''.join(sections) + '''</main><script>
const cards = [...document.querySelectorAll('.card')];
const overflow = cards.filter(card => { const a=card.querySelector('.label').getBoundingClientRect(), b=card.getBoundingClientRect(); return a.left < b.left || a.right > b.right; });
document.documentElement.setAttribute('data-height', document.documentElement.scrollHeight);
document.documentElement.setAttribute('data-cards', cards.length);
document.documentElement.setAttribute('data-overflow', overflow.length);
</script></body></html>'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--gallery", type=Path, help="Write a self-contained review page")
    parser.add_argument("--category", choices=[kind for kind, _ in CATEGORIES], help="Limit a review page to one category")
    parser.add_argument("--svg-dir", type=Path, help="Export standalone SVG previews")
    args = parser.parse_args()
    data = load_and_validate()
    counts = {title: sum(i["category"] == kind for i in data["icons"]) for kind, title in CATEGORIES}
    print(f"Validated {len(data['icons'])} recipes: {counts}")
    if args.gallery:
        args.gallery.parent.mkdir(parents=True, exist_ok=True)
        args.gallery.write_text(gallery(data, args.category), encoding="utf-8", newline="\n")
        print(f"Gallery HTML: {args.gallery}")
    if args.svg_dir:
        frame = FRAME.read_text(encoding="utf-8")
        args.svg_dir.mkdir(parents=True, exist_ok=True)
        for index, icon in enumerate(data["icons"]):
            if args.category and args.category != icon["category"]:
                continue
            filename = icon["id"].replace("/", "_").replace(":", "_") + ".svg"
            (args.svg_dir / filename).write_text(render_icon(icon, index, frame) + "\n", encoding="utf-8", newline="\n")
        print(f"SVG previews: {args.svg_dir}")


if __name__ == "__main__":
    main()
