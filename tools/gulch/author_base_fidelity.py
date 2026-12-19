"""Author the supported Ember saw recess from editable native primitives.

The surveyed saw and lower-hall location guides this compact roadside
adaptation. It is not a copy of the source mesh or its traversability.
"""
import json
import math
from pathlib import Path

from author_remaster import Recipe, WOOD, IRON, RED, BONE, color

ROOT = Path(__file__).resolve().parents[2]


def ember_saw_recess():
    r = Recipe("ember_saw_recess", "wood")
    # A level supported bay and overlapping landing meet the existing ramp.
    # Long feet reach the lower bank without inventing a second ground layer.
    r.box([0, -.145, 0], [6.8, .63, 8.2], WOOD, "boards", solid=True, walkable=True)
    r.box([4.35, -.145, 0], [3.9, .63, 3.8], WOOD, "boards", solid=True, walkable=True)
    for x in (-3.0, 2.95):
        for z in (-3.65, 3.65):
            r.box([x, -2.45, z], [.42, 5.1, .42], WOOD, "bark", solid=True)
    # Diagonal bracing makes the high deck's supports legible on the bank.
    for z in (-3.65, 3.65):
        r.beam([-3.0, -4.1, z], [2.95, -.42, z], .17, color(WOOD, 1.4), "bark")
        r.beam([2.95, -4.1, z], [-3.0, -.42, z], .17, color(WOOD, 1.4), "bark")
    for z in (-4.0, 4.0):
        r.box([0, 1.95, z], [6.8, 3.65, .42], [0.32, 0.205, 0.125], "boards", solid=True)
    r.box([-3.2, 1.95, 0], [.42, 3.65, 7.7], [0.30, 0.19, 0.12], "boards", solid=True)
    # The east side has a real open entry facing the approach landing.
    for z in (-3.05, 3.05):
        r.box([3.2, 1.95, z], [.42, 3.65, 2.3], color(WOOD, 1.15), "boards", solid=True)
    r.box([3.2, 3.45, 0], [.42, .65, 3.8], WOOD, "boards", solid=True)
    r.box([0, 3.86, 0], [6.9, .28, 8.3], color(WOOD, .8), "boards", solid=True)
    r.part("roof", [0, 4.0, 0], [7.4, 1.4, 8.8], RED, "weave")
    for z in (-3.7, 3.7):
        r.beam([-3.2, 3.76, z], [3.2, 3.76, z], .18, WOOD, "bark")
    for x in (-2.8, 2.8):
        r.beam([x, 3.78, -3.8], [x, 3.78, 3.8], .16, WOOD, "bark")
    for z in (-3.77, 3.77):
        for x in (-2.7, 0., 2.7):
            r.beam([x, .2, z], [x, 3.7, z], .16, WOOD, "bark")
        r.beam([-3.1, 2.9, z], [3.1, 2.9, z], .12, color(WOOD, 1.2), "bark")
    # A small banner and a bound beam distinguish the exterior from a plain shed.
    r.box([0., 2.2, 4.235], [1.8, 2.1, .07], RED, "weave")
    r.box([0., 3.3, 4.27], [2.15, .16, .16], IRON, "plain")
    for x in (-.8, .8):
        r.ellipsoid([x, 3.29, 4.37], [.08, .08, .04], BONE, "plain")

    # A fixed, non-animated saw and bench create physical cover at the back.
    r.box([-2.1, .72, -.45], [1.55, 1.1, 3.25], color(WOOD, 1.7), "boards", solid=True)
    r.box([-2.1, 1.56, -.45], [.18, 1.45, 1.45], IRON, "plain", solid=True, collision_only=True)
    center = [-2.0, 1.56, -.45]
    segments = 20
    radius = .71
    for i in range(segments):
        a = 2 * math.pi * i / segments
        b = 2 * math.pi * (i + 1) / segments
        p = [center[0], center[1] + radius * math.cos(a), center[2] + radius * math.sin(a)]
        q = [center[0], center[1] + radius * math.cos(b), center[2] + radius * math.sin(b)]
        r.part("triangle", center, [.05, .05, .05], color(IRON, 1.65), "plain", end=p, tip=q)
        r.beam(p, q, .035, color(IRON, 1.2), "plain")
        mid = (a + b) * .5
        tooth = [center[0] + .015, center[1] + .85 * math.cos(mid), center[2] + .85 * math.sin(mid)]
        r.part("triangle", p, [.05, .05, .05], color(IRON, 1.8), "plain", end=tooth, tip=q)
    r.ellipsoid([-1.91, 1.56, -.45], [.1, .16, .16], BONE, "plain")
    for z in (-1.65, .75):
        r.box([-1.30, .74, z], [.07, .88, .13], IRON, "plain")
        for y in (.42, 1.06):
            r.ellipsoid([-1.24, y, z], [.05, .06, .06], BONE, "plain")
    for y in (1.42, 1.75):
        r.beam([-2.5, y, -1.9], [-2.5, y, 1.0], .07, color(IRON, .9), "plain")
    r.beam([-2.32, 1.38, 1.05], [-2.32, 1.38, 2.15], .25, color(WOOD, 1.55), "bark")
    r.box([-.9, .45, 3.25], [1.1, .55, .65], color(WOOD, 1.55), "boards", solid=True)
    r.box([-.9, .80, 3.25], [.92, .2, .5], BONE, "boards")
    r.beam([.9, 1.9, -3.72], [.9, 2.55, -3.45], .09, WOOD, "bark")
    r.cone([.9, 2.50, -3.45], .19, .20, .28, IRON, "plain")
    r.part("flame", [.9, 2.64, -3.45], [.42, .72, .42], [1., .31, .06],
           "plain", motion=3, opacity=.7)
    r.light([.9, 2.85, -3.2], [1., .40, .15], 7., 1.15, flicker=.08)
    r.data["route_points"] = [[5.8, .17, 0], [3.4, .17, 0], [1.1, .17, 0],
                              [.5, .17, -2.5], [.5, .17, 2.35]]
    return r.data


if __name__ == "__main__":
    target = ROOT / "assets/gulch/base-fidelity.json"
    target.write_text(json.dumps({"schema": 1, "visuals": [ember_saw_recess()]}, indent=2) + "\n",
                      encoding="utf-8")
