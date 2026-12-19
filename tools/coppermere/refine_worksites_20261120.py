"""Apply the 2026-11-20 worksite detail pass to the recorded baseline.

The input is the untouched worksites/uppers pair saved before this pass.
All runtime art remains editable primitives; research images are not imported.
"""
import argparse
import copy
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEST = ROOT / 'src/modes/coppermere/content'
WOOD = [.25, .19, .13]
IRON = [.19, .20, .18]
GLASS = [.56, .70, .69]


def box(center, size, color=WOOD, finish='boards', **extra):
    return dict(primitive='box', center=center, size=size, color=color, finish=finish, **extra)


def beam(a, b, radius=.10, color=WOOD):
    return dict(primitive='beam', center=a, end=b, size=[radius, .01, .01],
                color=color, finish='boards', sides=6)


def split_wall(part, across, opening, width, center_y, height):
    """Partition an existing physical wall around one matching window."""
    low = part['center'][across] - part['size'][across] / 2
    high = part['center'][across] + part['size'][across] / 2
    bottom = part['center'][1] - part['size'][1] / 2
    top = part['center'][1] + part['size'][1] / 2
    left, right = opening - width / 2, opening + width / 2
    sill, lintel = center_y - height / 2, center_y + height / 2
    assert low < left < right < high and bottom < sill < lintel < top
    result = []
    for a, b, c, d in [(low, high, bottom, sill), (low, high, lintel, top),
                       (low, left, sill, lintel), (right, high, sill, lintel)]:
        piece = copy.deepcopy(part)
        piece['center'][across] = (a + b) / 2
        piece['size'][across] = b - a
        piece['center'][1] = (c + d) / 2
        piece['size'][1] = d - c
        result.append(piece)
    return result


def clip_opening(part, across, opening, width, center_y, height):
    """Remove the overlapping piece from one of several visual gable bands."""
    low = part['center'][across] - part['size'][across] / 2
    high = part['center'][across] + part['size'][across] / 2
    bottom = part['center'][1] - part['size'][1] / 2
    top = part['center'][1] + part['size'][1] / 2
    left, right = max(low, opening-width/2), min(high, opening+width/2)
    sill, lintel = max(bottom, center_y-height/2), min(top, center_y+height/2)
    if left >= right or sill >= lintel:
        return [part]
    result=[]
    for a,b,c,d in [(low,high,bottom,sill),(low,high,lintel,top),
                    (low,left,sill,lintel),(right,high,sill,lintel)]:
        if b-a < .002 or d-c < .002:
            continue
        piece=copy.deepcopy(part)
        piece['center'][across]=(a+b)/2;piece['size'][across]=b-a
        piece['center'][1]=(c+d)/2;piece['size'][1]=d-c
        result.append(piece)
    return result


def add_window(v, fixed_axis, fixed, across, along, y, width, height, outward, both=False):
    # The pane is a thin translucent observer surface: the aperture is too
    # short for a standing actor, but sight and missiles can pass through it.
    center = [0., y, 0.]
    center[fixed_axis], center[across] = fixed, along
    size = [0., height, 0.]
    size[fixed_axis], size[across] = .045, width
    v['parts'].append(box(center, size, GLASS, 'plain', opacity=.27))
    for face in ([fixed - outward*.28, fixed + outward*.28] if both else [fixed - outward*.28]):
        for end in [-1, 1]:
            c = center.copy()
            c[fixed_axis], c[across] = face, along + end * width * .5
            s = [.09, height + .24, .09]
            s[across] = .12
            v['parts'].append(box(c, s))
            c = center.copy()
            c[fixed_axis], c[1] = face, y + end * height * .5
            s = [.09, .12, .09]
            s[across] = width + .20
            v['parts'].append(box(c, s))
        for fraction in [-1/3, 0, 1/3]:
            c = center.copy()
            c[fixed_axis], c[across] = face, along + fraction * width
            s = [.07, height, .07]
            s[across] = .055
            v['parts'].append(box(c, s, IRON, 'mineral'))
        c = center.copy()
        c[fixed_axis] = face
        s = [.07, .055, .07]
        s[across] = width
        v['parts'].append(box(c, s, IRON, 'mineral'))
    normal = [0., 0., 0.]
    normal[fixed_axis] = outward
    v.setdefault('lights', []).append(dict(center=center, color=[.70, .80, .93], radius=7.5,
                                           intensity=1.6, flicker=0., daylight_normal=normal))


def cut_windows(v, definitions, remove, clipped=None):
    original = v['parts']
    clipped = clipped or {}
    assert all(original[i]['primitive'] == 'box' and original[i].get('solid') for i in definitions)
    result = []
    for i, part in enumerate(original):
        if i in definitions:
            result.extend(split_wall(part, *definitions[i]))
        elif i in clipped:
            result.extend(clip_opening(part, *clipped[i]))
        elif i not in remove:
            result.append(part)
    v['parts'] = result


def barrel(parts, x, y, z):
    parts.extend([
        dict(primitive='cone', center=[x, y, z], size=[.34, .80, .29], color=[.38,.27,.16],
             finish='boards', sides=10),
        dict(primitive='cone', center=[x, y+.16, z], size=[.345,.06,.34], color=IRON,
             finish='mineral', sides=10),
        dict(primitive='cone', center=[x, y+.60, z], size=[.315,.06,.31], color=IRON,
             finish='mineral', sides=10)])


def farm(v):
    # The shaped roof was visual-only. Add conservative, invisible solid
    # sections around the sloped strips so rain and projectiles meet the roof.
    roof_cover = []
    for i in [124,126,127,128,129,131,133,134,135,136]:
        panel = copy.deepcopy(v['parts'][i])
        slope = panel.pop('rise_z')[0]
        panel.pop('rise_x', None)
        panel['size'][1] += abs(slope) * panel['size'][2] + .06
        panel.update(solid=True, collision_only=True, material='wood')
        roof_cover.append(panel)
    cut_windows(v, {4:(2,.14,2.48,2.15,1.08), 54:(2,.14,2.48,2.15,1.08),
                    5:(0,-5.84,1.43,2.17,.96), 55:(0,5.84,1.43,2.17,.96)},
                {16,17,28,29,47,48,66,67,78,79,97,98},
                {i:(2,0,1.05,4.67,.77) for i in [38,39,40,46,88,89,90,96]})
    for side in [-1, 1]:
        add_window(v, 0, side*7.95, 2, .14, 2.15, 2.48, 1.08, side)
        add_window(v, 2, 5.56, 0, side*5.84, 2.17, 1.43, .96, 1)
        add_window(v, 0, side*7.97, 2, 0, 4.67, 1.05, .77, side)
    p = v['parts']
    p.extend(roof_cover)
    # Loft is overhead storage, not a claimed walkable upper floor. Four
    # barrels correspond to the active legacy attachment family.
    p.append(box([-1.1,3.22,-4.45],[11.8,.18,1.55],[.34,.25,.16]))
    for x in [-6.,-3.6,-1.2,1.2,3.7]:
        p.append(beam([x,3.08,-5.42],[x,3.08,-3.65],.11))
    for x in [-4.6,-3.55,-.7,.7]:
        barrel(p,x,3.32,-4.48)
    for z in [-2.3,1.7]:
        p += [beam([-7.55,3.30,z],[7.55,3.30,z],.14),
              beam([-7.50,3.30,z],[-5.95,4.38,z],.10),
              beam([7.50,3.30,z],[5.95,4.38,z],.10)]


def stable(v):
    # The stone walls previously used the streaky mineral finish, making the
    # inside read as bare rock. Use the existing masonry recipe on both faces.
    for part in v['parts']:
        if part.get('finish') == 'mineral':
            part['finish'] = 'masonry'
    cut_windows(v, {4:(2,.06,1.23,2.48,.73), 34:(2,.06,1.23,2.48,.73)},
                {14,15,44,45,*range(290,304)})
    # The former roof stretch scaled the panes away from their own front
    # frames. Split the upper wall around both panes in one coherent frame.
    parts=[]
    for part in v['parts']:
        if part['primitive']=='box' and part['center']==[0,4.3495,5.04] and part.get('solid'):
            bottom=part['center'][1]-part['size'][1]/2
            top=part['center'][1]+part['size'][1]/2
            sill,lintel=4.05,5.05
            for left,right,low,high in [(-7,7,bottom,sill),(-7,7,lintel,top),
                                        (-7,-2.65,sill,lintel),(-1.39,2.24,sill,lintel),
                                        (3.42,7,sill,lintel)]:
                panel=copy.deepcopy(part)
                panel['center'][0]=(left+right)/2;panel['size'][0]=right-left
                panel['center'][1]=(low+high)/2;panel['size'][1]=high-low
                parts.append(panel)
        else:
            parts.append(part)
    v['parts']=parts
    for side in [-1,1]:
        add_window(v,0,side*6.86,2,.06,2.48,1.23,.73,side)
    add_window(v,2,5.04,0,-2.02,4.55,1.26,1.,1,both=True)
    add_window(v,2,5.04,0,2.83,4.55,1.18,1.,1,both=True)
    p=v['parts']
    for side in [-1,1]:
        # Bridge the shallow opening left between the old room wall and the
        # enlarged upper roof envelope; do not cover either gable window.
        p.append(box([side*6.86,4.08,0],[.34,.72,10.0],[.55,.53,.45],
                     'masonry',solid=True,material='stone'))
    for z in [-3.55, 2.85]:
        p += [beam([-6.5,3.48,z],[6.5,3.48,z],.15),
              beam([-6.45,3.48,z],[-5.05,4.45,z],.11),
              beam([6.45,3.48,z],[5.05,4.45,z],.11)]
    # Interior framing sits on the existing wall and stall boundaries; it
    # leaves the windows and central aisle clear.
    for side in [-1,1]:
        x=side*6.64
        for z in [-4.35,-2.15,2.10,4.35]:
            p.append(box([x,1.75,z],[.18,3.4,.18]))
        for z0,z1 in [(-4.25,-2.25),(2.2,4.25)]:
            p.append(beam([x,.45,z0],[x,3.30,z1],.09))
        p.append(beam([x,3.30,-4.5],[x,3.30,4.5],.10))
        # A narrow storage ledge leaves the aisle and window openings open.
        # Like the reference storage loft, it is scenery rather than a floor.
        p.append(box([side*5.77,3.16,-1.38],[1.45,.18,5.45],[.34,.25,.16]))
        for z in [-3.45,-1.85,1.0]:
            p.append(beam([side*5.0,3.08,z],[side*6.53,3.08,z],.09))
        barrel(p,side*5.83,3.27,-3.45)
        p.append(box([side*5.82,3.57,1.0],[.92,.54,.82],[.59,.48,.26],'boards'))
        p.append(box([side*5.82,.08,-2.95],[1.48,.13,1.05],[.55,.45,.25],'boards'))
    # Two wall torches are the active legacy stable attachments. Their exact
    # positions are adapted to the retained compact room.
    for side in [-1,1]:
        x=side*6.58
        p += [beam([x,2.1,-2.8],[x-side*.16,2.42,-2.8],.07),
              dict(primitive='flame',center=[x-side*.16,2.38,-2.8],size=[.22,.40,.22],
                   color=[1,.56,.18],motion=6,opacity=.85)]
        v.setdefault('lights',[]).append(dict(center=[x-side*.16,2.55,-2.8], color=[1,.60,.28],
                                             radius=6., intensity=.38, flicker=.12, emitter='torch'))


def forge(v):
    # The overlapping gable bands must meet the curved roof from inside too.
    # A small overlap closes the thin sky slits without filling the windows.
    for i in [*range(255,266), *range(269,280)]:
        v['parts'][i]['size'][1] += .16
        v['parts'][i]['size'][2] += .12
    cut_windows(v, {14:(2,-2.67,1.47,2.06,.75), 37:(2,-2.67,1.47,2.06,.75),
                    15:(0,-3.62,1.47,1.83,.77), 38:(0,3.62,1.47,1.83,.77)},
                {23,24,30,31,46,47,53,54})
    for side in [-1,1]:
        add_window(v,0,side*9.21,2,-2.67,2.06,1.47,.75,side)
        add_window(v,2,6.47,0,side*3.62,1.83,1.47,.77,1)
    p=v['parts']
    for z in [-4.9, .1, 4.8]:
        p += [beam([-8.85,3.54,z],[8.85,3.54,z],.14),
              beam([-8.8,3.54,z],[-7.4,4.35,z],.10),
              beam([8.8,3.54,z],[7.4,4.35,z],.10)]
    # Iron fireboxes on the inside faces, inspired by the later artist views;
    # the original compact room, hearth and active weapon fixtures are retained.
    for side in [-1,1]:
        x=side*8.94
        p.append(box([x,1.8,1.0],[.055,2.15,2.75],[.16,.13,.11],'mineral'))
        for z in [-.03,.49,1.01,1.53,2.05]:
            p.append(box([x-side*.045,1.72,z],[.035,.72,.20],[.93,.37,.065],'plain'))
        for z in [-.35,2.35]:
            p.append(beam([x-side*.06,.82,z],[x-side*.06,2.77,z],.075,[.27,.24,.20]))
        p.append(beam([x-side*.06,2.77,-.35],[x-side*.06,2.77,2.35],.075,[.27,.24,.20]))


def mill(v):
    # The reference saw house has a clear rear arch, not an uninterrupted
    # plank wall. Split the native wall and its low trim around the opening.
    for i in [13,14,18]:
        v['parts'][i]['finish']='masonry'
        v['parts'][i]['color']=[.42,.41,.36]
    # Stone working floor with the original raised wooden saw platform. The
    # long dark strips belonged to the old all-board floor.
    v['parts'][1].update(color=[.43,.41,.36],finish='masonry')
    for surface in v.get('surfaces',[]):
        surface['material']='stone'
    cut_windows(v, {}, {55,*range(178,184)}, {13:(0,0,3.6,2.10,2.60),
                               58:(0,0,3.6,2.10,2.60)})
    p=v['parts']
    # Close the daylight slit between the rear masonry and roof; the arch
    # below stays open and remains the actual traversable doorway.
    p.append(box([0,4.06,-6.77],[20.31,1.12,.31],[.42,.41,.36],
                 'masonry',solid=True,material='stone'))
    for side in [-1,1]:
        p.append(box([side*10.08,4.10,-4.51],[.35,.95,4.54],[.42,.41,.36],
                     'masonry',solid=True,material='stone'))
    for side in [-1,1]:
        p.append(box([side*1.86,2.12,-6.94],[.20,2.7,.20]))
        p.append(beam([side*1.86,3.0,-6.94],[side*.95,3.42,-6.94],.13))
    p.append(beam([-.95,3.42,-6.94],[.95,3.42,-6.94],.13))
    for z in [-5.,-1.,3.]:
        p += [beam([-9.7,3.72,z],[9.7,3.72,z],.16),
              beam([-9.7,3.72,z],[-8.1,4.45,z],.11),
              beam([9.7,3.72,z],[8.1,4.45,z],.11)]
    # The surveyed active Mill set includes hanging lanterns, lumber piles,
    # crates and barrels. Keep the central saw approach and deck clear.
    for x,z in [(-8.4,-5.35),(8.4,-5.35)]:
        floor=.095-.145*z
        for j in range(3):
            p.append(beam([x-.75,floor+.22+j*.31,z],[x+.75,floor+.22+j*.31,z],.17,
                          [.39,.27,.16]))
    for x in [-4.7,4.7]:
        p += [beam([x,3.62,-3.7],[x,2.85,-3.7],.025,IRON),
              dict(primitive='cone',center=[x,2.55,-3.7],size=[.17,.30,.13],
                   color=[.82,.58,.25],finish='mineral',sides=8)]
        v.setdefault('lights',[]).append(dict(center=[x,2.7,-3.7],color=[1.,.72,.40],
                                             radius=6.,intensity=.31,flicker=.04,emitter='lantern'))


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--baseline',type=Path,required=True)
    parser.add_argument('--destination',type=Path,default=DEST)
    args=parser.parse_args()
    docs={name:json.loads((args.baseline/(name+'.json')).read_text(encoding='utf-8'))
          for name in ['worksites','uppers']}
    changes={'coppermere:farmhouse':farm,'coppermere:stable':stable,
             'coppermere:forge':forge,'coppermere:mill':mill}
    for v in docs['worksites']['visuals']:
        if v['id'] in changes:
            changes[v['id']](v)
            assert len(v['parts']) <= 640 and len(v.get('lights',[])) <= 8
            print(v['id'],len(v['parts']),'parts,',len(v.get('lights',[])),'lights')
    for v in docs['uppers']['visuals']:
        if v['id']=='coppermere:forge_stack_upper':
            # The old 14.7 m straight pipe sat on top of the already bent
            # legacy flue. A short broad cap keeps that bend and avoids adding
            # a second chimney's height.
            v['parts']=[dict(primitive='cone',center=[0,0,0],size=[1.12,.65,1.05],
                             color=[.34,.29,.23],finish='mineral',sides=12,
                             solid=True,material='stone'),
                        dict(primitive='cone',center=[0,.63,0],size=[1.05,.38,1.40],
                             color=[.34,.31,.24],finish='mineral',sides=12),
                        dict(primitive='cone',center=[0,.98,0],size=[1.42,.30,1.36],
                             color=[.22,.23,.19],finish='mineral',sides=12)]
    for name,doc in docs.items():
        (args.destination/(name+'.json')).write_text(json.dumps(doc,indent=2)+'\n',encoding='utf-8')


if __name__=='__main__':
    main()
