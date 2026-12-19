"""Procedural Forsaken-style hull, stern galleries, spars and torn rigging.

Only the measured envelope/level distinctions guide these authored contours.
The original client geometry is never a recipe or a runtime dependency.
"""
import math

WOOD = [.32, .275, .17]
HULL = [.255, .405, .32]
DARK = [.12, .235, .185]
IRON = [.17, .31, .245]
EDGE = [.46, .61, .46]
BRASS = [.55, .435, .235]
BONE = [.76, .79, .60]
CLOTH = [.31, .12, .45]
GLASS = [.55, .28, .67]


def part(kind, at, size, color, **kw):
    return dict(primitive=kind, center=list(at), size=list(size), color=list(color), **kw)


def box(at, size, color=WOOD, **kw):
    return part('box', at, size, color, finish=kw.pop('finish', 'boards'), **kw)


def beam(a, b, r=.10, color=IRON):
    return part('beam', a, [r, .01, .01], color, end=list(b), finish='boards')


def face(a, b, c, color=HULL, finish='plain'):
    return part('triangle', a, [.01, .01, .01], color, end=list(b), tip=list(c), finish=finish)


def taper(t, prow):
    if prow>0:
        return max(.055, 1-t**2.4)
    if prow<0:
        return .14+.86*math.sqrt(max(0., 1-(1-t)**3))
    return 1.


def hull(parts, span, prow):
    # Main-deck beam ~25 source units, keel about 17.5 source units below
    # that deck. The previous shallow, square-ended skin read as a barge.
    rings = []
    ys = [1.25, 0., -2.4, -4.8, -8.4, -12.3]
    radii = [8.35, 9.0, 9.25, 8.6, 5.9, .65]
    for i in range(9):
        z = -span/2+span*i/8
        sheer=4.8*(i/8)**2 if prow>0 else 3.5*(1-i/8)**2 if prow<0 else 0.
        rings.append((z, [r*taper(i/8, prow) for r in radii],
                      [y+sheer*(1-k/(len(ys)-1)) for k,y in enumerate(ys)]))
    for sign in [-1, 1]:
        for i, ((z0, w0, h0), (z1, w1, h1)) in enumerate(zip(rings, rings[1:])):
            for band in range(len(ys)-1):
                if sign>0 and prow==0 and band==0 and abs((z0+z1)/2)<3.5:
                    continue  # Actual side-pier boarding aperture.
                a, b = [sign*w0[band], h0[band], z0], [sign*w1[band], h1[band], z1]
                c, d = [sign*w1[band+1], h1[band+1], z1], [sign*w0[band+1], h0[band+1], z0]
                color = HULL if band<2 else [.20, .32, .255] if band<4 else DARK
                # Two connected side skins are retained by the provenance QA.
                parts.extend([face(a, b, c, color, 'boards'), face(a, c, d, color, 'boards')])
                if band in (1, 3, 4):
                    parts.append(beam(a, b, .18 if band==1 else .12, BRASS if band==1 else IRON))
            for k in range(1, len(ys)-1):
                parts.append(beam([sign*(w0[k]+.15), h0[k], z0],
                                  [sign*(w0[k+1]+.15), h0[k+1], z0], .24, EDGE))
        # Curved iron blades follow the gunwale instead of stick-like spikes.
        for i in [1, 3, 5, 7]:
            z, widths, heights = rings[i]
            x = sign*widths[0]
            lift=heights[0]-ys[0]
            a, b = [x, .9+lift, z-.55], [x+sign*2.3, 5.3+lift, z-1.9]
            c, d = [x+sign*.9, 1.4+lift, z+.8], [x+sign*1.1, 2.3+lift, z-.8]
            parts.extend([face(a, b, d, EDGE), face(b, c, d, IRON), beam(a, b, .10, IRON)])
    if prow:
        z, widths, heights = rings[-1 if prow>0 else 0]
        for sign in [-1, 1]:
            for k in range(1, len(ys)-1):
                a, b = [sign*widths[k], heights[k], z], [sign*widths[k+1], heights[k+1], z]
                parts.append(face(a, b, [0, -12.3, z], DARK))


def sail(parts, top, bottom, width, columns=8, rows=5):
    def point(i,j):
        u=i/columns;t=j/rows;x=(u-.5)*width*(1+.07*math.sin(t*math.pi))
        y=top+(bottom-top)*t
        if j==rows:y+=.45+(.75 if i%3==1 else -.35 if i%3==2 else .10)
        z=.12+1.7*math.sin(math.pi*u)*math.sin(math.pi*t*.9)
        return [x,y,z]
    for j in range(rows):
        for i in range(columns):
            a,b,c,d=point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)
            if j==rows-1 and i in (1,columns-2):continue
            color=[CLOTH[0]+.025*((i+j)%3),CLOTH[1]+.015*(j%2),CLOTH[2]+.03*(i%2)]
            parts.extend([face(a,b,c,color,'weave'),face(a,c,d,color,'weave')])
    for edge in (0,columns):
        for j in range(rows):parts.append(beam(point(edge,j),point(edge,j+1),.07,EDGE))
    for i in range(columns):parts.append(beam(point(i,0),point(i+1,0),.06,BRASS))


def rig():
    parts = [part('cone', [0, 0, 0], [.24, 18.306, .055], IRON, sides=8, finish='boards')]
    for y, span in [(4.6, 23.), (12.8, 16.8), (17.2, 6.8)]:
        parts.extend([beam([-span/2, y, -.1], [span/2, y, .12], .22 if y<10 else .17, EDGE),
                      beam([-span/2, y, -.1], [0, min(18.2, y+4.5), 0], .025, DARK),
                      beam([span/2, y, .12], [0, min(18.2, y+4.5), 0], .025, DARK)])
        parts.extend([beam([-span/2-.7,y-.55,0],[-span/2,y+.8,0],.14,EDGE),
                      beam([span/2+.7,y-.55,0],[span/2,y+.8,0],.14,EDGE)])
    # The visible source identity is broad purple square canvas with green
    # spars, curved bellies and ripped hems, including on the offshore fleet.
    sail(parts,4.4,-9.8,21.6)
    sail(parts,12.6,6.2,15.3,6,4)
    for sign in [-1, 1]:
        for z in [-5.2, 5.2]:
            parts.append(beam([sign*7.4, -17.8, z], [0, 15.4, 0], .035, DARK))
        for step in range(10):
            f = .12+step*.055
            y = -17.8+33.2*f
            x = sign*7.4*(1-f)
            parts.append(beam([x, y, -5.2*(1-f)], [x, y, 5.2*(1-f)], .025, DARK))
    return dict(id='tideglass:ship_rig', parts=parts)


def skull(parts, x, y, z, scale=1.):
    def orb(at,size,color):
        return part('ellipsoid',[x+at[0]*scale,y+at[1]*scale,z+at[2]*scale],
                    [v*scale for v in size],color,sides=10,latitude_bands=6)
    parts.extend([orb([0,0,0],[2.05,1.7,1.05],BONE),orb([0,-1.4,.2],[1.25,.7,.85],BONE)])
    for side in [-1,1]:
        parts.extend([orb([side*.83,-.03,.94],[.57,.65,.24],DARK),
                      orb([side*1.5,-.9,.48],[.5,.66,.52],BONE)])
        path=[[side*1.45,1.1,-.3],[side*2.6,2.2,-.35],[side*3.8,2.8,-.9],
              [side*4.7,2.4,-1.5],[side*5.5,3.7,-2.1]]
        for i,(a,b) in enumerate(zip(path,path[1:])):
            aa=[x+a[0]*scale,y+a[1]*scale,z+a[2]*scale];bb=[x+b[0]*scale,y+b[1]*scale,z+b[2]*scale]
            parts.append(beam(aa,bb,(.46-i*.10)*scale,BONE))
    parts.append(face([x-.32*scale,y-.5*scale,z+1.07*scale],
                      [x+.32*scale,y-.5*scale,z+1.07*scale],[x,y-1.05*scale,z+1.13*scale],DARK))
    for tooth in range(6):
        parts.append(box([x+(tooth-2.5)*.34*scale,y-1.75*scale,z+.95*scale],
                         [.22*scale,.55*scale,.35*scale],BONE,finish='plain'))


def stern(parts):
    # A curved transom gallery and swept metal roof replace the little slate
    # house on the stern. Existing cabin/stair walk planes keep their heights.
    arc = []
    for i in range(9):
        x = -5.9+11.8*i/8
        z = -8.15-1.65*(1-(x/5.9)**2)
        arc.append([x, z])
    for (xa, za), (xb, zb) in zip(arc, arc[1:]):
        a, b, c, d = [xa, 0., za], [xb, 0., zb], [xb, 3.7, zb], [xa, 3.7, za]
        parts.extend([face(a, b, c, HULL), face(a, c, d, HULL),
                      beam([xa, 3.7, za], [xb, 3.7, zb], .16, EDGE),
                      beam([xa, .2, za], [xb, .2, zb], .13, IRON)])
    for x in [-4.5, -2.25, 0., 2.25, 4.5]:
        z = -8.15-1.65*(1-(x/5.9)**2)-.045
        parts.append(box([x, 1.8, z], [1.35, 1.85, .08], GLASS, solid=True, opacity=.38, finish='plain'))
        peak = [x, 3.2, z-.02]
        parts.extend([face([x-.675, 2.725, z], [x+.675, 2.725, z], peak, GLASS),
                      beam([x-.77, .85, z-.03], [x-.77, 2.75, z-.03], .09, IRON),
                      beam([x+.77, .85, z-.03], [x+.77, 2.75, z-.03], .09, IRON),
                      beam([x-.77, 2.75, z-.03], peak, .09, IRON),
                      beam([x+.77, 2.75, z-.03], peak, .09, IRON)])
    for sign in [-1, 1]:
        for z in [-8., -5., -2.]:
            x = sign*6.
            parts.extend([beam([x, .4, z], [sign*6.8, 4.8, z-.8], .18, IRON),
                          face([x, 3.65, z+1.2], [sign*8.2, 7.9, z-1.7], [sign*6.8, 4.4, z-1.], EDGE),
                          face([x, 3.65, z+1.2], [sign*6.8, 4.4, z-1.], [x, 3.65, z-1.2], IRON)])
    # Swept green gallery crown, carried by the arched transom and panels.
    for sign in [-1, 1]:
        profile=[(4.3,5.35),(3.1,6.45),(1.0,7.5),(0.,7.3)]
        for (x0,y0),(x1,y1) in zip(profile,profile[1:]):
            a, b = [sign*x0, y0, -8.8], [sign*x0, y0, -4.3]
            c, d = [sign*x1, y1, -4.3], [sign*x1, y1, -8.8]
            parts.extend([face(a, b, c, IRON), face(a, c, d, IRON),beam(a,d,.12,EDGE)])
        parts.append(beam([sign*3.7, 5.8, -8.8], [sign*3.7, 5.8, -4.3], .15, EDGE))
        # Actual panelled wheelhouse sides support the canopy and leave its
        # forward doorway open. The old cuboid/slate house is not exposed.
        a,b=[sign*3.1,3.78,-8.4],[sign*3.1,3.78,-4.6]
        c,d=[sign*3.1,5.9,-4.6],[sign*3.1,5.9,-8.4]
        parts.extend([face(a,b,c,HULL),face(a,c,d,HULL),
                      beam(a,d,.11,EDGE),beam(b,c,.11,EDGE)])
    parts.extend([face([-3.1,3.78,-8.4],[3.1,3.78,-8.4],[3.1,5.9,-8.4],HULL),
                  face([-3.1,3.78,-8.4],[3.1,5.9,-8.4],[-3.1,5.9,-8.4],HULL)])
    for z in [-9.1, -4.15]:
        parts.extend([beam([-3.7, 5.8, z], [0, 8., z], .13, EDGE),
                      beam([3.7, 5.8, z], [0, 8., z], .13, EDGE),
                      beam([0, 8., z], [0, 9.3, z-.6], .12, IRON)])


def polish(visuals):
    for i, recipe in enumerate(visuals):
        family = recipe['id'].split(':')[1]
        if family == 'ship_rig':
            visuals[i] = rig()
            continue
        if family not in ('ship_mid', 'ship_bow', 'ship_stern'):
            continue
        parts = []
        for p in recipe['parts']:
            primitive = p['primitive']
            if primitive=='triangle' and p.get('finish') in ('boards', 'weave'):
                continue
            if family=='ship_stern' and primitive=='roof':
                p = dict(p, collision_only=True)
            if family=='ship_stern' and primitive=='box' and p['center'][1]<0 and p.get('walkable') and p['size'][2]>=23:
                continue
            if primitive=='box' and p.get('finish')=='boards' and p['color']!=[.32, .25, .17]:
                p = dict(p, color=WOOD.copy())
            if family=='ship_stern' and primitive=='box' and p['center'][1]>0 and not p.get('walkable'):
                if not p.get('solid'):
                    continue
                p = dict(p, collision_only=True)
            parts.append(p)
        hull(parts, 28 if family=='ship_mid' else 18 if family=='ship_bow' else 24,
             0 if family=='ship_mid' else 1 if family=='ship_bow' else -1)
        if family=='ship_stern':
            for j in range(8):
                z = -12+(j+.5)*3
                width = 17.5*taper((j+.5)/8, -1)
                parts.extend([box([0, -.22, z], [width, .45, 3.02], WOOD, solid=True, walkable=True),
                              box([0, -5., z], [width*.84, .45, 3.02], WOOD, solid=True, walkable=True)])
            stern(parts)
        if family=='ship_bow':
            skull(parts,0.,5.0,8.6)
            for sign in [-1, 1]:
                parts.extend([face([sign*4.8, .8, 2.], [sign*2.5, 6.3, 7.6], [sign*1.1, 1.5, 8.7], EDGE),
                              beam([sign*4.8, .8, 2.], [sign*2.5, 6.3, 7.6], .15, IRON)])
        recipe['parts'] = parts
