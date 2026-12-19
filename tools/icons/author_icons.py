#!/usr/bin/env python3
"""Author the game's unwired, editable 100-unit vector icon recipes.

This is an illustrator's source file, not a screen capture of a game model.
The generated JSON contains the finished layered vectors and can be edited
without running this program. See assets/icons/README.md for the format.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DESTINATION = ROOT / "assets/icons/icon_recipes.json"
INK = "#171923"
PALE = "#fff1c6"
STEEL = "#bacbd0"
GOLD = "#f4c766"
WOOD = "#9e653e"
WHITE = "#fff5df"


def path(d, fill="none", stroke=INK, width=2.6, opacity=1):
    return {"type": "path", "d": d, "fill": fill, "stroke": stroke,
            "stroke_width": width, "opacity": opacity}


def circ(x, y, r, fill, stroke=INK, width=2.6, opacity=1):
    return {"type": "circle", "cx": x, "cy": y, "r": r, "fill": fill,
            "stroke": stroke, "stroke_width": width, "opacity": opacity}


def ellipse(x, y, rx, ry, fill, stroke=INK, width=2.6, opacity=1):
    return {"type": "ellipse", "cx": x, "cy": y, "rx": rx, "ry": ry,
            "fill": fill, "stroke": stroke, "stroke_width": width, "opacity": opacity}


def rect(x, y, w, h, fill, stroke=INK, width=2.6, radius=0, opacity=1):
    return {"type": "rect", "x": x, "y": y, "width": w, "height": h,
            "rx": radius, "fill": fill, "stroke": stroke, "stroke_width": width,
            "opacity": opacity}


def group(items, transform):
    return {"type": "group", "transform": transform, "children": items}


def spark(x=76, y=25, size=8, color=PALE):
    return [path(f"M {x} {y-size} Q {x+1} {y-1} {x+size} {y} Q {x+1} {y+1} {x} {y+size} Q {x-1} {y+1} {x-size} {y} Q {x-1} {y-1} {x} {y-size} Z", color, "none", 0)]


def rays(color=GOLD):
    lines = []
    for a in range(0, 360, 45):
        r = math.radians(a)
        x1, y1 = 50 + 31*math.cos(r), 49 + 31*math.sin(r)
        x2, y2 = 50 + 40*math.cos(r), 49 + 40*math.sin(r)
        lines.append(path(f"M {x1:.1f} {y1:.1f} L {x2:.1f} {y2:.1f}", "none", color, 2.4, .85))
    return lines


def cross(x=50, y=49, scale=1, color=PALE):
    return [group([path("M 45 33 H 55 V 43 H 65 V 53 H 55 V 66 H 45 V 53 H 35 V 43 H 45 Z", color)],
                  f"translate({x-50} {y-49}) translate(50 49) scale({scale}) translate(-50 -49)")]


def shield(body="#668b9d", trim=GOLD):
    return [path("M 50 17 Q 66 23 76 25 L 73 55 Q 70 73 50 83 Q 30 73 27 55 L 24 25 Q 37 23 50 17 Z", trim),
            path("M 50 23 Q 62 28 70 29 L 68 54 Q 66 68 50 77 Q 35 69 32 54 L 30 30 Z", body),
            path("M 50 26 L 50 75", "none", "#d8e9e5", 1.7, .7),
            path("M 33 33 Q 41 31 46 29", "none", "#ffffff", 2, .42)]


def blade(color=STEEL):
    return [path("M 61 17 L 71 9 L 68 22 L 43 58 L 35 52 Z", color),
            path("M 62 18 L 41 54", "none", "#f6ffff", 2),
            path("M 29 48 L 48 61 L 45 66 L 26 54 Z", GOLD),
            path("M 33 59 L 25 72 L 30 76 L 39 63 Z", "#84583c"),
            circ(25, 75, 3.4, GOLD)]


def arrow(color=PALE):
    return [path("M 21 73 L 71 24", "none", "#29202a", 7),
            path("M 21 73 L 71 24", "none", color, 3),
            path("M 64 18 L 82 14 L 78 32 L 71 25 Z", STEEL),
            path("M 22 59 L 19 72 L 32 69 L 39 60 L 29 62 Z", "#cc7945"),
            path("M 28 64 L 20 72", "none", PALE, 1.5)]


def bow():
    return [path("M 35 15 Q 77 49 35 82", "none", INK, 9),
            path("M 35 15 Q 77 49 35 82", "none", "#d09653", 5),
            path("M 35 15 L 48 49 L 35 82", "none", PALE, 1.8),
            path("M 18 49 H 76", "none", INK, 5),
            path("M 18 49 H 76", "none", PALE, 2),
            path("M 72 42 L 84 49 L 72 56 Z", STEEL)]


def hammer():
    return [path("M 31 78 L 66 34", "none", INK, 10),
            path("M 31 78 L 66 34", "none", "#a57248", 6),
            path("M 53 20 L 67 12 L 81 25 L 72 42 L 55 37 L 46 28 Z", "#899fa9"),
            path("M 56 21 L 67 17 L 76 26", "none", "#f2ffff", 2),
            path("M 57 34 L 70 38", "none", "#5e6b70", 2)]


def bolt():
    return [path("M 22 69 Q 33 47 53 40 L 66 27 L 80 23 L 75 38 L 62 51 Q 55 69 22 69 Z", "#9e75e4"),
            path("M 29 64 Q 47 52 65 39", "none", "#f8deff", 4),
            path("M 65 36 L 82 23 L 75 40 Z", "#fff3ff", "none", 0)] + spark(76, 20, 7, "#f8e8ff")


def rune(color="#a5e0ff"):
    return [circ(50, 50, 30, "#34304c", color, 3),
            circ(50, 50, 22, "none", "#8276c2", 1.5),
            path("M 50 29 L 61 50 L 50 70 L 39 50 Z M 39 50 H 61 M 50 29 V 70", "none", color, 2.6),
            circ(50, 50, 4, "#f2fcff", "none", 0)]


def burst(color="#ffbd5c"):
    return [path("M 49 13 L 55 32 L 70 20 L 65 39 L 85 39 L 69 50 L 83 64 L 63 61 L 59 82 L 49 67 L 36 82 L 36 63 L 17 67 L 30 51 L 15 41 L 35 38 L 31 20 L 45 32 Z", color),
            path("M 49 29 L 54 42 L 66 38 L 60 50 L 68 58 L 55 57 L 50 69 L 45 57 L 33 60 L 40 49 L 34 42 L 46 42 Z", "#fff0ba", "none", 0)]


def heart(color="#e77b78"):
    return [path("M 50 76 C 45 71 23 56 23 41 C 23 26 41 23 50 36 C 59 23 77 26 77 41 C 77 56 55 71 50 76 Z", color),
            path("M 29 39 Q 30 31 38 31", "none", "#fff2dd", 3, .7)]


def leaf(color="#77bd77"):
    return [path("M 21 76 Q 22 32 75 19 Q 77 65 21 76 Z", color),
            path("M 23 76 Q 43 51 72 24 M 43 55 L 34 40 M 53 45 L 67 48", "none", "#d6edb1", 2.5)]


def boot():
    return [path("M 38 16 L 60 18 L 57 49 Q 60 58 76 62 L 78 75 Q 77 80 69 80 L 27 80 Q 20 79 20 72 L 23 63 L 36 60 Z", "#9c6d50"),
            path("M 25 68 Q 44 70 58 64 M 37 23 L 57 25 M 36 31 L 56 33", "none", "#efcc9d", 2.2),
            path("M 23 76 L 75 76", "none", "#49362f", 4)]


def eye():
    return [path("M 16 50 Q 49 19 84 50 Q 50 81 16 50 Z", "#e1d1bd"),
            circ(50, 50, 15, "#89b695"), circ(50, 50, 7, "#252835", "none", 0),
            circ(54, 45, 2.8, WHITE, "none", 0)]


def book():
    return [path("M 16 24 Q 34 18 50 29 Q 65 18 84 24 L 84 73 Q 65 67 50 79 Q 34 67 16 73 Z", "#ceac78"),
            path("M 50 29 V 79 M 21 30 Q 35 27 44 33 M 21 38 Q 35 35 44 40 M 56 33 Q 68 27 79 30", "none", "#6b513c", 2),
            path("M 65 38 V 59 M 56 47 H 74", "none", "#f1da8b", 4)]


def ring():
    return [ellipse(50, 66, 35, 12, "#4b3758", "#b998d0", 3),
            ellipse(50, 66, 22, 7, "#79619a", "#e1d4fa", 1.8),
            path("M 50 61 V 72 M 40 66 H 60", "none", WHITE, 2.5)]


def snowflake():
    a = [circ(50, 50, 7, "#e4fcff", "#93d6f0", 2)]
    for deg in range(0, 360, 60):
        a.append(group([path("M 50 42 L 50 17 M 50 26 L 43 21 M 50 26 L 57 21", "none", "#d7f8ff", 4)], f"rotate({deg} 50 50)"))
    return a


def flame():
    return [path("M 50 81 Q 22 77 29 53 Q 32 41 42 35 Q 39 52 49 49 Q 60 41 55 18 Q 79 40 73 59 Q 69 76 50 81 Z", "#f88837"),
            path("M 50 76 Q 38 73 40 61 Q 41 54 49 47 Q 48 59 57 57 Q 63 64 60 71 Q 56 76 50 76 Z", "#ffe48a", "none", 0)]


def hood(kind):
    colors = {"archer":("#446d59", "#a1ca87"), "infiltrator":("#493f61", "#a28bc7"),
              "cleric":("#e0d2a9", "#f6e5ad"), "arcanist":("#625281", "#d2b2ed")}
    cloth, trim = colors[kind]
    result = [path("M 15 88 Q 18 66 32 62 L 30 44 Q 29 20 50 17 Q 71 20 70 44 L 68 62 Q 82 66 85 88 Z", cloth),
              path("M 28 43 Q 29 19 50 19 Q 72 20 72 43 L 64 64 L 36 64 Z", trim),
              path("M 34 42 Q 35 28 50 27 Q 65 28 66 42 L 63 57 Q 58 66 50 68 Q 42 66 37 57 Z", "#b68164"),
              path("M 35 42 L 43 44 M 57 44 L 65 42", "none", "#392f34", 3),
              path("M 46 58 Q 50 61 54 58", "none", "#754d47", 1.8)]
    if kind == "infiltrator":
        result += [path("M 35 51 L 50 55 L 65 51 L 63 62 L 50 68 L 37 62 Z", "#302c3d"),
                   path("M 38 54 L 50 57 L 62 54", "none", "#a899bb", 1.5)]
    elif kind == "cleric":
        result += cross(50, 29, .36, GOLD)
        result += [circ(50, 77, 5, GOLD), path("M 50 73 V 81 M 46 77 H 54", "none", WHITE, 2)]
    elif kind == "arcanist":
        result += [path("M 23 32 L 51 8 L 69 32 Q 52 27 23 32 Z", cloth),
                   path("M 26 30 Q 48 24 70 31", "none", trim, 3), circ(50, 25, 3, "#85e8ff")]
    else:
        result += [path("M 28 69 L 45 83 M 72 69 L 55 83", "none", "#d0b278", 3)]
    return result


def knight(paladin=False):
    metal = "#b5b8a8" if paladin else "#8ca3ad"
    trim = "#e7bd67" if paladin else "#c5d7d8"
    result = [path("M 12 88 Q 16 66 34 62 L 66 62 Q 84 66 88 88 Z", "#455b70" if not paladin else "#865c40"),
              path("M 20 67 L 34 59 L 42 72 L 34 84 L 17 79 Z", metal),
              path("M 80 67 L 66 59 L 58 72 L 66 84 L 83 79 Z", metal),
              path("M 30 41 Q 30 19 50 18 Q 70 19 70 41 L 66 63 L 50 72 L 34 63 Z", metal),
              path("M 32 42 L 68 42 L 66 51 L 34 51 Z", "#26343b"),
              path("M 50 24 V 64 M 37 58 L 45 61 M 63 58 L 55 61", "none", trim, 3),
              path("M 37 34 Q 50 27 63 34", "none", "#e9f3e7", 2.5)]
    if paladin:
        result += [path("M 30 29 L 16 17 L 21 34 L 30 39 M 70 29 L 84 17 L 79 34 L 70 39", GOLD),
                   path("M 50 13 L 53 20 L 50 27 L 47 20 Z", "#fff4b8")]
    return result


def animal(kind):
    if kind == "horse":
        return [path("M 29 81 L 35 64 L 32 41 L 37 24 L 34 15 L 42 19 L 49 14 L 52 23 Q 61 23 67 31 L 77 45 L 75 57 Q 71 62 62 59 L 60 71 L 72 82 Z", "#ae7955"),
                path("M 33 42 Q 22 32 30 20 L 39 27 L 36 48 L 40 72 L 29 81 Z", "#563b36"),
                path("M 53 28 Q 62 30 66 38 M 62 55 L 73 54", "none", "#e8bd91", 2),
                circ(60, 40, 2.5, "#202027", "none", 0), circ(72, 51, 1.7, "#4b3030", "none", 0)]
    if kind == "bat":
        return [path("M 45 39 Q 28 18 10 23 Q 19 33 16 52 Q 26 44 32 54 Q 37 48 43 58 L 50 66 L 57 58 Q 63 48 68 54 Q 74 44 84 52 Q 81 33 90 23 Q 72 18 55 39 Z", "#755f81"),
                path("M 45 42 L 40 30 L 47 34 L 50 28 L 53 34 L 60 30 L 55 42 Q 60 49 56 60 L 50 69 L 44 60 Q 40 49 45 42 Z", "#433b50"),
                path("M 17 27 Q 29 29 42 47 M 83 27 Q 71 29 58 47", "none", "#c1a5b6", 2),
                circ(47, 46, 1.8, "#ffe8a1", "none", 0), circ(53, 46, 1.8, "#ffe8a1", "none", 0)]
    return [path("M 38 48 L 22 35 L 13 42 M 37 53 L 18 52 L 12 62 M 39 59 L 25 66 L 22 78 M 42 64 L 35 77 M 62 48 L 78 35 L 87 42 M 63 53 L 82 52 L 88 62 M 61 59 L 75 66 L 78 78 M 58 64 L 65 77", "none", "#c2a2a2", 5),
            ellipse(50, 57, 18, 17, "#523b49"), ellipse(50, 40, 11, 11, "#674858"),
            circ(46, 38, 2, "#f3c27c", "none", 0), circ(54, 38, 2, "#f3c27c", "none", 0),
            path("M 41 56 L 50 48 L 59 56 L 50 66 Z", "#a86f71", "none", 0)]


def mount_art(kind):
    """Individually drawn portraits of the standalone mount designs."""
    if kind == "ironbound-destrier":
        return [
            path("M 17 87 Q 20 67 29 56 Q 21 42 27 29 L 34 24 L 33 14 L 41 20 L 47 17 L 50 26 Q 61 27 66 37 L 78 51 L 77 60 Q 72 66 62 62 L 58 70 Q 64 77 73 85 Z", "#634b3d"),
            path("M 27 31 Q 18 37 22 48 L 18 56 L 24 59 L 18 68 L 24 70 L 19 80 L 30 86 L 37 76 L 34 57 L 31 40 Z", "#26262a"),
            path("M 45 28 Q 56 28 62 37 L 70 48 L 65 54 L 55 49 L 48 41 Z", "#8e9da0"),
            path("M 47 31 Q 57 31 61 37 L 65 43 M 52 34 L 54 43", "none", "#d8e5db", 1.8),
            path("M 50 52 Q 59 58 69 55 L 75 53 M 32 49 Q 38 55 48 57 L 58 64", "none", "#2e2422", 5),
            path("M 50 52 Q 59 58 69 55 L 75 53 M 32 49 Q 38 55 48 57 L 58 64", "none", "#c7a874", 2),
            circ(58, 49, 2.4, "#e3bf78", INK, 1), circ(73, 57, 1.4, "#292122", "none", 0),
            path("M 24 81 Q 40 70 59 72 L 66 86 H 23 Z", "#35566a"),
            path("M 28 81 Q 42 75 60 77 M 30 84 H 61", "none", "#d3bd82", 1.8),
            circ(34, 79, 1.2, GOLD, "none", 0), circ(49, 77, 1.2, GOLD, "none", 0)
        ]
    if kind == "mossrunner-hart":
        return [
            path("M 43 34 L 34 24 L 30 11 M 35 25 L 23 20 L 19 13 M 33 23 L 36 12 M 54 31 L 64 21 L 67 10 M 63 22 L 75 16 L 78 9 M 64 21 L 61 12", "none", INK, 5.5),
            path("M 43 34 L 34 24 L 30 11 M 35 25 L 23 20 L 19 13 M 33 23 L 36 12 M 54 31 L 64 21 L 67 10 M 63 22 L 75 16 L 78 9 M 64 21 L 61 12", "none", "#d4bc83", 3),
            path("M 24 85 Q 25 65 34 55 Q 29 44 35 32 L 42 28 L 45 21 L 50 29 Q 60 28 65 38 L 76 51 L 73 58 L 64 60 L 59 66 L 66 85 Z", "#ae7953"),
            path("M 35 40 Q 23 39 21 31 Q 31 27 39 35 M 51 32 Q 56 25 64 26 Q 63 34 58 38", "#d0a47a"),
            path("M 53 40 Q 61 41 64 47 M 63 55 Q 69 57 74 54", "none", "#f1d5a5", 2),
            circ(58, 43, 2.4, "#242421", "none", 0), circ(72, 53, 1.4, "#463128", "none", 0),
            path("M 30 56 Q 45 62 64 58 M 40 58 L 43 73", "none", "#476a4d", 4),
            path("M 24 80 Q 43 71 61 76 L 66 85 H 22 Z", "#456e52"),
            path("M 30 82 Q 42 76 57 80", "none", "#d2c58d", 2),
            circ(35, 68, 1.9, "#f0ddae", "none", 0), circ(42, 64, 1.4, "#f0ddae", "none", 0),
            circ(48, 69, 1.5, "#f0ddae", "none", 0), circ(62, 58, 2.1, GOLD, INK, 1)
        ]
    if kind == "dawnbell-ram":
        return [
            path("M 28 33 Q 13 30 14 48 Q 15 65 29 64 Q 38 63 36 52 Q 33 44 25 47 Q 22 49 25 55 Q 20 51 22 45 Q 25 38 33 42 Z", "#c3a46a"),
            path("M 72 33 Q 87 30 86 48 Q 85 65 71 64 Q 62 63 64 52 Q 67 44 75 47 Q 78 49 75 55 Q 80 51 78 45 Q 75 38 67 42 Z", "#c3a46a"),
            path("M 18 47 Q 19 36 29 36 M 82 47 Q 81 36 71 36 M 19 54 L 24 57 M 81 54 L 76 57", "none", "#f5d999", 2),
            path("M 22 82 Q 20 69 29 62 Q 26 53 32 43 Q 36 34 50 34 Q 64 34 68 43 Q 74 53 71 62 Q 80 69 78 82 Q 66 88 50 86 Q 34 88 22 82 Z", "#ddd2b7"),
            circ(31, 64, 6, "#f1e5c9"), circ(27, 73, 6, "#e8dcc1"), circ(37, 77, 7, "#f1e5c9"),
            circ(69, 64, 6, "#f1e5c9"), circ(73, 73, 6, "#e8dcc1"), circ(63, 77, 7, "#f1e5c9"),
            path("M 35 42 Q 50 35 65 42 L 64 62 Q 60 73 50 76 Q 40 73 36 62 Z", "#68615a"),
            path("M 41 47 L 47 49 M 59 47 L 53 49", "none", "#e9d8ad", 2),
            circ(43, 51, 2, "#211f20", "none", 0), circ(57, 51, 2, "#211f20", "none", 0),
            path("M 43 65 Q 50 60 57 65 L 55 70 L 50 72 L 45 70 Z", "#eee2c5"),
            path("M 47 76 L 50 84 L 53 76", "#c9bb9f"),
            path("M 38 79 Q 50 82 62 79", "none", "#946c48", 3), circ(50, 83, 4, "#d5ae61", INK, 1.5)
        ]
    if kind == "starveil-lynx":
        return [
            path("M 23 54 L 22 25 L 33 34 L 37 17 L 43 31 Q 50 28 57 31 L 63 17 L 67 34 L 78 25 L 77 54 Q 79 68 68 78 L 50 85 L 32 78 Q 21 68 23 54 Z", "#66758d"),
            path("M 25 29 L 28 48 L 36 39 Z M 75 29 L 72 48 L 64 39 Z", "#303949"),
            path("M 33 34 L 35 15 M 67 34 L 65 15", "none", "#b9d7d9", 2.2),
            path("M 42 34 L 47 14 L 51 31 L 57 17 L 61 36 L 51 42 Z", "#9dd5da"),
            path("M 47 16 L 49 30 M 56 19 L 55 33", "none", "#e7ffff", 1.8),
            path("M 28 58 L 17 61 L 29 64 L 20 69 L 34 70 M 72 58 L 83 61 L 71 64 L 80 69 L 66 70", "none", "#dce8df", 1.8),
            path("M 31 48 Q 38 43 44 49 L 40 55 L 33 54 Z M 69 48 Q 62 43 56 49 L 60 55 L 67 54 Z", "#b4e6d9"),
            path("M 38 49 V 54 M 62 49 V 54", "none", "#283343", 2.3),
            path("M 34 63 Q 42 57 50 63 Q 58 57 66 63 L 63 72 Q 50 79 37 72 Z", "#bbc9c9"),
            path("M 45 62 L 55 62 L 50 67 Z", "#3a3d4b"),
            path("M 50 67 V 72 M 50 72 Q 46 74 43 72 M 50 72 Q 54 74 57 72", "none", "#4a515c", 1.5),
            path("M 33 77 Q 50 84 67 77 L 71 85 H 29 Z", "#615783"),
            path("M 50 77 L 52 80 L 50 83 L 48 80 Z", "#b8f2ec", "none", 0)
        ] + spark(77, 20, 5, "#b9edee")
    if kind == "sunvow-courser":
        return [
            circ(49, 42, 28, "none", "#e9c477", 2.2, .8),
            path("M 49 10 V 16 M 28 18 L 32 23 M 70 18 L 66 23 M 76 36 L 82 34", "none", "#f8d98d", 2.5),
            path("M 18 86 Q 22 67 31 57 Q 26 42 32 30 L 38 25 L 37 15 L 45 20 L 50 17 L 53 26 Q 64 28 68 39 L 79 53 L 76 61 Q 71 65 62 61 L 58 70 Q 65 77 74 86 Z", "#e8ddbf"),
            path("M 31 31 Q 21 36 23 48 L 19 58 L 25 60 L 21 71 L 28 73 L 24 84 L 37 84 L 38 69 L 34 51 Z", "#bfb299"),
            path("M 44 26 L 50 20 L 57 27 L 62 37 L 68 45 L 62 52 L 51 47 Z", "#c59e56"),
            path("M 50 24 L 53 34 L 61 30 M 53 34 L 59 42", "none", "#fff0b4", 2),
            path("M 50 52 Q 62 58 73 54 M 31 49 Q 38 55 49 57 L 59 65", "none", "#754c34", 4),
            path("M 50 52 Q 62 58 73 54", "none", "#e5c274", 1.7),
            circ(58, 49, 2.2, "#5a4935", "none", 0), circ(73, 55, 1.3, "#6b5948", "none", 0),
            path("M 23 81 Q 42 71 61 74 L 70 86 H 21 Z", "#994e3e"),
            path("M 27 82 Q 43 76 62 79", "none", "#f0cf7d", 2),
            path("M 45 76 L 48 79 L 45 82 L 42 79 Z", "#f9df9a", "none", 0)
        ]
    if kind == "gloamfang":
        return [
            path("M 21 54 L 23 29 L 35 37 Q 45 30 57 34 L 69 26 L 76 39 L 75 54 Q 82 60 80 68 L 70 77 L 55 83 L 35 79 Q 23 72 21 54 Z", "#525c63"),
            path("M 24 31 L 28 46 L 35 39 Z M 70 30 L 65 41 L 73 43 Z", "#1e2229"),
            path("M 27 46 Q 35 38 42 40 M 58 40 Q 65 38 71 45", "none", "#8b9a94", 1.7),
            path("M 25 57 Q 31 52 39 55 L 43 59 L 36 61 Z M 57 55 Q 65 51 73 55 L 70 60 L 61 61 Z", "#b9d596"),
            path("M 34 56 L 36 60 M 65 56 L 64 60", "none", "#20252a", 2.2),
            path("M 25 66 L 14 65 M 26 70 L 15 72 M 73 66 L 85 64 M 72 70 L 84 73", "none", "#a2b0a8", 1.7),
            path("M 32 66 Q 40 61 50 66 Q 59 61 69 65 L 67 73 Q 56 80 50 78 Q 42 80 33 74 Z", "#7c8585"),
            path("M 45 65 L 55 65 L 50 70 Z", "#272c32"),
            path("M 37 71 L 39 79 L 42 72 M 60 72 L 63 79 L 65 71", "#e8e1c8"),
            path("M 31 78 Q 49 84 69 77 L 73 85 H 27 Z", "#34313d"),
            path("M 34 80 Q 51 84 67 79", "none", "#8b9690", 2),
            circ(50, 82, 2.2, "#9eb29d", INK, 1)
        ]
    if kind == "flinttusk-boar":
        return [
            path("M 22 84 Q 18 69 26 57 L 23 47 L 30 45 L 26 35 L 34 38 L 32 26 L 40 32 L 43 22 L 48 30 Q 62 30 67 40 L 78 49 Q 83 56 80 64 Q 77 73 64 73 L 59 84 Z", "#776356"),
            path("M 25 46 L 19 35 L 31 39 M 35 34 L 30 21 L 41 29 M 45 30 L 45 17 L 52 28", "#403a35"),
            path("M 34 46 Q 25 38 20 42 Q 21 51 30 55 Z", "#9a7d67"),
            path("M 54 50 Q 68 44 77 51 Q 85 56 81 64 Q 77 72 62 70 L 52 65 Z", "#554b43"),
            ellipse(72, 59, 8, 6, "#aa8c73"), circ(69, 58, 1.4, "#403530", "none", 0), circ(75, 59, 1.4, "#403530", "none", 0),
            path("M 51 66 Q 54 76 63 72 Q 70 69 68 58 Q 66 67 60 66 Z", "#eadcb6"),
            path("M 41 48 Q 47 44 52 48", "none", "#d0aa7c", 2), circ(48, 50, 2.4, "#d8b06b", INK, 1),
            path("M 27 76 Q 37 67 49 69 L 57 85 H 24 Z", "#85867a"),
            path("M 27 79 L 49 73 M 32 83 L 52 78", "none", "#c4b78c", 2),
            circ(32, 78, 1.4, GOLD, "none", 0), circ(45, 74, 1.4, GOLD, "none", 0)
        ]
    if kind == "cinderwing-drake":
        return [
            path("M 16 82 L 23 53 L 40 42 L 39 67 L 58 85 Z", "#8f5e4b"),
            path("M 21 77 L 27 56 L 39 47 M 26 76 L 32 59 L 40 53 M 32 79 L 37 65 L 43 59", "none", "#d29a75", 2),
            path("M 29 85 Q 30 68 38 59 Q 32 50 35 39 L 30 30 L 40 33 L 43 25 Q 53 23 63 31 L 73 39 L 82 45 L 80 54 L 71 58 L 59 56 L 56 68 L 68 85 Z", "#9b6a57"),
            path("M 39 32 Q 35 22 28 17 Q 42 18 48 28 M 51 28 Q 52 18 59 13 Q 57 24 62 32", "#d9aa74"),
            path("M 45 37 L 50 31 L 56 36 L 52 42 Z M 40 49 L 45 44 L 50 48 L 46 53 Z M 39 59 L 44 55 L 48 59 L 43 64 Z", "#c18b6d", INK, 1.4),
            path("M 56 44 Q 63 39 69 43 L 65 49 L 58 48 Z", "#f3c077"),
            path("M 63 43 L 62 48", "none", "#33292b", 2),
            path("M 68 54 L 73 59 L 75 54 M 75 52 L 79 56", "#ead2ad", INK, 1.4),
            circ(77, 48, 1.4, "#48332f", "none", 0),
            path("M 34 73 Q 48 66 59 69 L 65 85 H 30 Z", "#5a4540"),
            path("M 35 77 Q 47 72 60 75", "none", "#ddb27f", 2),
            circ(42, 75, 1.3, GOLD, "none", 0), circ(54, 74, 1.3, GOLD, "none", 0)
        ]
    raise ValueError(f"Unknown mount icon: {kind}")


def tree(kind):
    if kind in ("pine", "fir", "spruce", "snow_pine"):
        foliage = {"pine":"#497b54", "fir":"#3c7165", "spruce":"#416857", "snow_pine":"#709292"}[kind]
        result = [path("M 43 88 L 45 68 H 55 L 57 88 Z", "#896348"),
                  path("M 50 11 L 67 37 L 62 36 L 75 57 L 67 56 L 81 76 L 19 76 L 33 56 L 25 57 L 38 36 L 33 37 Z", foliage),
                  path("M 50 15 L 50 74 L 27 74 L 39 55 L 33 56 L 44 37 L 39 37 Z", "#78a878", "none", 0),
                  path("M 32 67 L 39 64 M 60 47 L 66 53 M 37 45 L 43 42", "none", "#bfdaa4", 2)]
        if kind == "snow_pine":
            result += [path("M 39 37 L 50 18 L 61 37 L 55 34 L 50 37 L 45 33 Z M 30 57 L 37 48 L 50 53 L 62 48 L 70 57 L 61 54 L 50 58 L 39 54 Z", "#e6f5ef", "none", 0)]
        return result
    if kind in ("dead", "snag"):
        return [path("M 40 88 L 43 58 L 31 46 L 24 28 L 32 34 L 37 43 L 44 46 L 43 23 L 37 14 L 47 20 L 50 40 L 59 29 L 61 17 L 67 14 L 65 31 L 55 49 L 57 88 Z", "#7c6b5c"),
                path("M 49 29 L 49 80 M 45 58 L 38 50", "none", "#c4ab86", 2)]
    is_birch = kind == "birch"
    trunk = "#d2cab1" if is_birch else "#856046"
    crown = {"broadleaf":"#6ea65b", "oak":"#78a15c", "birch":"#b5bf71", "alder":"#6f9a73"}.get(kind, "#77a45f")
    result = [path("M 40 88 L 44 59 L 34 49 L 39 45 L 48 53 L 50 34 L 55 34 L 56 53 L 65 44 L 69 49 L 57 61 L 60 88 Z", trunk),
              circ(33, 42, 16, crown), circ(63, 42, 17, crown), circ(49, 31, 19, crown),
              path("M 20 41 Q 20 32 29 29 M 39 27 Q 44 19 53 20 M 59 31 Q 68 29 73 37", "none", "#d8e7a3", 2.6, .8)]
    if is_birch:
        result += [path("M 45 66 L 51 68 M 53 75 L 58 77 M 45 83 L 49 84", "none", "#645d55", 2.3)]
    return result


def house(kind="cottage", roof="#a96b4d", wall="#d9bc83"):
    wide = kind in ("hall", "lodge", "stable", "farmhouse", "sawmill", "den")
    if wide:
        result = [path("M 13 46 L 50 23 L 87 46 L 84 80 L 16 80 Z", wall),
                  path("M 10 47 L 50 18 L 90 47 L 85 51 L 50 31 L 15 51 Z", roof),
                  path("M 20 53 V 78 M 80 53 V 78 M 20 57 H 80 M 50 36 V 78", "none", "#79533f", 3),
                  rect(40, 56, 20, 24, "#5c423a"),
                  path("M 43 59 V 77 M 50 58 V 77 M 57 59 V 77", "none", "#b88657", 1.7)]
        if kind == "stable":
            result += [path("M 40 65 H 60 M 41 60 L 59 76 M 59 60 L 41 76", "none", "#caa26d", 2),
                       path("M 23 61 H 31 M 69 61 H 77", "none", "#f6d785", 3)]
        elif kind == "sawmill":
            result += [circ(70, 66, 10, "#d2b079"), circ(70, 66, 3, "#55423e"),
                       path("M 70 56 V 76 M 60 66 H 80 M 63 59 L 77 73 M 77 59 L 63 73", "none", "#664a39", 2)]
        elif kind == "den":
            result += [path("M 29 44 L 40 35 L 50 44 L 60 35 L 71 44", "none", GOLD, 2.5)]
        else:
            result += [rect(24, 59, 9, 9, "#f1d17c", width=1.5), rect(67, 59, 9, 9, "#f1d17c", width=1.5)]
        return result
    result = [path("M 20 48 L 50 25 L 80 48 L 77 82 L 23 82 Z", wall),
              path("M 16 48 L 50 17 L 84 48 L 78 52 L 50 30 L 22 52 Z", roof),
              path("M 27 53 V 81 M 73 53 V 81 M 27 59 H 73 M 50 34 V 54", "none", "#805b42", 2.6),
              rect(43, 61, 15, 21, "#604439", radius=4),
              rect(29, 58, 8, 10, "#ffe09a", width=1.5), rect(63, 58, 8, 10, "#ffe09a", width=1.5),
              path("M 59 22 L 59 16 L 70 16 L 70 31", roof)]
    if kind == "forge":
        result += [path("M 29 70 L 33 65 H 45 L 42 70 L 39 72 V 75 H 46 V 78 H 27 V 75 H 34 V 72 Z", "#b5c1bb"),
                   path("M 66 13 Q 61 8 68 5", "none", "#e1d1bb", 3)] + spark(75, 64, 5, "#fbc971")
    elif kind == "inn":
        result += [path("M 72 53 V 70 M 72 55 H 84 V 67 H 72", "none", "#e4bc79", 2.3),
                   path("M 76 58 H 81 V 63 H 76 Z", "#f8d482", "none", 0)]
    return result


def tower(kind="watch", stone="#aeb7a8", roof="#7d5050"):
    if kind == "bunker":
        return [path("M 19 76 L 24 46 L 34 33 H 66 L 76 46 L 81 76 Z", stone),
                path("M 21 48 L 79 48 L 74 35 L 26 35 Z", roof),
                rect(40, 55, 20, 8, "#333640", width=2),
                path("M 22 69 H 78 M 31 48 V 68 M 69 48 V 68", "none", "#737d78", 2)]
    result = [path("M 29 81 L 32 33 L 68 33 L 71 81 Z", stone),
              path("M 29 42 H 71 M 30 56 H 70 M 29 70 H 71", "none", "#727d78", 2),
              rect(43, 60, 14, 21, "#443b39", radius=6),
              rect(43, 42, 14, 8, "#453f43", radius=3),
              path("M 26 34 L 50 15 L 74 34 Z", roof),
              path("M 28 35 H 72", "none", "#d9c3a4", 2.5)]
    if kind == "burned":
        result = [path("M 28 81 L 32 36 L 39 39 L 44 30 L 51 36 L 59 27 L 66 34 L 71 81 Z", "#746d65"),
                  path("M 28 52 H 70 M 29 67 H 71", "none", "#4b4645", 2),
                  rect(42, 62, 15, 19, "#2e3034", radius=5)]
        result += [group(flame(), "translate(29 3) scale(.45)")]
    return result


def castle(kind="castle"):
    if kind == "ruins":
        return [path("M 14 81 V 45 L 21 49 L 26 38 L 34 44 L 39 36 L 43 48 L 57 48 L 60 41 L 70 45 L 76 33 L 84 40 V 81 Z", "#939d95"),
                path("M 37 81 V 68 Q 50 48 63 68 V 81 Z", "#38373d"),
                path("M 18 59 H 36 M 65 60 H 82 M 19 72 H 37 M 63 72 H 82", "none", "#d4d7c7", 2)]
    return [path("M 14 82 V 37 H 22 V 30 H 29 V 37 H 37 V 47 H 63 V 37 H 71 V 30 H 78 V 37 H 86 V 82 Z", "#a8b1a4"),
            path("M 14 47 H 37 M 63 47 H 86 M 15 61 H 37 M 63 61 H 85 M 15 75 H 37 M 63 75 H 85", "none", "#737f7b", 2),
            path("M 36 82 V 64 Q 50 46 64 64 V 82 Z", "#53483e"),
            path("M 40 67 H 60 M 50 58 V 81", "none", "#d3ae76", 2),
            path("M 44 31 V 16 L 59 20 L 44 25", "#d48b62"),
            path("M 44 16 V 45", "none", "#e7d3a3", 2)]


def arch(kind="arch", stone="#aaa99a"):
    if kind == "mine":
        return [path("M 13 81 L 22 43 L 35 25 L 63 26 L 78 42 L 87 81 Z", "#8a8d83"),
                path("M 31 81 V 57 Q 50 33 69 57 V 81 Z", "#302f35"),
                path("M 29 81 V 54 L 50 39 L 71 54 V 81 M 29 54 H 71", "none", "#b58355", 5),
                path("M 45 82 L 41 66 M 57 82 L 59 66", "none", "#bdaf96", 2)]
    if kind == "cave":
        return [path("M 11 81 L 19 53 L 30 37 L 35 23 L 56 16 L 72 29 L 82 48 L 89 81 Z", stone),
                path("M 29 81 Q 27 50 43 45 L 58 42 Q 74 51 72 81 Z", "#30323b"),
                path("M 19 67 L 29 45 L 39 37 M 63 28 L 76 45", "none", "#dedbcb", 2)]
    result = [path("M 16 81 V 47 Q 18 20 50 20 Q 82 20 84 47 V 81 H 67 V 51 Q 67 38 50 38 Q 33 38 33 51 V 81 Z", stone),
              path("M 18 50 H 33 M 67 50 H 82 M 18 65 H 33 M 67 65 H 82 M 50 21 V 38 M 29 27 L 38 40 M 71 27 L 62 40", "none", "#747d79", 2)]
    if kind == "gate":
        result += [path("M 34 79 V 51 Q 50 38 66 51 V 79 Z", "#755440"),
                   path("M 42 49 V 79 M 50 45 V 79 M 58 49 V 79 M 35 59 H 65 M 35 72 H 65", "none", "#d2ae76", 2)]
    elif kind == "memorial":
        result += [path("M 49 22 V 35 M 44 27 H 55", "none", PALE, 3)]
    return result


def bridge():
    return [path("M 9 75 Q 19 48 50 48 Q 81 48 91 75 L 81 75 Q 71 59 50 59 Q 29 59 19 75 Z", "#b3b5a5"),
            path("M 12 69 Q 50 48 88 69 L 86 60 Q 50 41 14 60 Z", "#d7c49a"),
            path("M 15 58 V 49 M 29 52 V 43 M 50 49 V 40 M 71 52 V 43 M 85 58 V 49 M 15 50 Q 50 31 85 50", "none", "#805d48", 3),
            path("M 18 79 Q 34 74 50 79 Q 67 84 83 79", "none", "#83c8d3", 3)]


def tent():
    return [path("M 15 80 L 49 21 L 84 80 Z", "#caa477"),
            path("M 49 21 L 51 80 H 84 Z", "#9f7455", "none", 0),
            path("M 39 80 L 50 53 L 62 80 Z", "#483c3b"),
            path("M 49 21 L 52 80 M 15 80 H 84", "none", "#edd0a0", 2.5),
            path("M 49 21 L 53 13", "none", "#8a6248", 3)]


def crane():
    return [path("M 27 81 L 34 28 L 42 28 L 48 81 M 22 81 H 53 M 28 67 H 47 M 30 49 H 45", "none", "#a77b55", 5),
            path("M 24 29 L 79 20 L 82 28 L 29 37 Z", "#bb9265"),
            path("M 74 27 V 61 Q 74 67 68 67", "none", "#ecd3a6", 2.5),
            path("M 64 65 Q 64 73 71 73 Q 77 72 76 66", "none", "#a9b1ad", 3)]


def windmill():
    return [path("M 28 82 L 41 35 M 72 82 L 59 35 M 34 65 H 66 M 39 48 H 61 M 32 78 H 68", "none", "#bd946b", 5),
            path("M 35 65 L 61 48 M 65 65 L 39 48", "none", "#e1c499", 2),
            circ(50, 32, 20, "#8a8072", "#e2d4ad", 3),
            path("M 50 12 V 52 M 30 32 H 70 M 36 18 L 64 46 M 64 18 L 36 46", "none", "#e7ddc7", 3),
            circ(50, 32, 4, GOLD)]


def silo():
    return [path("M 29 82 V 35 Q 50 28 71 35 V 82 Q 50 90 29 82 Z", "#d4b98a"),
            path("M 25 35 L 50 17 L 75 35 Z", "#a75d4d"),
            path("M 30 53 Q 50 59 70 53 M 30 71 Q 50 77 70 71 M 39 34 V 83 M 60 34 V 83", "none", "#9e7758", 2),
            rect(45, 62, 10, 21, "#58463d", radius=3)]


def structure(kind):
    if kind.startswith("house"):
        return house(kind.split(":", 1)[1] if ":" in kind else "cottage")
    if kind in ("tower", "burned", "bunker"):
        return tower("watch" if kind == "tower" else kind)
    if kind in ("castle", "ruins"):
        return castle(kind)
    if kind in ("arch", "gate", "memorial", "mine", "cave"):
        return arch(kind)
    if kind in ("bridge", "tent", "crane", "windmill", "silo"):
        return {"bridge":bridge, "tent":tent, "crane":crane, "windmill":windmill, "silo":silo}[kind]()
    if kind == "shrine":
        return [path("M 24 81 V 48 L 50 26 L 76 48 V 81 Z", "#c6c2aa"),
                path("M 18 50 L 50 19 L 82 50 L 76 53 L 50 34 L 24 53 Z", "#7d7a85"),
                path("M 43 81 V 62 Q 50 52 57 62 V 81 Z", "#57555e"),
                path("M 50 41 V 57 M 43 49 H 57", "none", GOLD, 3),
                path("M 50 19 V 10 M 44 14 H 56", "none", PALE, 2.5)]
    if kind == "crypt":
        return [path("M 12 82 Q 12 53 30 38 L 37 28 H 64 L 72 38 Q 88 53 88 82 Z", "#758779"),
                path("M 29 81 V 59 L 50 41 L 71 59 V 81 Z", "#b1ada0"),
                path("M 37 81 V 62 Q 50 48 63 62 V 81 Z", "#303137"),
                path("M 50 44 V 53 M 44 48 H 56", "none", "#d6cfba", 2.5)]
    if kind == "mausoleum":
        return [path("M 21 80 V 43 L 50 26 L 79 43 V 80 Z", "#a4aaa0"),
                path("M 16 44 L 50 21 L 84 44 L 79 49 L 50 32 L 21 49 Z", "#69767a"),
                path("M 41 80 V 56 H 59 V 80 Z", "#49433f"),
                path("M 50 57 V 78 M 25 54 H 36 M 64 54 H 75 M 26 66 H 36 M 64 66 H 74", "none", "#d4d0bc", 2),
                path("M 50 12 V 26 M 44 17 H 56", "none", "#dedac8", 3),
                path("M 69 70 Q 67 64 71 61 Q 71 66 75 68 Q 75 72 71 73 Z", "#f0aa61")]
    if kind == "grave_wall":
        return [path("M 13 79 V 48 L 25 45 L 30 38 L 40 44 L 43 79 Z", "#a0a79d"),
                path("M 58 79 V 59 L 68 55 L 72 58 L 86 54 V 79 Z", "#89948e"),
                path("M 14 57 H 42 M 14 69 H 42 M 24 47 V 57 M 34 57 V 69 M 23 69 V 78 M 59 68 H 85 M 71 58 V 68 M 76 68 V 78", "none", "#636e69", 2),
                path("M 43 79 L 49 75 L 56 79 M 46 84 L 52 81 L 58 84", "none", "#c2c2ae", 2)]
    if kind == "burial_plots":
        return [path("M 15 80 L 38 68 L 58 76 L 35 87 Z", "#6d7870"),
                path("M 40 74 L 63 62 L 85 70 L 62 82 Z", "#8f9990"),
                path("M 21 71 V 48 Q 21 38 31 38 Q 41 38 41 48 V 69 Z", "#a8aea2"),
                path("M 31 46 V 60 M 26 51 H 36", "none", "#e2deca", 2),
                path("M 58 63 V 34 H 67 V 43 H 75 V 51 H 67 V 61 Z", "#c0c0af"),
                path("M 54 73 L 62 69 M 61 76 L 69 72 M 68 79 L 76 75", "none", "#d1ceba", 1.8)]
    if kind == "campfire":
        return [ellipse(50, 76, 31, 8, "#7e837b"),
                path("M 27 80 L 70 65 M 30 64 L 73 80", "none", "#a47854", 7)] + [group(flame(), "translate(16 0) scale(.7 .9)")]
    if kind == "wall":
        return [path("M 14 77 V 44 L 27 42 L 31 35 L 45 40 L 51 33 L 64 38 L 71 31 L 86 42 V 77 Z", "#a6aaa0"),
                path("M 15 53 H 85 M 15 64 H 85 M 31 43 V 53 M 60 39 V 53 M 43 53 V 64 M 70 53 V 64 M 29 64 V 77 M 58 64 V 77", "none", "#747b78", 2)]
    if kind == "spire":
        return [path("M 30 83 L 35 34 L 50 13 L 65 34 L 70 83 Z", "#8e9892"),
                path("M 35 34 H 65 M 33 49 H 67 M 32 65 H 68 M 50 14 V 34", "none", "#c2c8bb", 2),
                path("M 43 83 V 65 Q 50 57 57 65 V 83 Z", "#34383d")]
    if kind == "ramp":
        return [path("M 15 78 V 29 L 32 22 L 32 47 L 68 47 V 22 L 85 29 V 78 Z", "#9da69d"),
                path("M 32 77 L 39 47 H 61 L 68 77 Z", "#484b4c"),
                path("M 32 77 H 68 M 35 70 H 65 M 37 63 H 63 M 39 56 H 61 M 40 49 H 60", "none", "#d6cfb6", 3),
                path("M 17 39 H 32 M 68 39 H 83 M 17 57 H 32 M 68 57 H 83", "none", "#74817c", 2)]
    if kind == "overlook":
        return [path("M 13 74 L 27 47 L 41 61 L 59 31 L 86 74 Z", "#879c9b"),
                path("M 12 75 Q 50 64 88 75 V 83 H 12 Z", "#8bc2c3"),
                path("M 21 69 H 79 V 79 H 21 Z", "#b7bbae"),
                path("M 26 69 V 53 M 74 69 V 53 M 22 56 H 78 M 38 56 V 68 M 50 56 V 68 M 62 56 V 68", "none", "#e6d5b0", 3)]
    if kind == "branch":
        return arch("arch") + [path("M 50 76 V 58 M 50 63 L 39 53 M 50 63 L 61 53", "none", "#e7d6ad", 3)]
    if kind == "joint":
        return arch("arch") + [path("M 50 19 L 57 28 L 50 37 L 43 28 Z", "#e4c997")]
    if kind == "speed_room":
        return arch("arch") + [path("M 53 46 L 41 62 H 48 L 45 75 L 60 56 H 53 Z", "#f8e2a8")]
    raise ValueError(kind)


def object_art(kind):
    if kind in ("horse", "bat", "spider"):
        return animal(kind)
    if kind in ("pumpkin", "jack", "jack_fangs", "jack_scowl"):
        result = [ellipse(50, 59, 30, 23, "#d98b43"), ellipse(50, 59, 17, 23, "#e9a357"),
                  path("M 47 36 L 50 24 L 57 25 L 54 38", "#648153")]
        faces = {
            "jack": "M 31 55 L 40 50 L 39 59 Z M 69 55 L 60 50 L 61 59 Z M 34 67 L 43 70 L 50 66 L 57 70 L 66 67 L 63 73 H 37 Z",
            "jack_fangs": "M 31 55 L 40 50 L 39 59 Z M 69 55 L 60 50 L 61 59 Z M 34 66 Q 50 74 66 66 L 62 75 H 38 Z M 40 67 L 43 73 L 46 68 M 54 68 L 57 73 L 60 67",
            "jack_scowl": "M 30 50 L 41 54 L 39 60 Z M 70 50 L 59 54 L 61 60 Z M 34 73 Q 50 63 66 73 L 61 74 Q 50 69 39 74 Z",
        }
        if kind != "pumpkin":
            result.append(path(faces[kind], "#6a4737", "none", 0))
        else:
            result.append(path("M 31 51 Q 27 59 31 68 M 69 51 Q 73 59 69 68", "none", "#f7c883", 2, .8))
        return result
    if kind in ("grave", "grave_cross"):
        if kind == "grave_cross":
            return [path("M 42 15 H 58 V 31 H 72 V 45 H 58 V 80 H 42 V 45 H 28 V 31 H 42 Z", "#a4aca5"),
                    path("M 47 19 H 53 V 36 H 67 M 47 36 H 33 M 50 46 V 73", "none", "#e1dec8", 2.5)]
        return [path("M 25 81 V 39 Q 25 20 50 20 Q 75 20 75 39 V 81 Z", "#a4aca5"),
                path("M 50 33 V 61 M 39 43 H 61 M 35 70 H 65", "none", "#e1dec8", 3)]
    if kind == "flag":
        return [path("M 32 84 V 15", "none", "#e9cea1", 4),
                path("M 34 20 Q 54 14 76 22 L 71 42 Q 53 35 34 42 Z", "#bb6259"),
                path("M 45 26 L 53 23 L 61 28 L 58 36 L 50 39 L 45 34 Z", GOLD),
                circ(32, 14, 4, GOLD)]
    if kind == "barrel":
        return [path("M 30 22 Q 50 15 70 22 Q 78 48 70 78 Q 50 85 30 78 Q 22 50 30 22 Z", "#a67550"),
                ellipse(50, 22, 20, 7, "#d2a477"),
                path("M 27 39 Q 50 45 73 39 M 27 64 Q 50 70 73 64", "none", "#565d5c", 5),
                path("M 42 26 Q 36 49 42 76 M 58 26 Q 64 49 58 76", "none", "#e2b889", 2)]
    if kind == "crate":
        return [path("M 19 32 L 58 21 L 82 33 L 44 45 Z", "#d2a16c"),
                path("M 19 32 L 44 45 V 81 L 19 67 Z", "#9b6e4e"),
                path("M 44 45 L 82 33 V 68 L 44 81 Z", "#b9845a"),
                path("M 24 39 L 39 72 M 39 48 L 24 65 M 50 49 L 76 65 M 76 39 L 50 75", "none", "#e3bd8b", 3)]
    if kind in ("cart", "sled"):
        result = [path("M 20 37 H 76 L 68 62 H 28 Z", "#ad7952"),
                  path("M 24 44 H 72 M 31 38 L 35 61 M 64 38 L 60 61", "none", "#e4bc84", 2)]
        if kind == "cart":
            result += [circ(34, 68, 10, "#6f5546"), circ(67, 68, 10, "#6f5546"),
                       circ(34, 68, 3, GOLD), circ(67, 68, 3, GOLD),
                       path("M 32 36 L 39 26 L 51 30 L 59 21 L 69 36", "#919a91")]
        else:
            result += [path("M 24 67 Q 46 73 80 66 M 20 70 Q 44 80 83 70", "none", "#d4bc96", 3)]
        return result
    if kind == "rock":
        return [path("M 14 76 L 19 49 L 34 30 L 55 24 L 77 34 L 88 62 L 80 79 Z", "#959f99"),
                path("M 19 49 L 38 52 L 55 25 M 38 52 L 33 76 M 38 52 L 70 58 L 77 35", "none", "#cbd0ba", 2.5)]
    if kind == "log":
        return [path("M 18 51 L 61 34 L 78 42 L 36 60 Z", "#a77650"),
                path("M 18 51 V 66 L 36 76 L 36 60 Z", "#c39764"),
                path("M 36 60 L 78 42 V 59 L 36 76 Z", "#795840"),
                ellipse(27, 62, 7, 9, "#e0ba7f"), ellipse(27, 62, 3, 4, "none", "#a77b57", 1.5),
                path("M 42 61 L 72 50 M 44 68 L 74 57", "none", "#c49662", 2)]
    if kind == "fence":
        return [path("M 22 26 V 82 M 49 19 V 82 M 76 26 V 82", "none", "#7b5947", 8),
                path("M 17 38 H 83 M 17 65 H 83", "none", "#c39b6c", 7)]
    if kind == "lantern":
        return [path("M 41 23 Q 41 11 50 11 Q 59 11 59 23 M 32 33 L 38 24 H 62 L 68 33 L 64 72 H 36 Z", "#876b58"),
                path("M 39 37 H 61 L 58 66 H 42 Z", "#ffe499"),
                path("M 50 38 V 66 M 40 52 H 60", "none", "#9a7558", 2)]
    if kind == "dummy":
        return [path("M 50 83 V 47 M 28 48 H 72 M 38 83 H 62", "none", "#a47b53", 7),
                circ(50, 31, 13, "#d8bd80"),
                path("M 44 28 L 48 31 M 56 28 L 52 31 M 45 36 Q 50 39 55 36", "none", "#785b48", 2.5)]
    if kind == "hay":
        return [ellipse(50, 67, 32, 13, "#c49b5b"),
                path("M 20 67 Q 21 39 50 18 Q 79 39 80 67 Q 50 77 20 67 Z", "#dfc17d"),
                path("M 37 40 L 29 60 M 47 29 L 42 61 M 57 32 L 61 62 M 67 43 L 71 60", "none", "#f4dfaa", 2)]
    if kind == "bucket":
        return [path("M 30 37 Q 30 14 50 14 Q 70 14 70 37", "none", "#d5d6c8", 4),
                path("M 25 38 H 75 L 69 79 Q 50 86 31 79 Z", "#b0b8ae"),
                path("M 27 50 H 73 M 30 70 H 70", "none", "#788984", 3),
                ellipse(50, 38, 25, 7, "#d7ded1")]
    if kind == "trough":
        return [path("M 16 41 H 84 L 74 68 H 26 Z", "#b3835a"),
                path("M 17 41 Q 50 31 83 41 Q 50 50 17 41 Z", "#8cc1be"),
                path("M 29 68 L 25 80 M 70 68 L 74 80", "none", "#9f7652", 5)]
    if kind == "catapult":
        return [path("M 24 69 H 79 M 31 68 L 43 41 L 59 68 M 43 41 L 60 25", "none", "#b6875b", 6),
                path("M 56 24 L 69 19 L 74 30 L 62 34 Z", "#8b6750"),
                circ(29, 72, 10, "#6f5546"), circ(72, 72, 10, "#6f5546"),
                circ(29, 72, 3, GOLD), circ(72, 72, 3, GOLD), circ(67, 18, 7, "#aaa99c")]
    raise ValueError(kind)


def structure_detail(subject):
    """Small identity marks tied to the feature represented, not random noise."""
    details = {
        "core:castle_cellar": [path("M 35 77 H 65 M 39 72 H 61 M 43 67 H 57", "none", "#e1d4ae", 2.8)],
        "core:wayhouse": [path("M 19 24 V 42 M 18 25 H 32 V 36 H 18", "none", "#f6d58b", 2.5)],
        "core:caravan_lodge": [circ(72, 76, 7, "#b58a60"), circ(72, 76, 2, "#4d443b")],
        "core:river_forge": [path("M 12 85 Q 25 79 39 85 Q 53 91 68 85 Q 78 81 88 85", "none", "#9cd9de", 3)],
        "valley:gatehouse": [path("M 18 30 V 21 H 25 V 27 H 32 V 21 H 39 V 29 M 61 29 V 21 H 68 V 27 H 75 V 21 H 82 V 30", "none", "#f1efda", 4)],
        "valley:frostbrook_culvert": [path("M 27 74 Q 35 64 42 74 M 58 74 Q 65 64 73 74", "none", "#5d726f", 3)],
        "valley:frostglass_grotto": [path("M 66 77 L 70 57 L 78 68 L 80 80 Z M 20 81 L 23 69 L 29 62 L 31 81 Z", "#a8e0ef")],
        "valley:northwatch_watergate": [path("M 18 84 Q 32 80 45 84 Q 59 88 82 83", "none", "#9bdde0", 3)],
        "coppermere:pit_hoist": [path("M 61 75 L 65 68 L 75 68 L 81 75 L 77 82 H 65 Z", "#9aa29b")],
        "gulch:moon_hall": [path("M 52 20 Q 43 23 45 30 Q 49 35 56 30 Q 49 29 52 20 Z", "#e3eff1", "none", 0)],
        "gulch:ember_hall": [path("M 49 18 V 8 L 63 12 L 49 16", "#f1a56d")],
        "gulch:gate": [path("M 34 53 L 66 75 M 66 53 L 34 75", "none", "#e0bb80", 3)],
        "gulch:sawmill": [path("M 63 59 L 60 54 M 70 56 L 70 51 M 77 59 L 80 54 M 80 66 L 85 66 M 60 66 L 55 66 M 63 73 L 60 78 M 77 73 L 80 78", "none", "#e7d2a6", 2.5)],
        "gulch:moon_portal": [path("M 48 22 Q 43 27 48 32 Q 42 31 42 27 Q 42 22 48 22 Z", "#e1f4f3", "none", 0)],
        "gulch:ember_portal": [path("M 50 21 L 54 28 L 50 33 L 46 28 Z", "#ffc787", "none", 0)],
        "core:tree": [path("M 44 83 L 46 73 M 55 73 L 57 83", "none", "#cfae7b", 2)],
    }
    return details.get(subject, [])


def object_detail(subject):
    if subject == "core:immune_target":
        return [path("M 38 30 Q 38 18 50 18 Q 62 18 62 30 L 58 34 H 42 Z", "#aebec0"),
                path("M 43 28 H 57", "none", "#40525a", 3)]
    if subject == "core:heal_target":
        return [group(cross(color="#fff0c3"), "translate(36 43) scale(.3)")]
    return []


def ability(kind):
    if kind == "shield_bash":
        return [group(burst("#f1aa61"), "translate(32 -4) scale(.55)")] + [group(shield(), "translate(-5 8) scale(.82)")]
    if kind == "intervene":
        return [group(shield("#73a9b7"), "translate(13 5) scale(.82)") ,
                path("M 12 59 H 35 L 30 51 M 35 59 L 30 67", "none", "#ffe9a6", 4)]
    if kind == "rallying_cry":
        return [path("M 17 42 L 52 31 L 76 20 L 75 70 L 52 58 L 17 53 Z", "#c79b59"),
                path("M 23 44 V 53 M 48 34 V 58 M 59 29 V 63", "none", "#f5d899", 3),
                path("M 27 55 L 32 69 Q 36 76 43 72 L 48 68 L 43 61", "none", "#e8c783", 5),
                path("M 81 31 Q 90 45 81 60", "none", "#fff0bd", 3)]
    if kind == "concussive_shot":
        return [circ(64, 37, 23, "none", "#efbf75", 4), circ(64, 37, 15, "none", "#fff1b1", 2)] + arrow()
    if kind == "disengage":
        return [group(boot(), "translate(14 5) scale(.8)") ,
                path("M 45 25 H 18 L 26 17 M 18 25 L 26 33", "none", "#bce8b8", 4),
                path("M 14 43 H 26 M 10 51 H 23", "none", "#c2e5d3", 3)]
    if kind == "camouflage":
        return [group(eye(), "translate(7 15) scale(.85)") , group(leaf(), "translate(-4 -4) scale(.52)")]
    if kind == "wound_poison":
        return blade("#d1e1cf") + [path("M 69 52 Q 61 63 61 68 Q 61 76 69 76 Q 77 76 77 68 Q 77 63 69 52 Z", "#90df79"),
                                     path("M 66 67 Q 66 63 69 61", "none", "#e7ffcb", 2)]
    if kind == "shadowstep":
        return [path("M 13 76 Q 28 58 42 62 M 14 64 Q 25 53 35 54 M 20 50 L 30 46", "none", "#b699e0", 4)] + [group(boot(), "translate(23 4) scale(.74)")] + spark(26, 34, 6, "#e1c9fb")
    if kind == "sap":
        return [path("M 27 74 L 49 42", "none", "#a06c50", 11),
                path("M 43 38 L 52 24 Q 57 18 65 23 L 73 28 Q 79 32 74 39 L 65 52 Q 60 57 54 53 L 45 47 Q 40 44 43 38 Z", "#aab1ae"),
                path("M 52 30 L 68 39", "none", "#f0e5cc", 2)] + spark(24, 28, 7, "#f5dc8d") + spark(78, 59, 6, "#f5dc8d")
    if kind == "consecration":
        return rays("#ffe6a1") + ring() + cross(50, 39, .7, "#ffe9a6")
    if kind == "blessing_of_sacrifice":
        return [group(shield("#a76f68"), "translate(6 -3) scale(.9)") , group(heart("#ffd39a"), "translate(21 22) scale(.56)")]
    if kind == "word_of_glory":
        return book() + spark(74, 18, 7, "#ffedab")
    if kind == "renew":
        return [group(leaf(), "translate(-2 2) scale(.86)") , group(cross(color="#fff7d2"), "translate(42 36) scale(.55)")] + spark(72, 23, 6, WHITE)
    if kind == "prayer_of_mending":
        return [group(heart("#e5a7a3"), "translate(-2 15) scale(.65)") ,
                group(heart("#f2cc9b"), "translate(38 4) scale(.55)") ,
                path("M 38 72 Q 57 88 76 68 M 75 65 L 76 70 L 70 71", "none", "#f9e9bc", 3)]
    if kind == "purify":
        return [path("M 50 17 Q 23 48 25 61 Q 27 80 50 82 Q 73 80 75 61 Q 77 48 50 17 Z", "#a8dbd7"),
                path("M 35 60 Q 35 51 40 43", "none", "#faffdf", 3)] + spark(52, 55, 12, "#fff9d5")
    if kind == "frost_nova":
        return snowflake() + spark(20, 22, 5, "#d7fbff") + spark(80, 76, 5, "#d7fbff")
    if kind == "blink":
        return [ellipse(50, 50, 29, 35, "#58568a", "#b6dbfa", 4),
                path("M 39 75 L 44 55 L 33 55 L 57 22 L 54 44 L 68 44 Z", "#eefbff"),
                path("M 19 45 H 10 M 21 57 H 12", "none", "#a9dcfa", 3)]
    if kind == "detonate_rune":
        return [group(rune(), "translate(4 9) scale(.9)") , group(burst("#f7b97d"), "translate(40 -2) scale(.45)")]
    if kind in ("sword_swing", "dual_blades"):
        result = blade()
        if kind == "dual_blades":
            result += [group(blade("#a7ccd3"), "translate(100 0) scale(-1 1)")]
        else:
            result += [path("M 15 36 Q 34 13 57 16 M 20 69 Q 13 59 14 48", "none", "#f1e7c5", 3)]
        return result
    if kind in ("bow_shot", "bow_aim"):
        return bow() + (spark(76, 22, 7, WHITE) if kind == "bow_shot" else [circ(67, 31, 12, "none", "#d9edc0", 2), path("M 67 14 V 20 M 67 42 V 48 M 50 31 H 56 M 78 31 H 84", "none", "#d9edc0", 2)])
    if kind == "hammer_swing":
        return hammer() + [path("M 14 33 Q 28 13 47 13 M 16 44 L 12 51", "none", "#f7dc9d", 3)]
    if kind == "judgment":
        return rays("#ffd68b") + [group(hammer(), "translate(15 13) scale(.7)")] + spark(71, 25, 8, WHITE)
    if kind == "radiance":
        return rays("#ffe0a2") + cross(color="#fff0c1") + spark(74, 26, 7, WHITE)
    if kind == "ward":
        return [circ(50, 50, 34, "#7ca5aa", "#e4f5e4", 3),
                group(shield("#a5cfc3"), "translate(16 13) scale(.68)")]
    if kind == "arcane_bolt":
        return bolt()
    if kind == "proximity_rune":
        return rune() + spark(72, 24, 6, "#eef9ff")
    if kind == "sneak":
        return [group(hood("infiltrator"), "translate(10 5) scale(.8)") ,
                path("M 15 64 Q 23 58 31 61 M 12 72 Q 22 66 30 69", "none", "#cbb5e1", 3)]
    if kind == "vanish":
        return [group(hood("infiltrator"), "translate(20 8) scale(.7)") ,
                path("M 17 36 Q 28 31 38 34 M 11 47 Q 25 41 35 44 M 15 60 Q 24 56 34 58 M 20 72 Q 30 67 39 69", "none", "#dbc9ef", 4)]
    if kind == "aegis":
        return [circ(50, 50, 36, "none", "#f7e7b6", 4),
                group(shield("#dbc086"), "translate(11 10) scale(.78)")]
    if kind == "shield":
        return shield()
    if kind == "siege_shot":
        return [group(object_art("catapult"), "translate(-4 19) scale(.8)") ,
                circ(71, 25, 9, "#b9b7a5"), path("M 53 31 L 60 28 M 54 38 L 60 35", "none", "#ffe6ac", 3)]
    if kind == "jump":
        return [group(boot(), "translate(16 -3) scale(.8)") ,
                path("M 21 70 V 48 L 14 56 M 21 48 L 28 56 M 13 80 H 30", "none", "#ffe8a9", 3)]
    if kind == "sprint":
        return [group(boot(), "translate(15 5) scale(.8)") ,
                path("M 11 35 H 34 M 8 46 H 30 M 13 57 H 28", "none", "#f4dea9", 3)]
    raise ValueError(kind)


PALETTES = {
    "steel": ["#1a2934", "#567b8a", "#c6ded5"],
    "forest": ["#172d2b", "#487a59", "#c4e29c"],
    "shadow": ["#241f38", "#675582", "#d6b5e6"],
    "holy": ["#49332e", "#ae814d", "#ffe6a2"],
    "arcane": ["#282343", "#665899", "#c5e3ff"],
    "frost": ["#1d3448", "#56899f", "#d7f6ff"],
    "earth": ["#302b2b", "#80664c", "#e1c28c"],
    "fire": ["#40262b", "#a05940", "#ffcb7d"],
    "moor": ["#252936", "#5e6b65", "#bed1b1"],
}


def build():
    icons = []

    def add(category, subject, name, palette, layers, also=()):
        icons.append({"id": category + "/" + subject, "category": category,
                      "subject": subject, "also_represents": list(also),
                      "name": name, "palette": PALETTES[palette], "layers": layers})

    for subject, label, palette, layers in [
        ("core:swordsman", "Swordsman", "steel", knight()),
        ("core:archer", "Archer", "forest", hood("archer")),
        ("core:infiltrator", "Infiltrator", "shadow", hood("infiltrator")),
        ("core:oathkeeper", "Oathkeeper", "holy", knight(True)),
        ("core:cleric", "Cleric", "holy", hood("cleric")),
        ("core:arcanist", "Arcanist", "arcane", hood("arcanist")),
    ]:
        add("class", subject, label, palette, layers)

    extras = [
        ("shield_bash", "Shield Bash", "steel"), ("intervene", "Intervene", "steel"),
        ("rallying_cry", "Rallying Cry", "holy"), ("concussive_shot", "Concussive Shot", "forest"),
        ("disengage", "Disengage", "forest"), ("camouflage", "Camouflage", "forest"),
        ("wound_poison", "Wound Poison", "shadow"), ("shadowstep", "Shadowstep", "shadow"),
        ("sap", "Sap", "shadow"), ("consecration", "Consecration", "holy"),
        ("blessing_of_sacrifice", "Blessing of Sacrifice", "holy"), ("word_of_glory", "Word of Glory", "holy"),
        ("renew", "Renew", "forest"), ("prayer_of_mending", "Prayer of Mending", "holy"),
        ("purify", "Purify", "frost"), ("frost_nova", "Frost Nova", "frost"),
        ("blink", "Blink", "arcane"), ("detonate_rune", "Detonate Rune", "fire"),
    ]
    for key, label, palette in extras:
        add("ability", "core:" + key, label, palette, ability(key))
    # Primary/secondary actions and shared skills do not all have ability IDs.
    actions = [
        ("sword_swing", "Sword Strike", "steel"), ("shield", "Raise Shield", "steel"),
        ("bow_shot", "Bow Shot", "forest"), ("bow_aim", "Bow Aim", "forest"),
        ("dual_blades", "Dual Blades", "shadow"), ("sneak", "Sneak", "shadow"),
        ("vanish", "Vanish", "shadow"), ("hammer_swing", "Hammer Strike", "holy"),
        ("judgment", "Judgment", "holy"), ("radiance", "Radiance", "holy"),
        ("ward", "Ward", "frost"), ("arcane_bolt", "Arcane Bolt", "arcane"),
        ("proximity_rune", "Place Rune", "arcane"), ("aegis", "Aegis", "holy"),
        ("siege_shot", "Catapult Shot", "earth"), ("jump", "Jump", "steel"),
        ("sprint", "Sprint", "earth"),
    ]
    action_sources = {"sword_swing": ("core:sword",), "bow_shot": ("core:arrow",),
                      "dual_blades": ("core:infiltrator_blade",), "hammer_swing": ("core:oath_hammer",),
                      "radiance": ("core:mend",), "arcane_bolt": ("core:arcane_spell",),
                      "siege_shot": ("core:stone",)}
    for key, label, palette in actions:
        add("ability", "action:" + key, label, palette, ability(key), action_sources.get(key, ()))

    # Each entry is an independently addressable architecture recipe. Subparts
    # that exist only to assemble a bigger piece can share its icon in future.
    structures = [
        ("core:castle", "Castle", "castle", "steel"),
        ("core:castle_cellar_upper", "Cellar Keep", "castle", "moor"),
        ("core:castle_cellar", "Keep Cellar", "crypt", "moor"),
        ("core:castle_ruins", "Ruined Castle", "ruins", "moor"),
        ("core:watchtower", "Watchtower", "tower", "steel"),
        ("core:wayhouse", "Wayhouse", "house:stable", "earth"),
        ("core:frontier_hall", "Frontier Hall", "house:hall", "earth"),
        ("core:caravan_lodge", "Caravan Lodge", "house:lodge", "earth"),
        ("core:house", "Cottage", "house:cottage", "earth"),
        ("core:hearth_inn", "Hearth Inn", "house:inn", "holy"),
        ("core:river_forge", "River Forge", "house:forge", "fire"),
        ("core:road_shrine", "Road Shrine", "shrine", "holy"),
        ("core:bridge", "Stone Bridge", "bridge", "forest"),
        ("core:stepping_ruin", "Old Stone Ruin", "wall", "moor"),
        ("core:barrow_crypt", "Barrow Crypt", "crypt", "moor"),
        ("core:remote_crypt", "Remote Crypt", "crypt", "shadow"),
        ("core:spooky_spire", "Moor Spire", "spire", "moor"),
        ("core:crypt_branch", "Crypt Branch", "arch", "shadow"),
        ("core:crypt_ramp", "Crypt Ramp", "ramp", "moor"),
        ("core:crypt_mausoleum_portal", "Mausoleum Portal", "memorial", "moor"),
        ("arena:stone_barricade", "Stone Barricade", "wall", "earth"),
        ("arena:mausoleum", "Graveyard Mausoleum", "mausoleum", "moor"),
        ("arena:grave_wall", "Graveyard Wall", "grave_wall", "moor"),
        ("arena:burial_plots", "Burial Plots", "burial_plots", "moor"),
        ("valley:gatehouse", "Valley Gatehouse", "gate", "frost"),
        ("valley:bunker", "Valley Bunker", "bunker", "frost"),
        ("valley:burned_tower", "Burned Tower", "burned", "fire"),
        ("valley:mine", "Valley Mine", "mine", "frost"),
        ("valley:grave_arch", "Memorial Gate", "memorial", "frost"),
        ("valley:bridge_deck", "Frostbrook Bridge", "bridge", "frost"),
        ("valley:frostbrook_culvert", "Stone Causeway", "bridge", "frost"),
        ("valley:muster_cave", "Muster Cavern", "cave", "frost"),
        ("valley:cave_apron", "Cavern Approach", "ramp", "frost"),
        ("valley:cave_gate", "Cavern Gate", "gate", "frost"),
        ("valley:frostglass_grotto", "Frostglass Grotto", "cave", "arcane"),
        ("valley:northwatch_watergate", "Northwatch Watergate", "gate", "steel"),
        ("valley:cinderhold_postern", "Cinderhold Postern", "gate", "fire"),
        ("valley:stonewake_court", "Stonewake Court", "ruins", "frost"),
        ("valley:winter_pavilion", "Winter Pavilion", "tent", "frost"),
        ("valley:camp_hearth", "Camp Hearth", "campfire", "fire"),
        ("valley:tarn_overlook", "Tarn Overlook", "overlook", "frost"),
        ("valley:woodcutters_shelter", "Woodcutter Shelter", "house:cottage", "forest"),
        ("valley:quarry_derrick", "Quarry Derrick", "crane", "earth"),
        ("valley:trail_tent", "Trail Tent", "tent", "earth"),
        ("coppermere:watch_hall", "Watch Hall", "house:hall", "steel"),
        ("coppermere:company_den", "Company Den", "house:den", "fire"),
        ("coppermere:gate", "Coppermere Gate", "gate", "earth"),
        ("coppermere:bridge", "Coppermere Bridge", "bridge", "earth"),
        ("coppermere:stable", "Stable", "house:stable", "earth"),
        ("coppermere:forge", "Coppermere Forge", "house:forge", "fire"),
        ("coppermere:farmhouse", "Farmhouse", "house:farmhouse", "forest"),
        ("coppermere:mill", "Mill", "house:sawmill", "forest"),
        ("coppermere:mine_portal", "Mine Portal", "mine", "earth"),
        ("coppermere:mine_chamber", "Mine Chamber", "cave", "earth"),
        ("coppermere:pit_hoist", "Mine Hoist", "crane", "earth"),
        ("coppermere:farm_silo", "Farm Silo", "silo", "earth"),
        ("coppermere:farm_windpump", "Farm Windpump", "windmill", "forest"),
        ("gulch:moon_hall", "Moonwood Hall", "house:hall", "steel"),
        ("gulch:ember_hall", "Ember Hall", "house:den", "fire"),
        ("gulch:moon_tunnel", "Moonwood Tunnel", "arch", "steel"),
        ("gulch:ember_tunnel", "Ember Tunnel", "arch", "fire"),
        ("gulch:moon_tunnel_branch", "Moonwood Tunnel Fork", "branch", "steel"),
        ("gulch:ember_tunnel_branch", "Ember Tunnel Fork", "branch", "fire"),
        ("gulch:moon_tunnel_joint", "Moonwood Vault", "joint", "steel"),
        ("gulch:ember_tunnel_joint", "Ember Vault", "joint", "fire"),
        ("gulch:moon_entrance_lining", "Moonwood Tunnel Floor", "ramp", "steel"),
        ("gulch:ember_entrance_lining", "Ember Tunnel Floor", "ramp", "fire"),
        ("gulch:moon_speed_room", "Moonwood Speed Room", "speed_room", "steel"),
        ("gulch:ember_speed_room", "Ember Speed Room", "speed_room", "fire"),
        ("gulch:moon_portal", "Moonwood Portal", "arch", "steel"),
        ("gulch:ember_portal", "Ember Portal", "arch", "fire"),
        ("gulch:moon_ridge_crossing", "Moonwood Crossing", "bridge", "steel"),
        ("gulch:ember_ridge_crossing", "Ember Crossing", "bridge", "fire"),
        ("gulch:moon_ramp_arch", "Moonwood Ramp Arch", "arch", "forest"),
        ("gulch:ember_ramp_arch", "Ember Ramp Arch", "arch", "earth"),
        ("gulch:moon_hut", "Moonwood Hut", "house:cottage", "steel"),
        ("gulch:ember_hut", "Ember Hut", "house:cottage", "fire"),
        ("gulch:gate", "Gulch Gate", "gate", "earth"),
        ("gulch:sawmill", "Lumber Shed", "house:sawmill", "forest"),
        ("gulch:tent", "Woodland Tent", "tent", "forest"),
        ("gulch:crane", "Timber Hoist", "crane", "forest"),
    ]
    for subject, label, kind, palette in structures:
        add("structure", subject, label, palette, structure(kind) + structure_detail(subject))

    objects = [
        ("core:mount", "Horse", "horse", "earth", ("core:horse",)),
        ("core:bat", "Bat", "bat", "shadow", ("core:spooky_bat",)),
        ("core:spider", "Spider", "spider", "moor", ("core:spooky_spider",)),
        ("core:catapult", "Catapult", "catapult", "earth", ()),
        ("core:spooky_pumpkin", "Pumpkin", "pumpkin", "fire", ("coppermere:pumpkin",)),
        ("core:spooky_jack", "Jack-o'-lantern", "jack", "fire", ()),
        ("core:spooky_jack_fangs", "Fanged Jack-o'-lantern", "jack_fangs", "fire", ()),
        ("core:spooky_jack_scowl", "Scowling Jack-o'-lantern", "jack_scowl", "fire", ()),
        ("core:spooky_grave", "Gravestone", "grave", "moor", ("gulch:headstone", "gulch:ember_grave", "coppermere:grave_marker")),
        ("core:spooky_grave_cross", "Cross Gravestone", "grave_cross", "moor", ()),
        ("core:spooky_fence", "Fence", "fence", "moor", ("gulch:moon_fence", "gulch:ember_fence", "coppermere:farm_fence", "valley:split_rail")),
        ("valley:standard", "Standard", "flag", "steel", ("gulch:flag", "coppermere:banner")),
        ("coppermere:barrel", "Barrel", "barrel", "earth", ()),
        ("coppermere:bucket", "Bucket", "bucket", "steel", ()),
        ("coppermere:crate", "Crate", "crate", "earth", ("valley:crate_stack",)),
        ("coppermere:trough", "Trough", "trough", "earth", ()),
        ("coppermere:hayrick", "Hayrick", "hay", "earth", ("coppermere:hay",)),
        ("coppermere:mine_cart", "Ore Cart", "cart", "earth", ("coppermere:empty_mine_cart", "valley:ore_cart", "gulch:wreck")),
        ("valley:supply_sled", "Supply Sled", "sled", "frost", ()),
        ("gulch:log_stack", "Cut Logs", "log", "forest", ("valley:log_stack", "coppermere:log_stack", "valley:fallen_spruce")),
        ("coppermere:rock", "Boulder", "rock", "moor", ("valley:split_boulder", "core:low_scree", "coppermere:cliff_rock")),
        ("valley:lantern_post", "Lantern", "lantern", "holy", ("gulch:torch", "coppermere:yard_lantern")),
        ("core:practice_target", "Practice Dummy", "dummy", "earth", ("core:practice_pell",)),
        ("core:immune_target", "Armored Dummy", "dummy", "steel", ("core:iron_pell",)),
        ("core:heal_target", "Healing Dummy", "dummy", "holy", ("core:mending_pell",)),
    ]
    for subject, label, kind, palette, aliases in objects:
        add("neutral", subject, label, palette, object_art(kind) + object_detail(subject), aliases)
    for subject, label, palette, layers, aliases in [
        ("gulch:speed", "Swiftness Pickup", "forest", ability("sprint"), ("coppermere:swiftness",)),
        ("gulch:restoration", "Restoration Pickup", "holy", heart("#e99993") + cross(50, 49, .52, "#fff2ce"), ("coppermere:renewal",)),
        ("gulch:fury", "Fury Pickup", "fire", flame(), ("coppermere:fury",)),
    ]:
        add("neutral", subject, label, palette, layers, aliases)

    trees = [
        ("core:tree", "Original Tree", "broadleaf", "forest", ()),
        ("core:tree_pine", "Pine", "pine", "forest", ()),
        ("core:tree_broadleaf", "Broadleaf", "broadleaf", "forest", ()),
        ("core:tree_birch", "Birch", "birch", "forest", ()),
        ("core:spooky_tree", "Moor Dead Tree", "dead", "moor", ()),
        ("valley:rime_pine", "Snow-covered Pine", "snow_pine", "frost", ("valley:ridge_pine",)),
        ("valley:shelf_fir", "Shelf Fir", "fir", "frost", ()),
        ("valley:mature_spruce", "Mature Spruce", "spruce", "forest", ()),
        ("valley:silver_birches", "Silver Birch", "birch", "frost", ()),
        ("valley:stunted_pines", "Stunted Pines", "pine", "frost", ()),
        ("coppermere:meadow_oak", "Meadow Oak", "oak", "forest", ("coppermere:slope_oak",)),
        ("coppermere:bank_alder", "Bank Alder", "alder", "forest", ()),
        ("coppermere:camp_snag", "Dead Snag", "snag", "earth", ("gulch:snag",)),
        ("gulch:wood_0", "Gulch Woodland Tree", "broadleaf", "earth", ("gulch:wood_1", "gulch:wood_2")),
    ]
    for subject, label, kind, palette, aliases in trees:
        add("tree", subject, label, palette, tree(kind) + structure_detail(subject), aliases)

    mount_palettes = {
        "ironbound-destrier": "steel", "mossrunner-hart": "forest", "dawnbell-ram": "holy",
        "starveil-lynx": "arcane", "sunvow-courser": "holy", "gloamfang": "shadow",
        "flinttusk-boar": "earth", "cinderwing-drake": "fire",
    }
    mounts = json.loads((ROOT / "assets/mounts/designs.json").read_text(encoding="utf-8"))["mounts"]
    for mount in mounts:
        subject = mount["id"]
        if subject not in mount_palettes:
            raise ValueError(f"Mount {subject!r} needs an icon palette and artwork")
        add("mount", subject, mount["name"], mount_palettes[subject], mount_art(subject))
    return {"schema": 1, "view_box": [0, 0, 100, 100],
            "description": "Editable, procedural illustration recipes.",
            "icons": icons}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="Check that the checked-in JSON matches this source")
    args = parser.parse_args()
    rendered = json.dumps(build(), ensure_ascii=False, indent=2) + "\n"
    if args.check:
        if not DESTINATION.exists() or DESTINATION.read_text(encoding="utf-8") != rendered:
            raise SystemExit("Icon recipes differ from the authoring source")
        print("Authoring source and recipe JSON match.")
    else:
        DESTINATION.write_text(rendered, encoding="utf-8", newline="\n")
        print(f"Wrote {len(build()['icons'])} recipes to {DESTINATION}")


if __name__ == "__main__":
    main()
