"""Editable Ember upper-approach gateway, inspired by the retained Warsong survey.

D:/Battleground Research/Warsong Gulch/docs/geometry-comparison.md and movement-survey.md identify
paired posts and red awning along the raised open route. The retained frames
modern-h-high-walk.jpg and classic-h-yard-reverse.jpg show the irregular timber,
spikes, bindings, and red fabric vocabulary. This is a compact native adaptation,
not a surveyed source object or a claim about its exact position or dimensions.

Place at south ramp leg 3, heading toward leg 2, local origin on the existing
surface. The narrowest solid jamb bases leave 8.95 m between them; the lintel
starts 5.41 m above the recipe origin. Test the
native ramp in both directions and inspect nearby terrain and saw-bay clearance
before retaining the placement. The source flag axis identifies Ember as south;
the viewer's camera does not decide faction orientation.
"""
import json
from pathlib import Path
from author_remaster import Recipe, WOOD, IRON, RED, BONE, color

ROOT = Path(__file__).resolve().parents[2]


def ember_upper_gateway():
    r = Recipe("ember_upper_gateway", "wood")
    # Two collidable jambs and a raised lintel protect the existing open path.
    # Long buried feet allow modest variations in the ground at its edges.
    for side in (-1, 1):
        x = side * 5.3
        # Extend the load-bearing jamb below the ramp into the native bank.
        r.box([x, -6.10, 0], [1.0, 11.75, 1.25], color(WOOD, 1.1), "bark", solid=True)
        r.box([x, 2.45, 0], [1.0, 6.2, 1.25], color(WOOD, 1.35), "bark", solid=True)
        r.box([x, .45, 0], [1.65, 1.35, 1.8], color(WOOD, .8), "boards", solid=True)
        r.beam([x, 5.6, 0], [x + side * .42, 7.2, 0], .34, color(WOOD, 1.4), "bark")
        r.cone([x + side * .42, 7.05, 0], .36, 1.05, .015, BONE, "mineral")
        for y in (.95, 2.9, 4.75):
            r.box([x, y, -.64], [1.08, .22, .08], IRON, "plain")
            r.ellipsoid([x, y, -.70], [.09, .09, .05], BONE, "plain")
        # Outer stockade wing is short enough to leave the adjoining slopes open.
        for i in range(3):
            sx = side * (6.15 + .58 * i)
            r.box([sx, 1.35, 0], [.50, 3.5 - .28 * i, .60], color(WOOD, 1.0 + .12 * (i % 2)), "bark", solid=True)
            r.cone([sx, 3.10 - .28 * i, 0], .29, .7, .015, color(WOOD, 1.45), "bark")
        r.beam([side * 5.7, 1.05, -.34], [side * 7.72, 1.05, -.34], .13, IRON, "plain")
        r.beam([side * 5.7, 2.35, -.34], [side * 7.72, 2.1, -.34], .13, IRON, "plain")
    r.box([0, 5.82, 0], [10.6, .82, 1.25], color(WOOD, 1.4), "bark", solid=True)
    r.beam([-5.2, 6.38, 0], [5.2, 6.38, 0], .23, IRON, "plain")
    # Irregular, separate cloth pennants hang outside the walk clearance.
    for side in (-1, 1):
        a = [side * .45, 6.22, -.68]
        b = [side * 4.55, 6.22, -.68]
        c = [side * 4.55, 4.85, -.68]
        d = [side * 3.75, 5.22, -.68]
        e = [side * 2.95, 4.95, -.68]
        f = [side * 2.0, 5.36, -.68]
        for p, q, t in ((a,b,c),(a,c,d),(a,d,e),(a,e,f)):
            r.part("triangle", p, [.05,.05,.05], RED, "weave", end=q, tip=t)
        r.beam([side * 4.6, 6.22, -.71], [side * .45, 6.22, -.71], .08, BONE, "boards")
    r.data["route_points"] = [[0, 0, -4], [0, 0, 0], [0, 0, 4],
                              [-3.8, 0, -2], [-3.8, 0, 2], [3.8, 0, -2], [3.8, 0, 2]]
    return r.data


def ember_terrace_palisade():
    """Short edge module: local Z follows the path; the interior is toward +X.

    Its physical footprint is x [-.42,.42], z [-2.25,2.25]. Set on a
    separately sampled surface; do not bridge unsupported terrain or stack
    with an existing fence. Its top is decorative and is not a walk surface.
    """
    r = Recipe("ember_terrace_palisade", "wood")
    r.box([0, 1.18, 0], [.58, 2.75, 4.25], color(WOOD, 1.12), "boards", solid=True)
    for i in range(7):
        z = -1.8 + .6 * i
        r.box([0, 1.45, z], [.72, 3.15, .50], color(WOOD, 1.12 + .06 * (i % 3)), "bark")
        r.cone([0, 3.0, z], .31, .58, .015, color(WOOD, 1.55), "bark")
    for y in (.68, 2.08):
        r.box([-.34, y, 0], [.16, .22, 4.5], IRON, "plain")
        for z in (-1.8, 0, 1.8):
            r.ellipsoid([-.44, y, z], [.055, .085, .085], BONE, "plain")
    # Angular outer braces give the retaining edge a working-timber silhouette.
    for z in (-1.65, 1.65):
        r.beam([-.35, .1, z], [-1.15, 2.2, z], .16, color(WOOD, 1.45), "bark")
    return r.data


def ember_terrace_rail():
    """Short solid timber rail with lower planks and individually buried feet."""
    r = Recipe("ember_terrace_rail", "wood")
    for z in (-2.0, 0, 2.0):
        r.box([0, .70, z], [.48, 2.20, .48], color(WOOD, 1.35), "bark", solid=True)
        r.cone([0, 1.78, z], .28, .55, .05, BONE, "mineral")
        r.box([-.27, 1.18, z], [.07, .18, .53], IRON, "plain")
    r.box([0, .76, 0], [.35, 1.08, 4.0], color(WOOD, 1.15), "boards", solid=True)
    r.beam([0, 1.50, -2.05], [0, 1.50, 2.05], .18, color(WOOD, 1.5), "bark")
    for z in (-1.45, 1.45):
        r.beam([-.25, .15, z], [-.8, 1.25, z], .13, WOOD, "bark")
    return r.data


def ember_terrace_brazier():
    """Free-standing solid fire basket, suitable only beyond route clearance."""
    r = Recipe("ember_terrace_brazier", "wood")
    r.box([0, .32, 0], [1.3, .64, 1.3], color(WOOD, .9), "boards", solid=True)
    for side in (-1, 1):
        r.beam([side*.48, .60, -.48], [side*.48, 1.47, .48], .10, IRON, "plain")
        r.beam([side*.48, .60, .48], [side*.48, 1.47, -.48], .10, IRON, "plain")
    r.cone([0, 1.24, 0], .65, .30, .75, IRON, "plain")
    r.part("flame", [0, 1.48, 0], [.7, 1.15, .7], [1., .31, .06], "plain", motion=6, opacity=.7)
    r.light([0, 1.9, 0], [1., .4, .15], 7., 1.0, flicker=.08)
    return r.data


def ember_roof_route_marker():
    """One asymmetric roof-side timber standard; no overhead route obstruction."""
    r = Recipe("ember_roof_route_marker", "wood")
    r.box([0, 1.9, 0], [.74, 5.0, .74], color(WOOD, 1.32), "bark", solid=True)
    r.cone([0, 4.35, 0], .48, .9, .025, BONE, "mineral")
    for y in (.9, 3.65):
        r.box([0, y, -.4], [.84, .23, .12], IRON, "plain")
        r.ellipsoid([0, y, -.48], [.09, .09, .05], BONE, "plain")
    r.beam([-.1, 4.0, 0], [2.35, 4.0, 0], .18, color(WOOD, 1.4), "bark")
    # The cloth hangs on the outside of the path. Keep the cross arm away from it.
    a=[.45,3.92,-.15]; b=[2.2,3.92,-.15]; c=[2.2,2.55,-.15]; d=[1.55,2.85,-.15]; e=[.45,2.48,-.15]
    for p,q,t in ((a,b,c),(a,c,d),(a,d,e)):
        r.part("triangle",p,[.05,.05,.05],RED,"weave",end=q,tip=t)
    r.beam([-.3, .0, 0], [-1.05, 2.1, 0], .16, WOOD, "bark")
    return r.data


if __name__ == "__main__":
    path = ROOT / "assets/gulch/ember-upper-pass.json"
    path.write_text(json.dumps({"schema": 1, "visuals": [ember_upper_gateway(), ember_terrace_palisade(), ember_terrace_rail(), ember_terrace_brazier(), ember_roof_route_marker()]}, indent=2) + "\n", encoding="utf-8")
