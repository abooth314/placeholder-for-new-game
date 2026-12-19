"""Author the Quarry replacement from editable primitive and support recipes.

The source archive is evidence for an envelope, not an input to this program.
See docs/isle-of-conquest/QUARRY-MAJOR-20261120.md for measured controls and
explicit native access adaptations.  Re-running writes only quarry-major.json.
"""
from pathlib import Path
import json
import math


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "src/modes/saltwake/content/quarry-major.json"

HULL = [0.19, 0.26, 0.29]
STRIPE = [0.30, 0.38, 0.40]
IRON = [0.14, 0.18, 0.19]
WOOD = [0.38, 0.245, 0.15]
LIGHT_WOOD = [0.49, 0.33, 0.20]
ROPE = [0.64, 0.56, 0.40]
DECK = -1.765
LOWER = -4.51
CENTRE = -2.95


def rounded(values):
    return [round(float(v), 5) for v in values]


parts = []
surfaces = []
routes = []


def box(center, size, color, *, solid=False, walkable=False, finish="boards",
        material="wood", collision_only=False, rise_x=None, rise_z=None):
    p = {"primitive": "box", "center": rounded(center), "size": rounded(size),
         "color": color, "finish": finish, "material": material}
    if solid:
        p["solid"] = True
    if walkable:
        p["walkable"] = True
    if collision_only:
        p["collision_only"] = True
    if rise_x is not None:
        p["rise_x"] = [rise_x, rise_x]
    if rise_z is not None:
        p["rise_z"] = [rise_z, rise_z]
    parts.append(p)


def slab(x0, x1, z0, z1, top, *, visible=True, color=WOOD):
    box(((x0+x1)/2, top-.14, (z0+z1)/2), (x1-x0, .28, z1-z0), color,
        solid=True, walkable=True, material="bridge", collision_only=not visible)


def beam(a, b, radius, color=WOOD, finish="boards"):
    parts.append({"primitive": "beam", "center": rounded(a), "end": rounded(b),
                  "size": [radius, .03, .03], "color": color,
                  "finish": finish, "sides": 6})


def triangle(a, b, c, color, finish="boards"):
    parts.append({"primitive": "triangle", "center": rounded(a), "end": rounded(b),
                  "tip": rounded(c), "size": [.01, .01, .01], "color": color,
                  "finish": finish})


def quad(a, b, c, d, color, finish="boards"):
    triangle(a, b, c, color, finish)
    triangle(a, c, d, color, finish)


def cone(center, radius, height, top_radius, color, *, solid=False, finish="boards", sides=10):
    p = {"primitive": "cone", "center": rounded(center),
         "size": [radius, height, top_radius], "color": color,
         "finish": finish, "sides": sides}
    if solid:
        p["solid"] = True
        p["material"] = "wood"
    parts.append(p)


def ramp(axis, fixed, width, a, ya, b, yb):
    """Copy the native Recipe ramp pattern: sloped skin, plane and solid treads."""
    slope = (yb-ya)/(b-a)
    midpoint, mid_y = (a+b)/2, (ya+yb)/2
    center = (midpoint, mid_y, fixed) if axis == "x" else (fixed, mid_y, midpoint)
    size = (b-a, .32, width) if axis == "x" else (width, .32, b-a)
    skin_center = (center[0], center[1]-.16, center[2])
    box(skin_center, size, LIGHT_WOOD, material="stairs",
        rise_x=slope if axis == "x" else None, rise_z=slope if axis == "z" else None)
    surfaces.append({"center": rounded(center), "size": rounded(size),
                     "rise_x": slope if axis == "x" else 0,
                     "rise_z": slope if axis == "z" else 0, "material": "stairs"})
    n = math.ceil(abs(yb-ya)/.07)
    for i in range(n):
        t = (i+.5)/n
        along, top = a+(b-a)*t, ya+(yb-ya)*t
        tread_center = (along, top-.13, fixed) if axis == "x" else (fixed, top-.13, along)
        tread_size = ((b-a)/n, .24, width) if axis == "x" else (width, .24, (b-a)/n)
        box(tread_center, tread_size, LIGHT_WOOD, solid=True, material="stairs", collision_only=True)
    routes.extend([rounded((a,ya,fixed) if axis == "x" else (fixed,ya,a)),
                   rounded((b,yb,fixed) if axis == "x" else (fixed,yb,b))])


# A station envelope with the measured centerline and adapted continuous deck.
# Pointed end is negative z.  The rectangular invisible floor is inscribed
# within each visible trapezoid; adjacent stations overlap by 1 cm.
stations = [(-10.8,.32), (-9.7,.85), (-8.4,1.35), (-7.1,1.70),
            (-5.5,2.25), (4.8,2.35), (6.2,2.25), (8.6,1.90), (9.5,1.65)]
for (z0, w0), (z1, w1) in zip(stations, stations[1:]):
    quad((CENTRE-w0, DECK,z0), (CENTRE+w0,DECK,z0),
         (CENTRE+w1,DECK,z1), (CENTRE-w1,DECK,z1), WOOD)
    # The tiny end triangle is decoration; its width cannot admit a full body.
    if min(w0,w1) >= .8:
        slab(CENTRE-min(w0,w1), CENTRE+min(w0,w1), z0-.01,z1+.01,DECK, visible=False)
    for side in (-1,1):
        top0=(CENTRE+side*w0,DECK-.03,z0)
        top1=(CENTRE+side*w1,DECK-.03,z1)
        low0=(CENTRE+side*w0*.72,DECK-2.15,z0)
        low1=(CENTRE+side*w1*.72,DECK-2.15,z1)
        keel0=(CENTRE,DECK-2.85,z0)
        keel1=(CENTRE,DECK-2.85,z1)
        quad(top0,top1,low1,low0,HULL)
        quad(low0,low1,keel1,keel0,HULL)
        beam((top0[0],DECK-.28,z0),(top1[0],DECK-.28,z1),.08,STRIPE)
        beam((low0[0],DECK-1.85,z0),(low1[0],DECK-1.85,z1),.065,IRON,"plain")
        # Keep the visible gunwale open at the adapted deck landings too.
        for begin,end in ((z0,min(z1,7.0)),(max(z0,8.8),z1)):
            if end <= begin:
                continue
            p=(begin-z0)/(z1-z0)
            q=(end-z0)/(z1-z0)
            wb=w0+(w1-w0)*p
            we=w0+(w1-w0)*q
            beam((CENTRE+side*wb,DECK+.55,begin),
                 (CENTRE+side*we,DECK+.55,end),.09,IRON,"plain")

# Conservative hull and rail collisions; the long midship walls stay outside
# the lower pier platforms.  Gaps z 7.0..8.8 admit the two adapted landings.
for side in (-1,1):
    for z0,z1,width in [(-9.7,-8.4, .86), (-8.4,-7.1,1.36),
                         (-7.1,-5.5,1.71), (-5.5,4.8,2.36),
                         (4.8,6.2,2.26), (6.2,7.0,2.06), (8.8,9.5,1.70)]:
        # The starboard bow's narrow aisle needs a little body clearance
        # between the solid flag mast and these collision-only faces.
        x=CENTRE+side*width+(.15 if side==1 and z0==-8.4 else 0.)
        box((x,DECK-.9,(z0+z1)/2),(.16,1.8,z1-z0),HULL,solid=True,
            collision_only=True)
        box((x,DECK+.52,(z0+z1)/2),(.15,1.04,z1-z0),IRON,solid=True,
            collision_only=True,finish="plain",material="rail")
    for z,width in [(-9.6,.87),(-8.4,1.35),(-7.1,1.70),(-5.5,2.25),
                    (-3.0,2.32),(-.5,2.35),(2.0,2.35),(4.8,2.35),
                    (6.2,2.25),(8.9,1.82),(9.4,1.67)]:
        beam((CENTRE+side*width,DECK,z),(CENTRE+side*width,DECK+.58,z),.08,IRON,"plain")

# Raised aft transom: visual timber planking, a solid rail, and open deck.
box((CENTRE,DECK+.35,9.42),(3.3,.7,.24),WOOD,solid=True)
box((CENTRE,DECK+.83,9.46),(3.45,.20,.35),IRON,solid=True,finish="plain",material="rail")
for x in (CENTRE-1.45,CENTRE+1.45):
    cone((x,DECK,9.1),.24,.85,.19,IRON,finish="plain",sides=8)

# Two source-informed masts, yards and individually editable standing rigging.
for z,top in [(-1.42,7.902),(3.31,6.851)]:
    cone((CENTRE,DECK,z),.25,top-DECK,.105,LIGHT_WOOD,solid=True,sides=12)
    cone((CENTRE,DECK,z),.38,.20,.34,WOOD,solid=True,sides=10)
    for y in (DECK+.32, DECK+1.15, DECK+2.0):
        cone((CENTRE,y,z),.265,.055,.265,IRON,finish="plain",sides=10)
    for y,extent in ((top-1.15,2.55),(top-2.55,2.25),(top-3.95,1.80)):
        beam((CENTRE-extent,y,z),(CENTRE+extent,y,z),.085,WOOD)
    for side in (-1,1):
        for dz in (-.95,.95):
            beam((CENTRE,top-.3,z),(CENTRE+side*2.15,DECK+.25,z+dz),.023,ROPE,"plain")
        for t in (.26,.43,.60,.77):
            beam((CENTRE+side*2.15*t,top-.3+(DECK+.25-(top-.3))*t,z-.95*t),
                 (CENTRE+side*2.15*t,top-.3+(DECK+.25-(top-.3))*t,z+.95*t),.018,ROPE,"plain")
    beam((CENTRE,top-.3,z),(CENTRE,DECK+.3,-9.2 if z<0 else 8.7),.024,ROPE,"plain")

# The lower transverse landing is fitted to candidate source height/envelope
# measurements.  It is split around the hull, never a slab through the vessel.
slab(-9.15,-8.00,.1,4.05,-4.07)
ramp("x",2.075,3.95,-8.00,-4.07,-7.00,LOWER)
slab(-7.00,-5.38,.1,4.05,LOWER)
slab(-.52,5.42,.1,4.05,LOWER)

# Two independent native access ramps connect the lower wings to openings in
# the upper rail.  Neither ramp nor the precise connection is source evidence.
for x in (-6.20,.55):
    ramp("z",x,1.40,1.70,LOWER,7.70,DECK)
slab(-6.90,-4.00,7.60,8.75,DECK)
slab(-1.90,1.25,7.60,8.75,DECK)

# Footings/piles below the pier and ramp; heads stay below walk surfaces.
for x,top in [(-8.75,-4.07),(-7.65,-4.22),(-5.58,LOWER),(.0,LOWER),(2.75,LOWER),(5.18,LOWER)]:
    for z in (.30,3.85):
        bottom=-9.2
        box((x,(top+bottom)/2-.12,z),(.28,top-bottom-.24,.28),WOOD,solid=True)
        box((x,bottom+.08,z),(.60,.16,.60),IRON,finish="plain")
for x in (-6.20,.55):
    for z in (4.5,6.5):
        top=LOWER+(DECK-LOWER)*(z-1.70)/6-.18
        for edge in (-.73,.73):
            bottom=-7.6
            box((x+edge,(top+bottom)/2,z),(.16,top-bottom,.16),WOOD,solid=True)
    for edge in (-.70,.70):
        beam((x+edge,LOWER-.25,1.70),(x+edge,DECK-.25,7.70),.09,WOOD)

# Timber framing, pier edge rails and large diagonal braces.  The aft-edge
# rails are split at the access ramps; the platforms remain physically open.
for x0,x1 in [(-9.15,-5.38),(-.52,5.42)]:
    for z in (.1,4.05):
        beam((x0,LOWER-.20,z),(x1,LOWER-.20,z),.13,WOOD)
for x0,x1 in [(-9.15,-7.15),(1.42,5.42)]:
    box(((x0+x1)/2,LOWER+.58,3.98),(x1-x0,.13,.13),WOOD,solid=True,material="rail")
    for x in (x0+.12,x1-.12):
        box((x,LOWER+.32,3.98),(.13,.64,.13),WOOD,solid=True,material="rail")
for x in (-8.75,-5.58,.0,5.18):
    beam((x,-8.6,.30),(x,LOWER-.25,2.0),.10,WOOD)
    beam((x,-8.6,3.85),(x,LOWER-.25,2.0),.10,WOOD)

# Small procedural deck furnishings, positioned away from the flag and access.
for x,z in [(-4.30,5.3),(-4.23,5.9),(-1.58,5.25)]:
    cone((x,DECK,z),.23,.58,.21,WOOD,sides=10)
    for y in (DECK+.10,DECK+.42):
        cone((x,y,z),.235,.045,.235,IRON,finish="plain",sides=10)

routes += [
    [-2.95,DECK,-9.6], [-2.95,DECK,-9.35], [-2.95,DECK,-8.2],
    [-2.2,DECK,-7.6], [-3.8,DECK,-5.2], [-4.15,DECK,-4.5],
    [-4.15,DECK,-1.42], [-4.15,DECK,3.31], [-4.15,DECK,7.70],
    [-6.20,DECK,7.70], [-6.20,LOWER,1.70], [-6.20,LOWER,.80],
    [-7.00,LOWER,.80], [-8.00,-4.07,.80], [-8.55,-4.07,.80],
    [-8.55,-4.07,2.075],
    [-1.75,DECK,7.70], [.55,DECK,7.70], [.55,LOWER,1.70],
    [3.00,LOWER,2.075],
]
visual={"id":"saltwake:quarry_ship_major", "parts":parts,
        "surfaces":surfaces, "route_points":routes}
OUTPUT.write_text(json.dumps({"schema":1,"visuals":[visual]},indent=2)+"\n",encoding="utf-8")
print(f"Wrote {OUTPUT}: {len(parts)} parts, {len(surfaces)} ramp surfaces, {len(routes)} route points")
