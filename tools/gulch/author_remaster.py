"""Author editable Timberline recipes from native primitives, without client meshes.

Run from any directory with Python 3.11+. The reference/removal manifest lives in
src/modes/gulch/provenance.json. Reference files are never runtime inputs.
"""
from __future__ import annotations

import json
import math
from pathlib import Path
import random
from author_detail_assets import extra_recipes
from author_followup_assets import break_up_crowns,followup_recipes

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "assets/gulch/remaster.json"
STONE = [.245, .285, .365]
EDGE = [.365, .365, .425]
PURPLE = [.205, .115, .285]
WOOD = [.185, .125, .09]
IRON = [.19, .205, .20]
BONE = [.68, .60, .405]
RED = [.43, .085, .055]
MOSS = [.17, .29, .105]


def color(c, k=1.):
    return [round(min(1., max(0., x * k)), 4) for x in c]


class Recipe:
    def __init__(self, name, material="stone"):
        self.data = {"id": "gulch:" + name, "material": material, "parts": []}

    def part(self, primitive, center, size, ink, finish="plain", **kwargs):
        p = dict(primitive=primitive, center=list(center), size=list(size), color=list(ink), finish=finish)
        p.update(kwargs)
        self.data["parts"].append(p)
        return p

    def box(self, p, s, c, finish="masonry", **kw):
        return self.part("box", p, s, c, finish, **kw)

    def beam(self, a, b, r, c, finish="boards", sides=8, **kw):
        return self.part("beam", a, [r, .05, .05], c, finish, end=list(b), sides=sides, **kw)

    def cone(self, p, bottom, height, top, c, finish="mineral", **kw):
        return self.part("cone", p, [bottom, height, top], c, finish, sides=10, **kw)

    def ellipsoid(self, p, s, c, finish="mineral", **kw):
        return self.part("ellipsoid", p, s, c, finish, sides=10, latitude_bands=6, **kw)

    def path(self, points, radius, c, finish="boards", taper=False):
        for i, (a, b) in enumerate(zip(points, points[1:])):
            r = radius * (1 - .90 * i / max(1, len(points) - 2)) if taper else radius
            self.beam(a, b, max(.018, r), color(c, 1 + .035 * (i % 3)), finish)

    def quad(self, a, b, c, d, ink, finish="shingles"):
        for p, q, r in [(a, b, c), (a, c, d)]:
            self.part("triangle", p, [.05, .05, .05], ink, finish, end=list(q), tip=list(r))

    def light(self, p, ink, radius, intensity, **kw):
        self.data.setdefault("lights", []).append(dict(center=list(p), color=ink, radius=radius,
                                                       intensity=intensity, **kw))


def swept_roof(r, center, width, depth, rise, ink=PURPLE, trim=EDGE):
    """A curved, solid-looking roof skin with curled eaves, all native triangles."""
    cx, cy, cz = center
    xx = [-1., -.83, -.58, -.30, 0., .30, .58, .83, 1.]
    yy = [.43, .03, .19, .60, 1., .60, .19, .03, .43]
    zz = [-1., -.64, 0., .64, 1.]
    def at(i, j):
        return [cx + xx[i] * width * .5,
                cy + yy[i] * rise + abs(zz[j]) ** 3 * rise * .14,
                cz + zz[j] * depth * .5]
    for i in range(len(xx) - 1):
        for j in range(len(zz) - 1):
            r.quad(at(i,j), at(i+1,j), at(i+1,j+1), at(i,j+1), color(ink, .88 + .045*(i%3) + .025*(j%2)))
    for j in (0, len(zz) - 1):
        r.path([at(i,j) for i in range(len(xx))], .16, trim)
    for i in (0, len(xx) - 1):
        r.path([at(i,j) for j in range(len(zz))], .16, trim)
    r.path([at(4,j) for j in range(len(zz))], .19, trim)


def horn(r, origin, side=1., height=4., spread=2.2, radius=.48, ink=BONE):
    x,y,z=origin
    points=[[x+side*spread*(t/7.)**1.4, y+height*t/7., z-.30*(t/7.)**2] for t in range(8)]
    r.path(points, radius, ink, "mineral", taper=True)
    for i in range(3):
        r.cone([x,y+i*.16,z], radius*1.08, .10, radius*1.06, WOOD, "boards")


def crescent(r, center, scale=1., ink=BONE):
    x,y,z=center
    points=[[x+math.cos(t)*scale, y+math.sin(t)*scale, z]
            for t in [math.radians(60+i*240/14) for i in range(15)]]
    r.path(points,.095*scale,ink,"mineral")


def moon_lamp(name="moon_lamp"):
    r=Recipe(name)
    r.cone([0,-.15,0],.56,.42,.43,STONE)
    r.path([[0,.25,0],[.07,1.3,0],[.28,2.6,0],[.62,3.75,0],
            [1.1,4.25,0],[1.55,4.12,0],[1.72,3.7,0]],.12,[.28,.34,.22],"boards")
    crescent(r,[1.42,3.35,0],.48,[.61,.65,.46])
    r.ellipsoid([1.45,3.36,0],[.15,.23,.15],[.38,.78,1.])
    r.light([1.45,3.36,0],[.30,.54,1.],4.,.68)
    return r


def pillar(r, x, z, height=8.):
    r.cone([x,-.12,z],1.15,.62,1.,STONE)
    r.cone([x,.45,z],.82,height-.45,.63,STONE)
    r.cone([x,height-.38,z],.91,.42,1.06,EDGE)
    for side in [-1,1]:
        r.path([[x+side*.71,.7,z+.71],[x+side*.42,2.4,z+.76],
                [x+side*.73,3.6,z+.70],[x+side*.30,5.3,z+.69],
                [x+side*.67,height-.4,z+.61]],.13,EDGE,"mineral")


def court_art(moon):
    r=Recipe("moon_court_art" if moon else "ember_court_art")
    # Same local physical frame as the existing hall recipe; paths and floors
    # remain native collision owners. Decoration stays against their walls.
    if moon:
        for x,z in [(-9.7,-13.5),(17.9,-13.5),(-9.7,3.5),(18.2,3.5),(.1,-16.0),(7.9,-16.0)]:
            pillar(r,x,z)
        crescent(r,[4.0,7.25,-18.0],.9,[.53,.55,.58])
        r.part("roof",[4.,10.45,-13.9],[25.2,1.8,2.7],PURPLE,"shingles",solid=True)
        swept_roof(r,[4.,10.45,-13.9],28.8,3.1,2.1)
        r.part("roof",[-14.75,10.85,3.1],[7.4,2.0,22.8],PURPLE,"shingles",solid=True)
        swept_roof(r,[-14.75,10.85,3.1],9.,24.,2.4)
        r.part("roof",[5.7,10.7,13.7],[22.0,1.2,1.9],PURPLE,"shingles",solid=True)
        swept_roof(r,[5.7,10.7,13.7],25.,2.1,1.45)
        for x in [-7.5,-3.7,8.7,12.5,16.3]:
            r.box([x,7.2,-13.58],[.11,1.7,.12],EDGE,"mineral")
            crescent(r,[x,6.3,-13.54],.36,[.48,.49,.53])
        for x,z in [(-10.,-10.5),(17.,-12.8),(-16.5,5.0),(17.7,11.9)]:
            for i in range(5):
                r.ellipsoid([x+math.sin(i*2.4)*.7,.35+i*.08,z+math.cos(i*2.4)*.7],
                            [.55,.38,.65],color(MOSS,.9+i*.04),"foliage")
        # Upper retaining-wall cornice and carved pediments.
        for x in [-13.5,15.8]:
            crescent(r,[x,10.6,13.9],1.05,[.47,.48,.49])
        for x in [-4.7,12.7]:
            r.box([x,5.8,-13.66],[1.35,3.5,.10],PURPLE,"weave")
            crescent(r,[x,5.9,-13.55],.45,[.60,.62,.70])
    else:
        for x in [-9.7,18.0]:
            for z in [-13.5,3.8]:
                r.cone([x,-.1,z],.95,.70,.82,IRON)
                r.beam([x,.3,z],[x-.30,8.3,z],.62,WOOD,"bark")
                for y in [1.1,4.8,7.4]:
                    r.cone([x,y,z],.72,.30,.72,IRON)
                horn(r,[x,7.8,z],1 if x>0 else -1,2.5,1.1,.40)
        for z in [-13.45,3.7]:
            r.beam([-10.,7.6,z],[18.5,7.6,z],.44,WOOD,"bark")
        for x in [-8.,-4.,8.,12.,16.]:
            r.box([x,3.7,-13.60],[1.8,6.9,.18],[.22,.205,.165],"mineral")
            for y in [1.3,6.5]:
                r.box([x,y,-13.46],[1.85,.20,.12],IRON,"plain")
        r.part("roof",[4.,10.45,-13.9],[25.3,2.4,2.7],RED,"weave",solid=True)
        swept_roof(r,[4.,10.45,-13.9],29.,3.0,2.8,RED,WOOD)
        for x in [-14.5,16.0]:
            horn(r,[x,8.1,13.5],-1 if x<0 else 1,4.2,2.,.66)
        for x in [-4.6,12.6]:
            r.box([x,5.6,-13.33],[2.0,3.65,.12],RED,"weave")
            r.box([x,7.45,-13.2],[2.5,.15,.18],IRON,"plain")
        for x in [-10.,18.]:
            r.beam([x,4.1,5.5],[x,4.1,14.1],.40,WOOD,"bark")
        # Wall braces stop before the open corner-room balcony; the last
        # brace would project diagonally into that walkable opening.
        for x in [-5.,1.,7.]:
            r.beam([x,4.0,8.0],[x+2.,6.2,8.0],.22,WOOD,"bark")
            r.box([x,4.1,8.0],[.54,.48,.54],IRON,"plain")
        # The source's raised side entrance and red awning inspire this compact
        # portico. Its posts sit on the two existing connector facade piers;
        # the central gate remains open and no new walking floor is introduced.
        # The canopy projects outside the hall's z=15.2 facade and above the
        # y=4.1 landing, away from the supported y=8 roof perimeter.
        for x in (-18.525, -10.63):
            r.box([x,5.78,15.28],[1.05,3.36,.52],color(WOOD,1.35),"bark",solid=True)
            for y in (4.55,6.95):
                r.box([x,y,15.56],[1.08,.18,.08],IRON,"plain")
                r.ellipsoid([x,y,15.62],[.08,.08,.05],BONE,"plain")
            r.beam([x,7.25,15.45],[x,7.48,18.0],.18,color(WOOD,1.4),"bark")
        r.box([-14.58,7.65,16.65],[8.95,.28,3.05],RED,"weave",solid=True)
        r.beam([-19.05,7.66,18.17],[-10.10,7.66,18.17],.21,color(WOOD,1.45),"bark")
        for x in (-18.3,-16.45,-14.6,-12.75,-10.9):
            r.box([x,7.42,18.19],[1.42,.40,.07],RED,"weave")
            r.ellipsoid([x,7.66,18.27],[.07,.07,.05],BONE,"plain")
    upper_levels(r,moon)
    return r


def upper_levels(r,moon):
    """Dress the usable roof/terraces in the hall's shared physical frame."""
    def at(x,y,z):return [x+4.,y,z-4.25]
    trim=EDGE if moon else WOOD
    post_ink=STONE if moon else WOOD
    # Three inner balustrades preserve the drop above the balcony and the
    # continuous right-hand perimeter route. Gaps remain real projectile gaps.
    for (ax,az),(bx,bz) in [((-10.65,8.13),(5.7,8.13)),
                            ((-10.90,-3.6),(-10.90,7.8)),
                            ((11.65,-8.5),(11.65,6.9))]:
        length=math.hypot(bx-ax,bz-az)
        size=[max(.28,abs(bx-ax)),.18,max(.28,abs(bz-az))]
        for y in [8.18,9.04]:
            r.box(at((ax+bx)/2,y,(az+bz)/2),size,trim,"mineral" if moon else "boards",solid=True)
        n=math.ceil(length/3.)
        for i in range(n+1):
            t=i/n;x=ax+(bx-ax)*t;z=az+(bz-az)*t
            r.cone(at(x,8.,z),.22,1.15,.18,post_ink,"mineral" if moon else "bark",solid=True)
            r.cone(at(x,9.08,z),.30,.16,.27,trim,"mineral" if moon else "boards")
    # Insets finish the walking lane without replacing the existing floor.
    paving=[.34,.37,.40] if moon else [.26,.205,.14]
    for i in range(10):
        r.box(at(-18.1,8.014,-.9+i*1.7),[4.3,.018,1.32],color(paving,.90+.025*(i%3)),
              "slate" if moon else "boards")
    for i in range(5):
        r.box(at(-6.0+i*3.4,8.014,18.0),[2.9,.018,1.1],color(paving,.94+.02*(i%3)),
              "slate" if moon else "boards")
    # Extend the supporting columns to the raised, usable canopy height.
    for x,z,top in [(-9.7,-13.5,10.45),(17.9,-13.5,10.45),
                    (-19.0,-7.2,10.85),(-19.0,13.8,10.85),
                    (-6.6,13.7,10.7),(18.1,13.7,10.7)]:
        if not moon and z>0:continue
        r.cone([x,8.0,z],.27,top-8.,.23,trim,"boards",solid=True)
        r.cone([x,top-.20,z],.44,.24,.38,trim,"mineral" if moon else "boards")
    if moon:
        # Connector's existing solid doorway piers occupy recipe x
        # [-19.56,-17.49] and [-11.91,-9.35], at z 14.2..15.2.
        # Keep these pieces visual-only and over the pier faces, leaving the
        # central opening, starting barrier and native floor untouched.
        for x in (-18.525, -10.63):
            r.box([x,4.55,15.22],[1.28,.18,.17],EDGE,"mineral")
            r.box([x,6.95,15.22],[1.28,.18,.17],EDGE,"mineral")
            for side in (-1,1):
                r.path([[x+side*.48,4.68,15.31], [x+side*.22,5.72,15.31],
                        [x+side*.38,6.83,15.31]],
                       .07, color(EDGE,1.25), "mineral")
            r.box([x,4.76,15.27],[1.28,.22,.24],STONE,"masonry")
            for dx in (-.38,0.,.38):
                r.ellipsoid([x+dx,4.98,15.3],[.22,.20,.16],MOSS,"foliage")
                r.part("leaf",[x+dx,5.02,15.3],[.07,.10,.02],MOSS,"foliage",
                       end=[x+dx+.05,5.35,15.3])
                r.ellipsoid([x+dx+.05,5.35,15.3],[.08,.12,.08],[.42,.25,.50],"foliage")
            r.cone([x,6.12,15.30],.18,.13,.34,EDGE,"mineral")
            r.part("beacon",[x,6.25,15.30],[.16,.53,.04],[.25,.60,1.],opacity=.65)
            r.light([x,6.48,15.42],[.25,.48,1.],3.6,.55,flicker=.08)
        # Flowers and blue lantern bowls sit in the existing planted ledges.
        for i in range(6):
            x=-21.2+math.sin(i*1.7)*.32;z=8.2+i*1.55
            r.part("leaf",at(x,8.48,z),[.18,.22,.035],MOSS,"foliage",end=at(x+.22,9.0,z+.25))
            r.ellipsoid(at(x,9.05,z),[.15,.22,.15],[.40,.21,.49],"foliage")
        for x,z in [(-21.30,17.1),(-12.3,18.6)]:
            r.cone(at(x,8.0,z),.48,.65,.40,STONE)
            r.cone(at(x,8.65,z),.42,.23,.66,EDGE)
            r.part("beacon",at(x,8.85,z),[.31,.86,.04],[.25,.60,1.],opacity=.65)
            r.light(at(x,9.1,z),[.25,.48,1.],4.2,.68,flicker=.08)
    else:
        # Palisade screen mounts outboard of the existing deck-edge rail.
        # Its solid face ends at x=-19.73, the rail's outer face; the rail's
        # deck-facing x=-19.28 collision boundary therefore stays unchanged.
        # This intentionally adds sightline cover without creating a floor.
        r.box([-19.955,9.05,-2.0],[.45,2.10,6.0],color(WOOD,1.18),"boards",solid=True)
        for z in (-4.7,-3.8,-2.9,-2.0,-1.1,-.2,.7):
            r.box([-19.95,9.10,z],[.32,1.92,.72],color(WOOD,1.30),"bark")
            r.cone([-19.95,10.08,z],.23,.55,.015,color(WOOD,1.55),"bark")
        for y in (8.45,9.55):
            r.box([-19.96,y,-2.0],[.40,.17,6.0],IRON,"plain")
        for z in (-4.4,-2.0,.4):
            r.ellipsoid([-19.72,9.55,z],[.05,.07,.07],BONE,"plain")
        # Dress the existing upper lookout canopy with a curved cloth skin,
        # native posts and visible rope ties at its actual pole positions.
        swept_roof(r,[7.3,11.55,10.36],7.2,5.4,1.65,RED,WOOD)
        for x,z in [(.88,12.8),(5.75,12.8),(.88,16.42),(5.75,16.42)]:
            r.cone(at(x,8.0,z),.27,3.65,.23,WOOD,"bark",solid=True)
            for y in [8.5,10.0,11.25]:
                r.cone(at(x,y,z),.31,.14,.31,BONE,"boards")
        for x,z in [(-21.2,7.8),(-21.2,10.0)]:
            r.cone(at(x,8.,z),.52,1.30,.47,[.30,.21,.12],"boards",solid=True)
            for y in [8.15,8.65,9.15]:
                r.cone(at(x,y,z),.55,.13,.55,IRON)
        for x,z in [(-23.15,17.8),(14.9,-13.8),(-14.5,-13.9)]:
            horn(r,at(x,8.65,z),-1 if x<0 else 1,2.0,.70,.25)
        for z in [-1.,4.5,10.0,16.8]:
            r.beam(at(-23.65,6.0,z),at(-23.65,8.3,z+1.5),.20,WOOD,"bark")


def portal_art(moon):
    r=Recipe("moon_portal_art" if moon else "ember_portal_art")
    if moon:
        # Pointed carved arch in a stone retaining face, not a cottage gable.
        for side in [-1,1]:
            x=side*5.0
            r.box([x,3.4,-.55],[3.0,7.3,2.2],STONE)
            r.box([x,7.1,-.5],[3.15,.45,2.4],EDGE,"mineral")
            path=[[side*3.22,.0,.62],[side*3.22,2.7,.62],[side*2.6,4.2,.62],
                  [side*1.3,5.5,.62],[0.,6.85,.62]]
            r.path(path,.43,[.24,.20,.28],"boards")
            r.path([[p[0]*1.10,p[1]+.25,p[2]-.15] for p in path],.19,EDGE,"mineral")
        r.box([0,7.52,-.90],[13.,1.6,2.5],STONE)
        crescent(r,[0,6.1,.75],.65,[.49,.51,.51])
        swept_roof(r,[0,8.3,-.4],14.5,3.7,1.5)
        for x in [-6.1,6.1]:
            r.box([x,4.2,.6],[.65,8.5,.45],[.19,.17,.24],"boards")
        for x in [-5.5,5.5]:
            for i in range(6):
                r.ellipsoid([x+math.sin(i)*.48,i*.58,.95],[.55,.37,.35],MOSS,"foliage")
    else:
        for side in [-1,1]:
            r.beam([side*4.5,-.1,1.0],[side*3.9,5.8,.5],.66,WOOD,"bark")
            horn(r,[side*4.3,4.35,.35],side,4.0,3.5,.82,[.60,.53,.36])
            r.box([side*4.4,.35,1.1],[1.3,.8,1.1],IRON,"plain")
            for y in [1.2,4.2]:
                for k in range(3):
                    r.beam([side*4.8,y+k*.17,.98],[side*4.0,y+k*.17,1.08],.10,BONE)
        swept_roof(r,[0,4.35,-.6],10.5,6.0,3.5,RED,WOOD)
        horn(r,[0,7.0,-.55],.5,3.3,1.0,.65)
        # Angular iron skull, jaw and sockets above the low passage.
        r.ellipsoid([0,5.55,1.9],[.92,.92,.40],[.48,.49,.43])
        for x in [-.39,.39]:
            r.ellipsoid([x,5.65,2.24],[.27,.30,.10],[.065,.07,.055],"plain")
        r.cone([0,4.50,2.05],.42,.68,.65,IRON)
        for x in [-.38,0,.38]:
            r.box([x,4.77,2.35],[.18,.39,.18],BONE,"mineral")
    return r


def hut_art(moon):
    r=Recipe("moon_hut_art" if moon else "ember_hut_art")
    if moon:
        swept_roof(r,[0,3.48,0],11.6,10.0,3.1)
        for x in [-3.8,3.8]:
            r.path([[x,-.12,4.0],[x*.86,1.9,4.0],[x*.65,3.4,4.0],
                    [x*.28,5.6,4.4],[0,6.9,4.5]],.28,[.23,.19,.25])
        crescent(r,[0,5.4,4.8],.75,[.52,.53,.53])
    else:
        swept_roof(r,[0,3.6,0],10.8,9.7,2.9,RED,WOOD)
        for side in [-1,1]:
            horn(r,[side*4.3,3.5,3.9],side,3.8,2.2,.53)
            horn(r,[side*3.5,4.0,-3.0],side,2.1,1.0,.35)
            r.beam([side*3.9,0,3.9],[side*3.4,3.8,3.9],.43,WOOD,"bark")
        for x in [-3.,3.]:
            r.box([x,1.7,3.98],[1.0,.24,.17],IRON,"plain")
    hut_details(r, moon)
    return r


def tower(moon):
    r=Recipe("moon_spire" if moon else "ember_tower", "stone" if moon else "wood")
    if moon:
        r.cone([0,-18.,0],4.65,18.,3.9,STONE,solid=True)
        r.cone([0,-2,0],3.9,13.8,3.2,STONE,solid=True)
        for y in [0,4.3,10.6]:
            r.cone([0,y,0],4.0,.55,3.9,EDGE)
        for x in [-2.3,2.3]:
            r.box([x,8.,3.06],[.50,5.8,.45],EDGE,"mineral")
        r.part("roof",[0,11.5,0],[8.5,3.0,7.5],PURPLE,"shingles",solid=True)
        swept_roof(r,[0,11.5,0],10.,9.,3.4)
        r.part("roof",[0,14.2,0],[5.7,2.1,5.3],PURPLE,"shingles",solid=True)
        swept_roof(r,[0,14.2,0],6.7,6.3,2.4)
        crescent(r,[0,18.0,0],1.2,[.56,.58,.53])
        r.ellipsoid([0,17.8,0],[.15,.2,.15],[.38,.75,.98])
    else:
        r.cone([0,-18.,0],4.8,17.5,4.3,[.33,.29,.22],solid=True)
        r.cone([0,-1.8,0],4.3,5.0,3.7,[.33,.29,.22],solid=True)
        for x,z in [(-2.8,-2.8),(2.8,-2.8),(-2.8,2.8),(2.8,2.8)]:
            r.beam([x,1.,z],[x*.86,13.,z*.86],.55,WOOD,"bark")
            r.cone([x*.94,1.,z*.94],.55,12.,.48,WOOD,"bark",solid=True)
            for y in [5.4,10.7]:
                r.cone([x,y,z],.65,.32,.65,IRON)
            horn(r,[x*.86,12.4,z*.86],-1 if x<0 else 1,3.7,1.4,.43)
        r.box([0,9.1,0],[7.4,.55,7.4],WOOD,"boards")
        r.part("roof",[0,12.3,0],[8.5,2.8,7.5],RED,"weave",solid=True)
        swept_roof(r,[0,12.3,0],10.,9.,3.1,RED,WOOD)
        r.box([0,10.,3.75],[3.2,2.8,.10],RED,"weave")
        for x in [-3,3]:
            r.beam([x,9.3,3.3],[x,11.3,3.3],.16,WOOD)
        r.beam([-3,11.3,3.3],[3,11.3,3.3],.18,WOOD)
        for z in [-2.8,2.8]:
            r.beam([-2.7,2.1,z],[2.55,8.8,z],.16,WOOD,"bark")
            r.beam([2.7,2.1,z],[-2.55,8.8,z],.16,WOOD,"bark")
        for x,z in [(-2.8,-2.8),(2.8,-2.8),(-2.8,2.8),(2.8,2.8)]:
            for y in [2.1,5.1,8.3]:
                rope_ring(r,[x,y,z],.61)
    return r


def pavilion():
    r=Recipe("moon_pavilion")
    # The gateway straddles a graded native route. Keep the real ground as
    # support instead of imposing a flat plinth across its downhill entrance.
    for x in [-3.2,3.2]:
        r.beam([x,-1.3,0],[x*.95,5.6,0],.40,[.26,.21,.24],"boards")
        r.cone([x*.98,-1.3,0],.4,6.9,.38,[.26,.21,.24],"boards",solid=True)
        r.cone([x,-1.3,0],.74,1.75,.57,STONE,solid=True)
    # The footage shows a thin curved lintel, not a miniature pitched roof.
    curve=[[-4.35,7.25,0],[-3.8,6.25,0],[-3.2,5.7,0],[-2.,5.65,0],
           [0,6.1,0],[2.,5.65,0],[3.2,5.7,0],[3.8,6.25,0],[4.35,7.25,0]]
    r.path(curve,.33,PURPLE,'boards')
    r.path([[x,y-.28,.22] for x,y,z in curve],.12,EDGE,'mineral')
    r.path([[x,y+.20,-.15] for x,y,z in curve],.10,[.40,.34,.43],'mineral')
    crescent(r,[0,7.1,0],.85,[.56,.58,.43])
    r.ellipsoid([0,6.65,.18],[.19,.32,.19],[.36,.65,.95])
    r.light([0,6.8,0],[.25,.52,1.],4.,.6)
    for x in [-3.2,3.2]:
        for side in [-1,1]:
            r.path([[x+side*.27,.5,.43],[x+side*.38,1.7,.43],
                    [x+side*.15,2.45,.44],[x+side*.32,3.4,.43],
                    [x+side*.16,4.9,.41]],.055,EDGE,"mineral")
        crescent(r,[x,3.75,.44],.24,[.61,.62,.58])
        for z in [-.5,.5]:
            r.beam([x,5.25,z],[x,4.25,z],.035,IRON)
            r.ellipsoid([x,4.1,z],[.17,.28,.17],[.38,.63,.82])
    return r


def tree(name, style, seed):
    rng=random.Random(seed); r=Recipe(name,"wood")
    tall=style=="ancient"
    height=18.0 if tall else 9.3 if style=="violet" else 8.7
    bark=[.23,.22,.20] if tall else [.28,.20,.22] if style=="violet" else [.34,.23,.13]
    radius=1.35 if tall else .48 if style=="violet" else .58
    r.cone([0,-1.2,0],radius,height*.70,radius*.34,bark,"bark",solid=True)
    lean=.85 if tall else .25 if style=="violet" else 1.15
    r.path([[0,1.2,0],[lean*.4,height*.42,-.2],[lean,height*.70,.15],
            [lean*.65,height*.91,.35]],radius*.48,bark,"bark",True)
    for i in range(7):
        a=i*math.tau/7
        r.path([[math.cos(a)*radius*.3,2.0,math.sin(a)*radius*.3],
                [math.cos(a)*radius*1.6,.58,math.sin(a)*radius*1.6],
                [math.cos(a)*radius*3.5,-1.05,math.sin(a)*radius*3.5]],radius*.30,bark,"bark",True)
    foliage=[.17,.28,.16] if tall else [.34,.17,.36] if style=="violet" else [.43,.36,.11]
    for i in range(13 if tall else 9):
        a=i*2.39996
        spread=(4.6 if tall else 2.2 if style=="violet" else 3.3)*(.72+rng.random()*.36)
        y=height*(.61+.31*rng.random()) if style!="violet" else height*(.62+.24*rng.random())
        tip=[math.cos(a)*spread,y,math.sin(a)*spread]
        r.path([[0,height*.43,0],[tip[0]*.6,y-.7,tip[2]*.6],tip],radius*.23,bark,"bark",True)
        size=[(4.6 if tall else 2.25 if style=="violet" else 3.7)*(.88+rng.random()*.18),
              (2.0+rng.random()*.8) if tall else 1.7 if style=="violet" else .95,
              (4.1 if tall else 2.35 if style=="violet" else 3.35)*(.88+rng.random()*.18)]
        r.part("canopy",tip,size,color(foliage,.82+rng.random()*.34),"foliage",sides=12)
        for j in range(3):
            side=a+j*math.tau/3
            leaf=[tip[0]+math.cos(side)*size[0]*.83,tip[1]-.25,tip[2]+math.sin(side)*size[2]*.83]
            r.part('leaf',leaf,[.30,.18,.04],color(foliage,1.05),'foliage',
                   end=[leaf[0]+math.cos(side)*.75,leaf[1]+.38,leaf[2]+math.sin(side)*.75])
    return break_up_crowns(r)


def flower_bank(dry):
    r=Recipe("scrub_bank" if dry else "flower_bank", "wood")
    rng=random.Random(583 if dry else 489)
    for i in range(18):
        x,z=rng.uniform(-1.8,1.8),rng.uniform(-1.6,1.6)
        h=rng.uniform(.35,.85)
        for a in [0,2.1,4.2]:
            r.part("leaf",[x,0,z],[.09,.12,.02],
                   [.34,.32,.12] if dry else [.18,.29,.12],"foliage",
                   end=[x+math.cos(a)*.3,h,z+math.sin(a)*.3])
        if not dry and i%2==0:
            r.beam([x,0,z],[x,h+.12,z],.024,[.22,.33,.15],"foliage",sides=5)
            for t in range(3):
                r.ellipsoid([x,h+t*.12,z],[.13,.16,.12],color([.40,.20,.49],1+t*.10),"foliage")
    return r


def root_arch():
    r=Recipe("root_arch","wood")
    r.path([[-7.,-.4,0],[-5.8,1.,-.2],[-5.,3.,-.3],[-3.9,4.6,-.2],
            [-1.5,5.5,0],[1.0,5.1,.2],[3.3,3.8,0],[4.9,1.5,-.1],[6.5,-.3,0]],
           .56,[.27,.27,.22],"bark")
    for side in [-1,1]:
        r.path([[side*5.0,1.3,0],[side*6.5,.25,1.],[side*8.0,-.25,1.8]],.30,[.26,.25,.20],"bark",True)
    return r


def ember_post():
    r=Recipe("ember_post","wood")
    r.cone([0,-.22,0],.8,.65,.65,IRON)
    r.cone([0,.3,0],.48,5.5,.32,WOOD,"bark",solid=True)
    for y in [.65,2.4,4.8]:
        r.cone([0,y,0],.63,.28,.63,IRON)
    r.cone([0,5.5,0],.75,.5,1.05,IRON)
    r.part("flame",[0,6.0,0],[1.3,1.6,1.1],[1.,.45,.10],motion=6,opacity=.83)
    r.light([0,6.4,0],[1.,.47,.17],7.,1.15,flicker=.17,emitter="torch")
    return r


def cliff(moon):
    r=Recipe("moon_cliff" if moon else "ember_mesa")
    ink=[.29,.35,.37] if moon else [.57,.36,.19]
    for i in range(5):
        y=-1.4+i*2.6; span=10.-i*.85
        r.part("canopy",[math.sin(i*1.9)*.5,y,0],[span,2.6,7.-i*.5],
               color(ink,.83+(i%3)*.12),"mineral",sides=10)
    if moon:
        r.part("canopy",[0,9.7,0],[5.8,.45,4.5],MOSS,"foliage",sides=10)
    return r


def tunnel_paving(flat=False):
    r=Recipe("tunnel_landing" if flat else "tunnel_paving", "paving")
    slope=0. if flat else -.17
    r.box([0,-.15,0],[6.7,.30,4.4],[.28,.31,.31],"setts",rise_z=[slope,slope])
    # The visible skin and continuous native support share one grade. Small
    # solid treads below it give projectiles and body sweeps a bounded volume.
    for i in range(6):
        z=-1.85+i*.74
        r.box([0,slope*z-.20,z],[6.7,.30,.76],[.25,.28,.28],"mineral",solid=True)
    r.data['surfaces']=[dict(center=[0,0,0],size=[6.7,.06,4.4],rise_z=slope,material='paving')]
    r.data['route_points']=[[0,slope*z,z] for z in [-1.7,0,1.7]]
    return r


def rope_ring(r, center, radius, turns=1):
    x,y,z=center
    for turn in range(turns):
        points=[[x+radius*math.cos(i*math.tau/12),y+turn*.075,
                 z+radius*math.sin(i*math.tau/12)] for i in range(13)]
        r.path(points,.035,[.43,.35,.23],"weave")


def crate(r, p, size=(1.2,1.1,1.0), ink=WOOD):
    x,y,z=p;w,h,d=size
    r.box([x,y+h*.5,z],[w,h,d],ink,"boards",solid=True,material="furniture")
    for side in [-1,1]:
        zz=z+side*(d*.5+.025)
        for xx in [-w*.43,w*.43]:
            r.box([x+xx,y+h*.5,zz],[.10,h+.04,.07],color(ink,1.25),"boards")
        r.beam([x-w*.43,y+.10,zz],[x+w*.43,y+h-.10,zz],.055,color(ink,1.18))
        for xx in [-w*.43,w*.43]:
            for yy in [.14,h-.14]:
                r.ellipsoid([x+xx,y+yy,zz+side*.04],[.035,.035,.025],IRON)


def barrel(r, p, radius=.48, height=1.25):
    x,y,z=p
    r.cone([x,y,z],radius*.82,height*.5,radius,WOOD,"boards",solid=True,material="barrel")
    r.cone([x,y+height*.5,z],radius,height*.5,radius*.82,WOOD,"boards",solid=True,material="barrel")
    r.cone([x,y+height,z],radius*.83,.035,radius*.83,color(WOOD,1.25),"boards")
    for fraction in [.18,.82]:
        r.cone([x,y+height*fraction,z],radius*.98,.07,radius*.98,IRON)
    rope_ring(r,[x,y+height*.49,z],radius*1.01)


def blossom(r, p, scale=1.):
    x,y,z=p
    for i in range(3):
        xx=x+(i-1)*.16*scale; yy=y+(.48+i*.09)*scale
        r.beam([xx,y,z],[xx,yy,z],.018*scale,[.20,.32,.13],"foliage",sides=5)
        for j in range(2):
            r.ellipsoid([xx,yy+j*.11*scale,z],[.10*scale,.13*scale,.10*scale],
                        [.43+j*.06,.23,.57],"foliage")
        r.part("leaf",[xx,y+.1*scale,z],[.10*scale,.08*scale,.02],MOSS,"foliage",
               end=[xx+.24*scale,y+.34*scale,z+.14*scale])


def hut_details(r, moon):
    # Side shelves leave the full centre route to the pickup and back wall open.
    r.box([0,3.28,-3.80],[7.55,.40,.32],WOOD,"boards",solid=True,material="wood")
    for x in [-3.63,3.63]:
        r.box([x,3.28,0],[.40,.40,7.6],WOOD,"boards",solid=True,material="wood")
    for x in [-2.35,2.35]:
        r.box([x,2.48,-3.24],[1.55,.14,.64],color(WOOD,1.35),"boards",solid=True,material="wood")
        for side in [-1,1]:
            r.beam([x+side*.57,2.05,-3.48],[x+side*.57,2.43,-2.98],.06,WOOD)
        for i in range(4):
            xx=x-.48+i*.30
            if moon:
                r.box([xx,2.78,-3.24],[.15,.46+(i%2)*.10,.30],
                      PURPLE if i%2 else [.24,.36,.37],"weave")
                r.box([xx,2.8,-3.07],[.11,.035,.015],[.66,.58,.34],"plain")
            else:
                r.cone([xx,2.55,-3.24],.10,.34,.14,[.39,.27,.16],"mineral")
                r.cone([xx,2.88,-3.24],.12,.07,.11,IRON)
    for z in [-2.7,0.,2.7]:
        r.beam([-3.3,3.06,z],[0,4.15,z],.10,WOOD,"bark")
        r.beam([0,4.15,z],[3.3,3.06,z],.10,WOOD,"bark")
    if moon:
        r.box([0,1.80,-3.43],[1.35,1.65,.05],PURPLE,"weave")
        crescent(r,[0,1.79,-3.37],.40,[.62,.64,.59])
        for x in [-.52,.52]:
            r.box([x,1.81,-3.37],[.035,1.5,.02],[.54,.55,.48],"weave")
        r.ellipsoid([0,2.05,-4.065],[.76,.94,.045],[.25,.18,.40],"plain")
        r.path([[.75*math.cos(a),2.05+.96*math.sin(a),-4.13]
                for a in [i*math.tau/20 for i in range(21)]],.075,EDGE,"mineral")
        for angle in [i*math.pi/3 for i in range(6)]:
            r.beam([0,2.05,-4.15],[.65*math.cos(angle),2.05+.83*math.sin(angle),-4.15],.045,EDGE,"mineral")
        r.ellipsoid([0,2.05,-4.18],[.14,.18,.055],[.46,.65,.89])
        r.light([0,2.15,-4.7],[.30,.37,.73],3.5,.45)
        for side in [-1,1]:
            r.path([[side*3.35,-.25,-4.20],[side*3.8,.8,-4.20],[side*3.3,2.4,-4.17],
                    [side*2.45,3.15,-4.15],[side*.9,3.55,-4.16]],.16,[.26,.23,.27],"bark")
            for i in range(3):
                blossom(r,[side*(1.55+i*.64),.08,-4.45],.72+i*.10)
            r.box([side*2.3,.2,-4.30],[2.2,.36,.56],STONE,"mineral")
            crescent(r,[side*2.8,2.15,4.22],.34,EDGE)
    else:
        r.box([0,1.85,-3.43],[1.40,1.60,.05],RED,"weave")
        r.beam([-.43,1.31,-3.36],[.43,2.30,-3.36],.065,IRON)
        r.beam([.43,1.31,-3.36],[-.43,2.30,-3.36],.065,IRON)
        for x in [-3.2,3.2]:
            for y in [.55,1.6,2.65]:
                r.box([x,y,-4.05],[.55,.22,.12],IRON,"plain")
                for xx in [-.17,.17]:
                    r.ellipsoid([x+xx,y,-4.14],[.045,.045,.035],[.49,.49,.43])
        r.box([0,2.02,-4.10],[1.65,1.75,.07],RED,"weave")
        r.box([0,2.93,-4.15],[1.92,.13,.12],IRON,"plain")
        for i in range(7):
            x=-.74+i*.245
            r.part("triangle",[x,1.18,-4.15],[.05,.05,.05],BONE,"weave",
                   end=[x+.22,1.18,-4.15],tip=[x+.11,.91-(i%2)*.08,-4.15])
        for side in [-1,1]:
            r.beam([side*2.8,.45,4.08],[side*2.45,2.65,4.08],.12,IRON,"plain")
            for y in [.8,1.6,2.4]:
                rope_ring(r,[side*3.82,y,3.85],.45)


def waystone():
    r=Recipe("moon_waystone")
    r.cone([0,-.55,0],.88,1.0,.66,STONE,solid=True)
    r.cone([0,.40,0],.66,2.55,.43,STONE,solid=True)
    for y in [.48,2.7]:
        r.cone([0,y,0],.73,.15,.71,EDGE)
    crescent(r,[0,2.1,.51],.45,[.59,.61,.56])
    r.ellipsoid([0,1.35,.65],[.16,.23,.08],[.32,.61,.87])
    r.light([0,1.55,.95],[.25,.45,.82],4.5,.48)
    for side in [-1,1]:
        r.path([[side*.44,.65,.52],[side*.34,1.2,.61],[side*.47,1.9,.49],
                [side*.24,2.5,.40]],.045,EDGE,"mineral")
        r.path([[side*.4,.5,0],[side*1.1,.12,.3],[side*1.9,-.3,.6]],.16,[.27,.26,.22],"bark",True)
        blossom(r,[side*1.15,-.08,.35],.9)
    return r


def camp_supplies():
    r=Recipe("moon_camp_supplies","furniture")
    crate(r,[-.85,-.25,-.25],(1.2,1.05,.95),[.28,.23,.24])
    crate(r,[.5,-.25,-.45],(.75,.68,.75),[.32,.25,.27])
    r.ellipsoid([.2,.05,.93],[.90,.22,.38],PURPLE,"weave")
    for x in [-.35,.72]:
        r.box([x,.20,.93],[.075,.11,.75],[.48,.42,.28],"weave")
    r.cone([1.35,-.25,.55],.28,.65,.38,[.36,.28,.19],"weave",solid=True)
    rope_ring(r,[1.35,.43,.55],.39)
    r.ellipsoid([-.85,1.01,-.25],[.32,.17,.24],[.54,.48,.32],"weave")
    return r


def workbench():
    r=Recipe("ember_workbench","furniture")
    r.box([0,1.16,0],[3.45,.22,1.65],color(WOOD,1.3),"boards",solid=True)
    for x in [-1.35,1.35]:
        for z in [-.57,.57]:
            r.box([x,.35,z],[.24,1.72,.24],WOOD,"boards",solid=True)
    for z in [-.57,.57]:
        r.beam([-1.35,-.25,z],[1.35,.96,z],.10,WOOD)
    r.beam([-1.2,1.56,.1],[1.15,1.56,.1],.27,[.39,.26,.14],"bark")
    for x in [-1.23,1.18]:
        r.ellipsoid([x,1.56,.1],[.028,.25,.25],[.59,.43,.25],"boards")
    r.beam([.28,1.31,-.25],[.60,2.17,-.36],.045,[.49,.34,.19])
    r.box([.74,2.07,-.36],[.43,.32,.10],IRON,"plain")
    r.box([1.35,1.42,-.32],[.38,.32,.55],IRON,"plain")
    r.beam([1.12,1.48,-.67],[1.63,1.48,-.67],.04,IRON)
    for i in range(16):
        a=i*math.tau/16;b=(i+1)*math.tau/16;m=(a+b)*.5
        r.part("triangle",[-.82+.43*math.cos(a),1.84+.43*math.sin(a),-.45],[.05,.05,.05],
               [.43,.46,.44],end=[-.82+.43*math.cos(b),1.84+.43*math.sin(b),-.45],
               tip=[-.82+.51*math.cos(m),1.84+.51*math.sin(m),-.45])
        r.beam([-.82,1.84,-.45],[-.82+.43*math.cos(a),1.84+.43*math.sin(a),-.45],.035,IRON)
    for i in range(12):
        x=-1.3+(i%4)*.73;z=.95+(i//4)*.17
        r.box([x,-.13,z],[.39,.025,.07],[.59,.42,.23],"boards")
    return r


def logging_stores():
    r=Recipe("ember_logging_stores","furniture")
    crate(r,[-.8,-.3,-.15],(1.35,1.2,1.15))
    barrel(r,[.9,-.30,-.22],.48,1.35)
    barrel(r,[.45,-.30,1.03],.37,.95)
    r.box([-.8,.93,-.15],[1.43,.055,.92],RED,"weave")
    for x in [-1.2,-.4]:
        r.box([x,.98,-.15],[.08,.06,1.14],IRON,"plain")
    for i in range(3):
        radius=.24+i*.11
        rope_ring(r,[-1.35,-.20,1.28],radius)
    r.beam([-1.75,-.10,-1.0],[1.65,-.10,-1.0],.20,[.40,.27,.14],"bark")
    r.box([0,-.26,-1.0],[3.4,.28,.35],WOOD,"boards",solid=True)
    return r


def hoist_art():
    r=Recipe("ember_hoist_art","wood")
    # Same physical frame as the retained crane. The detail wraps its existing
    # posts and boom instead of creating a second floor or changing the yard.
    for x in [-2.3,2.3]:
        for z in [-2.4,2.4]:
            r.cone([x,.72,z],.47,.20,.43,IRON,solid=True)
            for y in [1.3,3.8]:
                rope_ring(r,[x,y,z],.36,2)
            r.box([x,.45,z+.43],[.52,.58,.10],IRON,"plain")
            for yy in [.29,.62]:
                r.ellipsoid([x,yy,z+.50],[.055,.055,.035],[.50,.51,.45])
            horn(r,[x,4.9,z],-1 if x<0 else 1,1.3,.55,.18)
    for x in [-2.68,2.68]:
        r.box([x,4.90,0],[.16,.50,5.65],IRON,"plain")
        for z in [-2.,0.,2.]:
            r.ellipsoid([x*1.025,4.91,z],[.045,.08,.08],[.48,.49,.44])
    r.box([.2,8.63,6.84],[1.4,1.30,.62],WOOD,"boards",solid=True)
    for z in [6.47,7.21]:
        r.path([[.2+.53*math.cos(i*math.tau/16),8.63+.53*math.sin(i*math.tau/16),z]
                for i in range(17)],.08,IRON,"plain")
        for angle in [i*math.pi/3 for i in range(6)]:
            r.beam([.2,8.63,z],[.2+.48*math.cos(angle),8.63+.48*math.sin(angle),z],.06,IRON)
    r.beam([.2,8.63,6.34],[.2,8.63,7.34],.13,IRON)
    r.path([[.2,9.2,-3.8],[.2,10.15,.25],[.2,9.18,6.84]],.065,[.47,.38,.23],"weave")
    r.beam([.69,8.65,6.84],[.69,2.72,6.84],.045,[.47,.38,.23],"weave")
    r.path([[.69,2.78,6.84],[.69,2.40,6.84],[.51,2.18,6.84],
            [.28,2.26,6.84],[.25,2.47,6.84]],.095,IRON,"plain")
    r.beam([-2.,5.64,.2],[-.25,5.64,.2],.38,WOOD,"boards")
    r.box([-1.12,5.64,.2],[1.9,.67,.67],WOOD,"boards",solid=True)
    for i in range(49):
        a=i*math.pi/6.;x=-1.86+i*.032
        if i:
            r.beam(previous,[x,5.64+.43*math.cos(a),.2+.43*math.sin(a)],.034,[.47,.38,.23],"weave")
        previous=[x,5.64+.43*math.cos(a),.2+.43*math.sin(a)]
    for x in [-2.08,-.17]:
        r.box([x,5.50,.2],[.12,.98,1.05],IRON,"plain")
    r.beam([-2.2,5.64,.2],[-2.2,5.64,1.04],.06,IRON)
    r.beam([-2.2,5.64,1.04],[-2.2,6.0,1.04],.08,WOOD)
    for x in [-2.72,2.72]:
        r.box([x,3.1,-.25],[.055,1.35,1.42],RED,"weave")
    return r


def recipes():
    return [court_art(True),court_art(False),portal_art(True),portal_art(False),
            hut_art(True),hut_art(False),tower(True),tower(False),pavilion(),
            tree("ancient_tree","ancient",489),tree("violet_tree","violet",2106),
            tree("gold_acacia","acacia",937),flower_bank(False),flower_bank(True),
            moon_lamp(),ember_post(),root_arch(),cliff(True),cliff(False),tunnel_paving(),tunnel_paving(True),
            waystone(),camp_supplies(),workbench(),logging_stores(),hoist_art()] + extra_recipes(Recipe,crescent,horn) + followup_recipes(Recipe)


def settle_speed_sills():
    # Preserve the two chamber floor heights while closing the thin exposed
    # underside between the flat room slab and inclined tunnel paving.
    path=ROOT/'assets/gulch/scenery.json';original=path.read_text(encoding='utf-8')
    decoder=json.JSONDecoder();at=original.index('[',original.index('"visuals"'))+1;edits=[]
    while True:
        while original[at].isspace() or original[at]==',':at+=1
        if original[at]==']':break
        row,end=decoder.raw_decode(original,at)
        if row['id'] in ['gulch:moon_speed_room','gulch:ember_speed_room']:
            before=json.dumps(row)
            floor=next(p for p in row['parts'] if p.get('walkable') and p['center'][0]==-5.625)
            floor['center']=[-5.625,-.6,0.];floor['size']=[5.65,1.15,7.15]
            if json.dumps(row)!=before:
                indent=original[original.rfind('\n',0,at)+1:at]
                edits.append((at,end,json.dumps(row,indent=2).replace('\n','\n'+indent)))
        at=end
    updated=original
    for begin,end,text in reversed(edits):updated=updated[:begin]+text+updated[end:]
    assert path.read_text(encoding='utf-8')==original,'Base recipes changed during authoring'
    if updated!=original:path.write_text(updated,encoding='utf-8')


def main():
    settle_speed_sills()
    visuals=[r.data for r in recipes()]
    for v in visuals:
        assert len(v['parts'])<=640, (v['id'],len(v['parts']))
        for p in v['parts']:
            assert not p.get('solid') or p['primitive'] in ['box','cone','roof','ellipsoid'], (v['id'],p)
            for field in ['center','end','tip']:
                assert all(abs(n)<=20 for n in p.get(field,[])), (v['id'],p)
    OUT.parent.mkdir(parents=True,exist_ok=True)
    # Keep each editable pack file inside the catalog's bounded JSON input size.
    tree_ids={'gulch:ancient_tree','gulch:violet_tree','gulch:gold_acacia'}
    for path, group in [(OUT,[v for v in visuals[:26] if v['id'] not in tree_ids]),
                        (OUT.with_name('trees.json'),[v for v in visuals if v['id'] in tree_ids]),
                        (OUT.with_name('landmarks.json'),visuals[26:])]:
        payload=json.dumps(dict(schema=1,visuals=group),indent=2)+'\n'
        assert len(payload.encode('utf-8')) < 2*1024*1024, path
        if not path.exists() or path.read_text(encoding='utf-8') != payload:
            path.write_text(payload,encoding='utf-8')
    print(f'Authored {len(visuals)} native recipes, {sum(len(v["parts"]) for v in visuals)} parts: {OUT}')


if __name__=='__main__':
    main()
