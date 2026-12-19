"""Editable Moonwood upper approach gateway, a compact Silverwing adaptation.

Reference only: D:/Battleground Research/Warsong Gulch/evidence/frames/modern-a-upper-court.jpg,
modern-a-outer-wide.jpg and retail-a-upper-sightline.jpg. Those images show a
roofed curved gateway, planted masonry and blue bowls, not exact dimensions.
Fit on the native ramp at approach_point(0, Lane::Ramp, 3), aimed along its
heading toward leg 2. Native yardage and the source room layout differ; this is
not a reconstruction of the source WMO or a claim of source placement. The
existing ground owns walking support. Native route tests and rendered review
are mandatory after placement, particularly at the canopy and its two plinths.
"""
import json
import math
from pathlib import Path
from author_remaster import Recipe, STONE, EDGE, PURPLE, MOSS, color, swept_roof, crescent

ROOT = Path(__file__).resolve().parents[2]

def gateway():
    r = Recipe('moon_upper_approach_gateway')
    # Two isolated solid planted plinths: at least 9.6 m clear between their
    # inner edges, oriented across local X; Z follows the existing ramp.
    for side in (-1, 1):
        x = side * 5.8
        # The approach crosses a steep shelf: the visible plinth is carried
        # down into the bank instead of floating above its downhill edge.
        r.box([x, -6.35, 0], [1.8, 11.3, 4.0], STONE, 'masonry', solid=True)
        r.box([x, -.2, 0], [1.8, 1.0, 4.0], STONE, 'masonry', solid=True)
        r.box([x, .38, 0], [2.0, .25, 4.2], EDGE, 'mineral', solid=True)
        r.box([x, .62, 0], [1.55, .28, 3.75], color(MOSS, .68), 'foliage')
        for z in (-1.35, 1.35):
            r.cone([x, .50, z], .43, 4.65, .34, STONE, 'mineral', solid=True)
            r.cone([x, 4.95, z], .55, .27, .58, EDGE, 'mineral')
        for z in (-.95, -.32, .32, .95):
            for dx in (-.35, .30):
                r.ellipsoid([x+dx, .90, z], [.37,.38,.38], color(MOSS, 1.05), 'foliage')
            r.part('leaf', [x, .8, z], [.12,.15,.03], MOSS, 'foliage', end=[x+.12,1.35,z+.1])
            r.ellipsoid([x+.12,1.35,z+.1], [.12,.21,.12], [.42,.25,.50], 'foliage')
        # Blue-lit bowl set atop the outer cap; presentation only.
        r.cone([x, 1.0, 0], .38, .26, .58, EDGE, 'mineral')
        r.part('beacon', [x,1.24,0], [.24,.70,.04], [.25,.60,1.], opacity=.65)
        r.light([x,1.5,0], [.25,.48,1.], 4., .60, flicker=.08)
    # Understructure has real overhead collision. Route centre remains open.
    r.box([0, 5.18, 0], [12.1,.38,3.5], STONE, 'masonry', solid=True)
    r.part('roof', [0,5.35,0], [13.1,1.15,4.2], PURPLE, 'shingles', solid=True)
    swept_roof(r, [0,5.35,0], 13.5,4.3,1.4)
    for z in (-1.8,1.8):
        r.beam([-5.9,5.23,z], [5.9,5.23,z], .13, EDGE, 'mineral')
        crescent(r, [0,5.44,z*1.03], .55, [.55,.58,.63])
    # Representative centre-line probes; these are not proof of traversal.
    r.data['route_points'] = [[0,.17,-5], [0,.17,0], [0,.17,5]]
    return r.data

def terrace_edge():
    """Short carved wall; local Z follows the path, ground owns support."""
    r = Recipe('moon_upper_terrace_edge')
    r.box([0, .12, 0], [1.1, .9, 4.3], STONE, 'masonry', solid=True)
    r.box([0, .65, 0], [1.28, .22, 4.45], EDGE, 'mineral', solid=True)
    for z in (-1.85, 1.85):
        r.box([0, .72, z], [1.45, .40, .48], STONE, 'masonry', solid=True)
        r.box([0, .96, z], [1.52, .12, .56], EDGE, 'mineral')
    # Twin intertwined shallow curves on each vertical face are visible art;
    # the masonry above remains the sole physical wall.
    for face in (-1, 1):
        for phase in (-1, 1):
            pts = [[face*.565, .29 + .16*phase*math.sin(i*math.pi/4),
                    -1.6 + i*.4] for i in range(9)]
            r.path(pts, .055, color(EDGE, 1.15), 'mineral')
    return r.data

def terrace_planter():
    """A short solid raised planting bed, with a separate luminous bowl."""
    r = Recipe('moon_upper_terrace_planter')
    r.box([0, .05, 0], [1.8, .9, 3.7], STONE, 'masonry', solid=True)
    r.box([0, .56, 0], [1.95, .18, 3.85], EDGE, 'mineral', solid=True)
    r.box([0, .70, 0], [1.6, .16, 3.5], color(MOSS, .65), 'foliage')
    for z in (-1.2, -.6, 0, .6, 1.2):
        for x in (-.42, .35):
            r.ellipsoid([x,.91,z], [.34,.31,.36], color(MOSS,1.04), 'foliage')
        r.part('leaf', [0,.8,z], [.12,.15,.03], MOSS, 'foliage', end=[.12,1.4,z+.08])
        r.ellipsoid([.12,1.4,z+.08], [.12,.20,.12], [.42,.25,.50], 'foliage')
    return r.data

def terrace_brazier():
    """Freestanding solid masonry pedestal with observed blue-flame cue."""
    r = Recipe('moon_upper_terrace_brazier')
    r.box([0,.45,0], [1.15,1.1,1.15], STONE, 'masonry', solid=True)
    r.box([0,1.05,0], [1.3,.16,1.3], EDGE, 'mineral', solid=True)
    r.cone([0,1.14,0], .35,.25,.62, EDGE, 'mineral')
    r.part('beacon', [0,1.39,0], [.275,.85,.04], [.25,.60,1.], opacity=.65)
    r.light([0,1.7,0], [.25,.48,1.], 4.3, .65, flicker=.08)
    for face in (-1,1):
        crescent(r, [0,.58,face*.59], .25, [.54,.57,.62])
    return r.data

def upper_court_planter_detail():
    """Visual-only flowers and a blue bowl inside the hall's existing planter.

    Coordinates use the hall recipe frame, not the exterior gateway frame.
    The solid planter covers x [-5.2,5.6], z [8.75,12.4], top y 8.54.
    """
    r = Recipe('moon_upper_court_planter_detail')
    # The bowl sits between the two established tree trunks.
    r.cone([0,8.55,10.55], .30,.25,.55, EDGE, 'mineral')
    r.cone([0,8.80,10.55], .55,.13,.43, STONE, 'mineral')
    r.part('beacon', [0,8.93,10.55], [.24,.72,.04], [.25,.60,1.], opacity=.65)
    r.light([0,9.20,10.55], [.25,.48,1.], 4., .60, flicker=.08)
    for x, z in [(-.78,9.6),(-.75,11.45),(-.38,9.47),(-.32,11.56),
                 (.30,9.48),(.39,11.57),(.78,9.66),(.75,11.42)]:
        r.part('leaf', [x,8.62,z], [.11,.13,.025], MOSS, 'foliage',
               end=[x+.04,9.16,z+.03])
        r.ellipsoid([x+.04,9.17,z+.03], [.12,.20,.12], [.46,.26,.54], 'foliage')
    return r.data

if __name__ == '__main__':
    (ROOT / 'assets/gulch/moonwood-upper-pass.json').write_text(
        json.dumps({'schema': 1, 'visuals': [gateway(), terrace_edge(), terrace_planter(),
                                              terrace_brazier(), upper_court_planter_detail()]}, indent=2) + '\n', encoding='utf-8')
