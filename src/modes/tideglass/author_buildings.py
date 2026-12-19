"""Editable Gilnean roof and room proportions, independently authored primitives.

The 70783 portal/floor measurements set the low rooms. Roof envelopes and
textureless collision helpers must never set the occupied ground-floor size.
"""
import copy
import math
from author_fit import values

FIT = values()
STONE = [.29, .32, .30]
PLASTER = [.50, .49, .39]
TIMBER = [.145, .115, .08]
WOOD = [.30, .23, .145]
SLATE = [.115, .185, .185]
IRON = [.10, .135, .135]
GLASS = [.94, .57, .22]


def part(kind, at, size, color, **kw):
    return dict(primitive=kind, center=list(at), size=list(size), color=list(color), **kw)


def box(at, size, color=WOOD, solid=False, **kw):
    return part('box', at, size, color, solid=solid, finish=kw.pop('finish', 'boards'), **kw)


def beam(a, b, radius=.10, color=TIMBER):
    return part('beam', a, [radius, .01, .01], color, end=list(b), finish='boards')


def face(a, b, c, color=SLATE, finish='slate'):
    return part('triangle', a, [.01, .01, .01], color, end=list(b), tip=list(c), finish=finish)


def soffit(parts, outer, inner, y, center=(0.,0.), inner_center=None):
    """Closed underside from the projecting eave back into its carrier wall."""
    x,z=center;ix,iz=inner_center or center;w,d=outer;iw,id=inner
    outside=[[x-w/2,y,z-d/2],[x+w/2,y,z-d/2],[x+w/2,y,z+d/2],[x-w/2,y,z+d/2]]
    inside=[[ix-iw/2,y,iz-id/2],[ix+iw/2,y,iz-id/2],[ix+iw/2,y,iz+id/2],[ix-iw/2,y,iz+id/2]]
    for i in range(4):
        j=(i+1)%4
        parts.extend([face(outside[i],outside[j],inside[j],TIMBER,'boards'),
                      face(outside[i],inside[j],inside[i],TIMBER,'boards')])


def hip(parts, levels, center=(0., 0.), collision=True, room=None, lined=True):
    """Four swept eaves; levels are (height, full width, full depth)."""
    x, z = center
    rings = [[[x-w/2, y, z-d/2], [x+w/2, y, z-d/2],
              [x+w/2, y, z+d/2], [x-w/2, y, z+d/2]] for y, w, d in levels]
    for low, high in zip(rings, rings[1:]):
        for i in range(4):
            j = (i+1) % 4
            parts.extend([face(low[i], low[j], high[j]), face(low[i], high[j], high[i])])
            if lined:
                lining=lambda p:[p[0],p[1]-.08,p[2]]
                parts.extend([face(lining(low[i]),lining(high[j]),lining(low[j]),TIMBER,'boards'),
                              face(lining(low[i]),lining(high[i]),lining(high[j]),TIMBER,'boards')])
    for ring in (rings[0], rings[-1]):
        for i in range(4):
            parts.append(beam(ring[i], ring[(i+1) % 4], .09, WOOD))
    bottom,width,depth=levels[0]
    for i in range(4):
        j=(i+1)%4;a,b=rings[0][i],rings[0][j]
        c,d=[b[0],bottom-.22,b[2]],[a[0],bottom-.22,a[2]]
        parts.extend([face(a,b,c,TIMBER,'boards'),face(a,c,d,TIMBER,'boards')])
    # Every roof is capped and its eave returns to an explicit wall footprint.
    # A skirt and a high roof are not two disconnected membranes.
    soffit(parts,(width,depth),room or (width*.72,depth*.72),bottom-.18,center)
    top,tw,td=levels[-1]
    parts.append(box([x,top-.10,z],[tw,.20,td],TIMBER))
    if collision:
        for (a, w, d), (b, ww, dd) in zip(levels, levels[1:]):
            parts.append(box([x, (a+b)/2, z], [min(w, ww), b-a, min(d, dd)],
                             TIMBER, True, collision_only=True))


def window(parts, x, y, z, width=1.3, height=1.8, side=False):
    size = [.075, height, width] if side else [width, height, .075]
    parts.append(box([x, y, z], size, GLASS, True, opacity=.40, finish='plain'))
    def point(u,v,forward=.06):return [x+forward,y+v,z+u] if side else [x+u,y+v,z+forward]
    outline=[(-.5,-.5),(-.5,.10),(-.32,.38),(0.,.58),(.32,.38),(.5,.10),(.5,-.5)]
    for a,b in zip(outline,outline[1:]):parts.append(beam(point(a[0]*width,a[1]*height),point(b[0]*width,b[1]*height),.10,TIMBER))
    # Pointed lead tracery and warm ochre panes, as seen in the cottage footage.
    for a,b in [((-.5,-.5),(.5,-.5)),((-.36,-.35),(0.,.35)),((0.,.35),(.36,-.35)),
                ((0.,.35),(0.,-.5)),((-.5,-.05),(-.18,-.05)),((.18,-.05),(.5,-.05))]:
        parts.append(beam(point(a[0]*width,a[1]*height,.08),point(b[0]*width,b[1]*height,.08),.055,IRON))
    for sign in [-1,1]:
        parts.append(face(point(sign*width*.5,height*.5),point(sign*width*.5,height*.1),point(0.,height*.58),TIMBER,'boards'))
    sill = [.48, .18, width+.7] if side else [width+.7, .18, .48]
    parts.append(box([x, y-height/2-.2, z], sill, STONE, True, finish='masonry'))


def small_house(kind):
    a = kind == 'cottage'
    w = FIT['house_a_width' if a else 'house_e_width']
    d = FIT['house_a_depth' if a else 'house_e_depth']
    eaves = 4.25 if a else 4.20
    front, door = d/2, 2.15
    parts = [box([0, -.21, 0], [w, .45, d], STONE, True, walkable=True, finish='masonry'),
             box([0, -1.0, 0], [w+.45, 1.6, d+.45], STONE, True, finish='masonry')]

    def wall(length, position, side, holes):
        xs = sorted(set([-length/2, length/2]+[v for h in holes for v in h[:2]]))
        ys = sorted(set([0., eaves]+[v for h in holes for v in h[2:]]))
        for lo, hi in zip(xs, xs[1:]):
            for bottom, top in zip(ys, ys[1:]):
                middle, y = (lo+hi)/2, (bottom+top)/2
                if any(h[0]<middle<h[1] and h[2]<y<h[3] for h in holes):
                    continue
                at = [position, y, middle] if side else [middle, y, position]
                size = [.38, top-bottom, hi-lo] if side else [hi-lo, top-bottom, .38]
                parts.append(box(at, size, PLASTER, True, finish='plain'))

    door_half, door_top = 1.18, 3.24
    wall(w, front, False, [(-3.7, -2.3, 1.3, 3.1), (door-door_half, door+door_half, 0., door_top)])
    wall(w, -front, False, [(x-.7, x+.7, 1.3, 3.1) for x in [-2.7, 2.7]])
    for side in [-1, 1]:
        wall(d, side*w/2, True, [(z-.7, z+.7, 1.3, 3.1) for z in [-d*.25, d*.25]])
        for z in [-d/2, -d*.25, d*.25, d/2]:
            parts.append(box([side*(w/2+.08), eaves/2, z], [.25, eaves+.15, .26], TIMBER))
        for y in [.45, 3.6, eaves]:
            parts.append(box([side*(w/2+.10), y, 0], [.25, .20, d+.6], TIMBER))
        for z in [-d*.25, d*.25]:
            window(parts, side*(w/2+.22), 2.2, z, 1.4, 1.8, True)
        for z in [-d*.37, 0, d*.37]:
            parts.append(beam([side*(w/2+.24), .7, z-.7], [side*(w/2+.24), 3.4, z+.7], .09))
    for z in [-front-.2, front+.2]:
        for x in [-w/2, -1., w/2]:
            if z>0 and abs(x-door)<door_half+.25:
                continue
            parts.append(box([x, eaves/2, z], [.25, eaves+.15, .26], TIMBER))
        for lo, hi in ([(-w/2, door-door_half), (door+door_half, w/2)] if z>0 else [(-w/2, w/2)]):
            parts.append(box([(lo+hi)/2, .45, z], [hi-lo, .22, .26], TIMBER))
        parts.append(box([0, eaves, z], [w+.5, .27, .35], TIMBER))
    window(parts, -3., 2.2, front+.22, 1.4, 1.8)
    for x in [-2.7, 2.7]:
        window(parts, x, 2.2, -front-.22, 1.4, 1.8)
    for x in [door-door_half-.14, door+door_half+.14]:
        parts.append(box([x, 1.65, front+.25], [.24, 3.55, .50], WOOD, True))
    parts.append(box([door, door_top+.12, front+.25], [2.95, .30, .55], WOOD, True))
    hip(parts, [(3.55, 4.4, 2.8), (3.8, 3.5, 2.35), (4.65, 2.0, 1.0)], (door, front+.35), False,lined=False)

    # Source low rooms are about four metres high. The broad projecting
    # roof skirt and narrow upper body account for the apparent tall house.
    if a:
        hip(parts, [(4.0, 15.1, 18.2), (4.55, 13.3, 16.0), (8.8, 8.6, 10.0), (10.1, 7.3, 8.0)],room=(w-.1,d-.1))
        hip(parts, [(10.0, 9.5, 10.4), (10.5, 8.3, 8.9), (14.4, 5.0, 5.8)],lined=False)
        parts.append(box([0, 16.1, 0], [4.3, 3.6, 4.6], PLASTER, True, finish='plain'))
        hip(parts, [(17.7, 7.7, 8.0), (18.3, 6.6, 6.9), (20.,4.9,5.2),(24.4,.35,.40)],room=(4.2,4.5),lined=False)
        parts.extend([part('cone', [0, 19.2, 0], [3.65, 5.9, .2], SLATE, sides=4, solid=True, collision_only=True,finish='slate'),
                      part('cone', [0, 24.2, 0], [.19, 3.2, .01], IRON, sides=6)])
        for z in [-2.36, 2.36]:
            window(parts, 0, 16.1, z, 1.4, 1.75)
        chimney_top = 24.2
    else:
        hip(parts, [(4.0, 15.3, 18.2), (4.6, 13.2, 16.2), (11.8, 7.0, 8.4), (14.8, 4.1, 4.8)],room=(w-.1,d-.1))
        hip(parts, [(14.55, 5.2, 5.7), (15.15, 4.7, 5.1), (15.65, 3.8, 4.2)],lined=False)
        for x in [-2.25, 2.25]:
            parts.append(beam([x, 15.1, -2.4], [x, 16.3, -2.65], .11, IRON))
        chimney_top = 29.11075*.72-FIT['house_e_floor']
    # Low, recessed dormers replace the duplicate miniature towers.
    for side in [-1, 1]:
        z = side*(d/2+.35)
        parts.append(box([0, 6.0, z], [2.6, 2.7, .8], PLASTER, True, finish='plain'))
        hip(parts, [(7.2, 3.6, 2.6), (8.4, .3, .5)], (0, z),lined=False)
        window(parts, 0, 6.0, z+side*.46, 1.2, 1.65)
    # The flue is borne by the actual hearth, rather than ending in midair
    # elsewhere in the room. Keep the measured stack height and roof tiers.
    parts.extend([box([-3.3, (chimney_top+2.25)/2, -front+.9], [1.0, chimney_top-2.25, 1.15], STONE, True, finish='masonry'),
                  box([-3.3, min(19.7, chimney_top-.3), -front+.9], [1.45, .5, 1.6], STONE, True, finish='masonry'),
                  box([-3.3, .8, -front+.9], [2.8, 1.6, 1.6], STONE, True, finish='masonry')])
    # The high cottage stack is one bounded primitive, including its cap.
    if chimney_top>20:
        parts[-2]['center'][1]=chimney_top-.3
    stairs = []
    for i in range(8):
        z = front+4.4-(i+.5)*3.75/8
        y = -.85+.875*(i+1)/8
        parts.append(box([door, y-.12, z], [3.15, .24, 3.75/8+.02], STONE, finish='masonry', material='stairs'))
    stairs.append(dict(center=[door, -.4125, front+2.525], size=[3.15, .04, 3.79], rise_z=-.875/3.75, material='stairs'))
    return dict(id='tideglass:'+kind, parts=parts, surfaces=stairs,
                interiors=[dict(center=[0, 2.05, 0], size=[w-.45, 4.15, d-.45])],
                lights=[dict(center=[-3.3, 2., -front+1.5], color=GLASS, radius=7, intensity=.6, flicker=.1, emitter='lantern')],
                material='stone')


def polish(visuals):
    for i, recipe in enumerate(visuals):
        if recipe['id'] in ('tideglass:cottage', 'tideglass:house_e'):
            visuals[i] = small_house(recipe['id'].split(':')[1])
        elif recipe['id'] == 'tideglass:house_c_roof':
            # Keep the measured apex, room and support heights. Sweep the
            # eaves and add the longitudinal dormers from the large-house fit.
            base, h, zc, length = -3.9, 13.8, 2.4, 20.4
            parts = []
            profile = [(9.35, base+.3), (7.5, base+1.0), (4.3, base+7.0), (0., base+h)]
            for sign in [-1, 1]:
                for (x0, y0), (x1, y1) in zip(profile, profile[1:]):
                    a, b = [sign*x0, y0, zc-length/2], [sign*x0, y0, zc+length/2]
                    c, d = [sign*x1, y1, zc+length/2], [sign*x1, y1, zc-length/2]
                    parts.extend([face(a, b, c), face(a, c, d)])
                    shift=lambda p:[p[0],p[1]-.09,p[2]]
                    parts.extend([face(shift(a),shift(c),shift(b),TIMBER,'boards'),face(shift(a),shift(d),shift(c),TIMBER,'boards')])
                    parts.append(box([sign*(x0+x1)/2, (y0+y1)/2, zc],
                                     [x0-x1+.02, abs(y1-y0)+.20, length], TIMBER, True, collision_only=True))
                parts.append(beam([sign*9.35, base+.32, zc-length/2], [sign*9.35, base+.32, zc+length/2], .15, WOOD))
            for z in [zc-length/2, zc+length/2]:
                for sign in [-1, 1]:
                    for (x0, y0), (x1, y1) in zip(profile, profile[1:]):
                        parts.extend([face([0, base, z], [sign*x0, y0, z], [sign*x1, y1, z], PLASTER, 'masonry'),
                                      beam([sign*x0, y0, z], [sign*x1, y1, z], .15, TIMBER)])
                parts.append(beam([-8.7, -.9, z], [8.7, -.9, z], .13, TIMBER))
            soffit(parts,(18.7,20.4),(FIT['house_c_width']-.1,FIT['house_c_depth']-.1),base-.12,
                   (0.,zc),(0.,FIT['house_c_body_z']))
            # The swept edge starts 0.30 m above the gable base. A soffit
            # alone closes downward rays but leaves a horizontal daylight
            # slit above it; continuous fascia closes that entire interval.
            for sign in [-1,1]:
                parts.append(box([sign*9.31,base+.10,zc],[.26,.62,length+.20],TIMBER))
                parts.append(box([0,base+.10,zc+sign*length/2],[18.86,.62,.26],TIMBER))
            # Retain the source-fit chimney, high front window and ornaments.
            parts.extend(copy.deepcopy(p) for p in recipe['parts']
                         if p['primitive'] not in ('triangle',) and
                         (p['primitive'] != 'box' or not p.get('collision_only')) and
                         not (p['primitive']=='beam' and p['center'][1]<8.))
            recipe['parts'] = parts
    # A single native prop carries the large house and its roof. This avoids
    # independent transported frames opening a visible seam at the top storey.
    house=next(v for v in visuals if v['id']=='tideglass:house_c')
    roof=next(v for v in visuals if v['id']=='tideglass:house_c_roof')
    for original in roof['parts']:
        p=copy.deepcopy(original)
        for key in ('center','end','tip'):
            if key in p:p[key][1]+=12.
        house['parts'].append(p)
    for room in roof.get('interiors',[]):
        room=copy.deepcopy(room);room['center'][1]+=12.;house.setdefault('interiors',[]).append(room)
    from author_interiors import polish as polish_interiors
    polish_interiors(visuals)
