"""Editable project-authored Silvershard reconstruction recipes.

Inputs are numeric survey.json and project-authored powerup recipes. No original
model vertices, textures, sound recordings or research-drive paths enter a pack.
"""
from pathlib import Path
import importlib.util
import json
import math
import random
from author_fidelity import author as author_fidelity, native_yaw
from author_terrain import author_flora

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
RNG=random.Random(727183)
STONE=(.235,.205,.265);DEEP=(.105,.095,.135);SLATE=(.29,.25,.32)
IRON=(.15,.19,.205);DARK=(.065,.085,.095);RUST=(.40,.195,.115)
BRASS=(.62,.43,.19);AGED=(.13,.34,.31);WARM=(1.,.83,.25);COOL=(.36,.73,.82)
WOOD=(.25,.18,.12);OCHRE=(.48,.43,.28);GREEN=(.20,.32,.18)
RECIPES=[]


def part(kind,p,size,color,**kw):
    return dict(primitive=kind,center=[round(x,4) for x in p],size=[round(x,4) for x in size],color=color,**kw)
def box(p,size,c,**kw):return part('box',p,size,c,**kw)
def beam(a,b,r,c,**kw):return part('beam',a,[r,.01,.01],c,end=b,sides=6,**kw)
def cone(p,r,h,top,c,**kw):return part('cone',p,[r,h,top],c,sides=6,**kw)
def rock(p,size,c=STONE,**kw):return part('canopy',p,size,c,sides=6,finish='mineral',**kw)
def tri(a,b,c,ink,**kw):return part('triangle',a,[.01,.01,.01],ink,end=b,tip=c,**kw)
def lamp(p,c=WARM,r=12,gain=1.):return dict(center=p,color=c,radius=min(14,r),intensity=gain,flicker=.035)
def recipe(name,p,**kw):RECIPES.append(dict(id='cinderlock:'+name,parts=p,**kw))
def write_if_changed(path,text):
    if not path.exists() or path.read_text()!=text:path.write_text(text)


def muster_gate():
    # A retained Retail-era starting-room frame shows a rough timber
    # barricade with gaps between the stakes, rather than a metal shutter.
    # Keep the existing continuous pre-match collider: the match owner opens
    # the whole barrier, and the visible gaps do not admit a player early.
    timber=(.30,.285,.265); weathered=(.37,.35,.32)
    p=[box((0,2.6,0),(12.5,5.3,.42),timber,solid=True,collision_only=True)]
    p += [beam((-5.9,1.25,-.02),(5.9,1.42,.03),.20,timber),
          beam((-5.8,3.0,.02),(5.8,3.18,-.03),.23,weathered)]
    for x,top,lean in ((-4.7,4.35,-.15),(-3.15,4.55,.12),(-1.58,4.12,-.08),
                       (0.,4.7,.09),(1.57,4.28,-.12),(3.15,4.5,.10),(4.72,4.1,-.1)):
        p.append(beam((x,.15,-.12),(x+lean,top,-.12),.19,weathered))
        for y in (1.34,3.09):
            p.append(box((x,y,-.34),(.49,.14,.08),DARK))
    recipe('muster_gate',p,material='wood')


def gallery_lining():
    # The source start approaches are enclosed by rough cavern rock. These
    # editable mineral panels close the exposed sides and the far-end roof of
    # each independently supported lower gallery; their boundary follows the
    # existing excavation and timber spans, not imported source mesh.
    p=[box((-4.48,3.15,0),(.36,6.3,4.1),STONE,finish='mineral'),
       box((4.48,3.15,0),(.36,6.3,4.1),STONE,finish='mineral')]
    recipe('gallery_lining',p,material='stone')
    recipe('gallery_roof',[box((0,6.52,0),(9.2,.4,4.1),SLATE,finish='mineral')],material='stone')


def underfloor():
    """Loft our own regular radial survey, with coincident native seam corners.

    Original triangles never enter this generator. Logarithms put independently
    authored patch vertices in each native object's physical tangent frame.
    """
    controls=json.loads((HERE/'survey.json').read_text())
    rings=json.loads((HERE/'detail.json').read_text())['underfloor_sections']
    sectors=len(rings[0])
    L=controls['native_curvature_radius']
    native=lambda p:((195.43924-p[1])*.9144,(747.776062-p[0])*.9144,(p[2]-319.54398)*.9144)
    def dot(a,b):return -a[0]*b[0]+sum(x*y for x,y in zip(a[1:],b[1:]))
    def point(v):
        e,n,h=[x/L for x in v];ce,ch=math.cosh(e),math.cosh(h)
        return (ce*math.cosh(n)*ch,math.sinh(e)*ch,math.sinh(h),ce*math.sinh(n)*ch)
    def midpoint(a,b):
        q=[x+y for x,y in zip(point(a),point(b))];scale=math.sqrt(-dot(q,q));q=[x/scale for x in q]
        ch=math.hypot(1.,q[2]);bx=q[1]/ch
        return (L*math.asinh(bx),L*math.asinh(q[3]/ch/math.hypot(1.,bx)),L*math.asinh(q[2]))
    def local(origin,target):
        p,q=point(origin),point(target);c=max(1.,-dot(p,q));f=L*math.acosh(c)/math.sqrt(max(1e-20,c*c-1))
        v=[(y-x*c)*f for x,y in zip(p,q)];ch=math.cosh(origin[2]/L)
        b=[p[0]/ch,p[1]/ch,0.,p[3]/ch];s=[1.+b[0],b[1],0.,b[3]]
        east=[x+y*b[1]/(1.+b[0]) for x,y in zip((0.,1.,0.,0.),s)]
        north=[x+y*b[3]/(1.+b[0]) for x,y in zip((0.,0.,0.,1.),s)]
        up=(b[0]*p[2],b[1]*p[2],ch,b[3]*p[2])
        return [dot(v,axis) for axis in (east,up,north)]
    bands=[]
    for level in range(len(rings)-1):
        patches=[]
        for i in range(sectors):
            k=(i+1)%sectors
            patches.append([native(rings[level][i]),native(rings[level][k]),native(rings[level+1][k]),native(rings[level+1][i])])
        bands.append(patches)
    # Share adjacent vertical samples in one bounded object where possible.
    # This retains catalog headroom and the native scale/coordinate limits.
    groups=[[bands[level][sector] for sector in range(sectors) for level in range(start,min(start+6,len(bands)))]
            for start in range(0,len(bands),6)]
    bottom=[native(p) for p in rings[0]]
    center=tuple(sum(p[i] for p in bottom)/sectors for i in range(3))
    groups.append([[bottom[i],bottom[(i+1)%sectors],center] for i in range(sectors)])
    lines=['// Procedural loft of regular radial survey controls. No imported topology.',
           'constexpr std::array rock_fixtures{']
    i=0
    while groups:
        patches=groups.pop(0)
        world=[p for patch in patches for p in patch]
        origin=tuple(sum(p[j] for p in world)/len(world) for j in range(3))
        vertices=[local(origin,p) for p in world]
        extent=max(max(local(origin,p)[j] for p in patch)-min(local(origin,p)[j] for p in patch)
                   for patch in patches for j in range(3))
        scale=max(1.,max(abs(x) for p in vertices for x in p)/19.5,extent/29.8)
        if scale>4. or len(patches)>120:
            if len(patches)==1:
                polygon=patches[0]
                if len(polygon)==4:
                    groups[0:0]=[[[polygon[0],polygon[1],polygon[2]]],[[polygon[0],polygon[2],polygon[3]]]]
                else:
                    edge=max(range(3),key=lambda j:-dot(point(polygon[j]),point(polygon[(j+1)%3])))
                    a,b,c=polygon[edge],polygon[(edge+1)%3],polygon[(edge+2)%3];m=midpoint(a,b)
                    groups[0:0]=[[[a,m,c]],[[m,b,c]]]
                continue
            middle=len(patches)//2;groups[0:0]=[patches[:middle],patches[middle:]];continue
        parts=[]
        for patch in patches:
            vertices=[[x/scale for x in local(origin,p)] for p in patch]
            mid=[sum(p[j] for p in vertices)/len(vertices) for j in range(3)]
            for j,a in enumerate(vertices):
                b=vertices[(j+1)%len(vertices)]
                # Editable contrasting ribs and ledges, independent of original
                # texture pixels. The shared ring controls retain closed seams.
                e=sum(p[0] for p in patch)/len(patch)-4.086115
                v=sum(p[1] for p in patch)/len(patch)+3.293061
                sector=int((math.atan2(v,e)+math.pi)*12/math.tau)
                base=((.31,.235,.27),(.41,.32,.30),(.245,.19,.255),(.35,.27,.31))[sector%4]
                ink=[c*(.95,.99,1.03,1.)[j%4] for c in base]
                parts.append(tri(a,b,mid,ink,finish='mineral'))
            lo=[min(p[j] for p in vertices)-.02 for j in range(3)];hi=[max(p[j] for p in vertices)+.02 for j in range(3)]
            parts.append(box([(a+b)/2 for a,b in zip(lo,hi)],[max(.01,b-a) for a,b in zip(lo,hi)],STONE,solid=True,collision_only=True))
        name='underfloor_'+str(i)
        recipe(name,parts,material='stone')
        lines.append('  RockFixture{"'+name+'",{'+','.join(f'{v:.9f}' for v in origin)+'},'+f'{scale:.9f}'+'},')
        i+=1
    lines.append('};')
    write_if_changed(HERE/'rock_placements.inc','\n'.join(lines)+'\n')


def geology():
    for variant in range(4):
        p=[box((1.9,9.,0),(7.,20.,16.),DEEP,solid=True,collision_only=True)]
        vertices=[]
        for row in range(5):
            vertices.append([[RNG.uniform(-1.6,.1),-1+row*5.,-8.+col*5.34] for col in range(4)])
        for row in range(4):
            for col in range(3):
                a,b=vertices[row][col],vertices[row][col+1]
                c,d=vertices[row+1][col],vertices[row+1][col+1]
                ink=(STONE,SLATE,(.28,.21,.30),(.20,.16,.24))[(row+col+variant)%4]
                p += [tri(a,b,c,ink,finish='mineral'),tri(b,d,c,ink,finish='mineral')]
        # Close each actual irregular front edge to the backing. A fixed front
        # X previously left blue wedges between the jittered skin and side cap.
        edges=[vertices[0],vertices[-1],[row[0] for row in vertices],[row[-1] for row in vertices]]
        for edge in edges:
            for a,b in zip(edge,edge[1:]):
                ba,bb=(5.4,a[1],a[2]),(5.4,b[1],b[2])
                p += [tri(a,b,ba,STONE,finish='mineral'),tri(b,bb,ba,STONE,finish='mineral')]
        p += [tri((5.4,-1,-8),(5.4,19,-8),(5.4,-1,8.02),STONE,finish='mineral'),
              tri((5.4,19,-8),(5.4,19,8.02),(5.4,-1,8.02),STONE,finish='mineral')]
        recipe('wall_'+str(variant),p,material='stone')
    for variant in range(2):
        p=[box((0,8.45,0),(25.5,23.1,25.5),DEEP,solid=True,collision_only=True)]
        # The visible skins follow the 18 by 16 m placement grid with a small
        # sealing overlap. The former 27 m skins interpenetrated extensively and
        # produced a rigid, flickering grid from underneath. Conservative
        # collision backing remains unchanged.
        points=[[(x,-1.8 if abs(x)>8.7 or abs(z)>7.8 else -2.25+RNG.uniform(-.7,.4),z)
                 for z in (-7.9,-3.95,0,3.95,7.9)] for x in (-8.8,-4.4,0,4.4,8.8)]
        for i in range(4):
            for j in range(4):
                a,b,c,d=points[i][j],points[i+1][j],points[i][j+1],points[i+1][j+1]
                ink=STONE
                p += [tri(a,b,c,ink,finish='mineral'),tri(b,d,c,ink,finish='mineral')]
        edges=[points[0],points[-1],[row[0] for row in points],[row[-1] for row in points]]
        for edge in edges:
            for a,b in zip(edge,edge[1:]):
                ta,tb=(a[0],20.,a[2]),(b[0],20.,b[2])
                p += [tri(a,b,ta,STONE,finish='mineral'),tri(b,tb,ta,STONE,finish='mineral')]
        for i in range(6):
            p.append(rock((RNG.uniform(-9,9),-1.8,RNG.uniform(-9,9)),(RNG.uniform(1.3,3.2),RNG.uniform(.5,1.4),RNG.uniform(1.2,3.4)),STONE))
        recipe('vault_'+str(variant),p,material='stone')
    # Vertical returns join sampled ceiling levels. Their normals agree with
    # the lower faces; separate solids keep the gaps physical as well as visual.
    p=[box((.3,0,0),(.6,20.,20.),STONE,solid=True,finish='mineral')]
    for j in range(4):
        z=-10.+j*5.;x=RNG.uniform(-.35,.05)
        ink=(STONE,(.25,.22,.28),SLATE,(.24,.21,.28))[j]
        p += [tri((x,-10,z),(x,-10,z+5),(x,10,z),ink,finish='mineral'),
              tri((x,-10,z+5),(x,10,z+5),(x,10,z),ink,finish='mineral')]
    recipe('roof_return',p,material='stone')
    p=[]
    for i in range(7):
        x,z=RNG.uniform(-2.5,2.5),RNG.uniform(-2.1,2.1);h=RNG.uniform(.7,2.5)
        p.append(rock((x,h*.3,z),(RNG.uniform(.5,1.3),h*.6,RNG.uniform(.6,1.3))))
    recipe('rubble',p)
    p=[]
    for i in range(7):
        x,z=RNG.uniform(-2,2),RNG.uniform(-1.8,1.8);h=RNG.uniform(3.4,10.8);r=RNG.uniform(.6,1.5)
        tx,tz=RNG.uniform(-1.7,1.7),RNG.uniform(-1.2,1.2);lower=[];upper=[]
        for j in range(5):
            a=j*math.tau/5+.17*i;lower.append([x+r*math.sin(a),.1,z+r*math.cos(a)])
            upper.append([x+tx*.65+r*.72*math.sin(a),h*.69,z+tz*.65+r*.72*math.cos(a)])
        tip=[x+tx,h,z+tz]
        for j in range(5):
            k=(j+1)%5;ink=[(.045,.06,.095),(.095,.125,.16),(.16,.215,.25),(.07,.085,.12),(.22,.29,.32)][j]
            p += [tri(lower[j],lower[k],upper[j],ink,finish='mineral'),tri(lower[k],upper[k],upper[j],ink,finish='mineral'),tri(upper[j],upper[k],tip,ink,finish='mineral')]
            if j in (1,3):p.append(beam(upper[j],tip,.018,(.48,.61,.66)))
        p.append(cone((x,0,z),r*.68,h*.65,r*.3,(.045,.06,.095),solid=True))
    recipe('crystal',p)


def industry():
    p=[]
    for i in range(8):
        a=i*math.tau/8;b=(i+1)*math.tau/8;x,z=9.5*math.sin(a),9.5*math.cos(a)
        nx,nz=9.5*math.sin(b),9.5*math.cos(b)
        p+=[box((x,8.9,z),(.48,17.8,.48),RUST,solid=True,finish='boards'),
            beam((x,.8,z),(nx,8.8,nz),.13,WOOD),beam((nx,8.8,nz),(x,17.3,z),.13,WOOD)]
        for h in (.3,8.9,17.55):p.append(beam((x,h,z),(nx,h,nz),.22,DARK))
    recipe('shaft_tower',p,material='rail')
    p=[]
    for i in range(8):
        a=i*math.tau/8;b=(i+1)*math.tau/8
        for r,h in ((17.05,-.08),(9.5,4.6),(9.2,10.6)):
            p.append(beam((r*math.sin(a),h,r*math.cos(a)),(r*math.sin(b),h,r*math.cos(b)),.26,RUST))
        p.append(box((8.7*math.sin(a),5.3,8.7*math.cos(a)),(.55,10.6,.55),IRON,solid=True))
        p.append(beam((8.7*math.sin(a),10.5,8.7*math.cos(a)),
                      (9.5*math.sin(a),10.9,9.5*math.cos(a)),.26,BRASS))
        for j in range(9):
            t=j/9;x=8.7*((1-t)*math.sin(a)+t*math.sin(b));z=8.7*((1-t)*math.cos(a)+t*math.cos(b))
            p.append(box((x,2.4,z),(.07,4.4,.07),AGED,solid=True))
        for r0,r1 in ((10.,17.05),):
            p0=(r0*math.sin(a),.11,r0*math.cos(a));p1=(r1*math.sin(a),.11,r1*math.cos(a))
            p2=(r0*math.sin(b),.11,r0*math.cos(b));p3=(r1*math.sin(b),.11,r1*math.cos(b))
            p += [tri(p0,p1,p2,AGED,finish='mineral'),tri(p1,p3,p2,AGED,finish='mineral')]
    recipe('shaft_cage',p,material='rail')
    p=[box((0,-.04,0),(2.78,.10,2.78),(.075,.19,.175),finish='slate')]
    for i in range(-5,6):
        p+=[box((i*.25,.027,0),(.045,.055,2.74),AGED),box((0,.028,i*.25),(2.74,.055,.045),AGED)]
    for x in (-1.36,1.36):p.append(box((x,.07,0),(.11,.15,2.78),IRON))
    for z in (-1.36,1.36):p.append(box((0,.07,z),(2.78,.15,.11),IRON))
    recipe('grate',p,material='rail')
    for index,grade in enumerate((-.4,-.3,-.2,-.1,0,.1,.2,.3,.4)):
        p=[box((0,.04,0),(2.18,.13,.27),WOOD,finish='boards',rise_z=[grade,grade])]
        for x in (-.68,.68):p += [box((x,.13,0),(.13,.13,1.9),DARK,rise_z=[grade,grade]),box((x,.205,0),(.085,.035,1.91),(.46,.43,.39),rise_z=[grade,grade])]
        recipe('rail_'+str(index),p,material='rail')
    p=[box((0,.4,0),(1.7,.27,2.4),DARK),box((0,.9,0),(1.6,.75,2.05),RUST,finish='boards')]
    for s in (-1,1):
        p += [box((s*.85,1.,0),(.12,.7,2.18),IRON),box((0,1.,s*1.08),(1.8,.7,.14),IRON)]
        for z in (-.8,.8):
            for i in range(10):
                a=i*math.tau/10;b=(i+1)*math.tau/10
                p.append(beam((s*.88,.34+.34*math.sin(a),z+.34*math.cos(a)),(s*.88,.34+.34*math.sin(b),z+.34*math.cos(b)),.045,IRON))
            for i in range(6):
                a=i*math.tau/6
                p.append(beam((s*.88,.34,z),(s*.88,.34+.30*math.sin(a),z+.30*math.cos(a)),.035,BRASS))
    for i in range(12):p.append(rock((RNG.uniform(-.63,.63),1.35,RNG.uniform(-.8,.8)),(.3,RNG.uniform(.15,.4),.3),(.30,.31,.36)))
    recipe('ore_car',p)
    # Official upper-rail view: a small cavern rider lifts a keg overhead.
    p=[part('ellipsoid',(0,1.9,0),(.36,.55,.28),(.12,.095,.075),sides=8),
       part('ellipsoid',(0,2.5,.12),(.32,.34,.29),(.16,.125,.09),sides=8),
       part('ellipsoid',(0,2.42,.38),(.23,.15,.16),(.29,.23,.15),sides=8),
       beam((0,1.6,0),(.35,1.1,.35),.12,(.12,.095,.075)),beam((.35,1.1,.35),(.45,1.4,.65),.10,(.12,.095,.075)),
       beam((0,1.6,0),(-.32,1.1,-.25),.12,(.12,.095,.075)),beam((-.32,1.1,-.25),(-.4,1.35,-.6),.10,(.12,.095,.075)),
       beam((0,1.6,-.2),(.38,1.9,-.75),.07,(.12,.095,.075)),beam((.38,1.9,-.75),(.6,2.5,-.8),.05,(.12,.095,.075)),
       beam((0,3.55,-.65),(0,3.55,.65),.77,WOOD,finish='boards')]
    for side in (-1,1):
        p += [beam((side*.3,2.25,0),(side*.5,2.9,.02),.09,(.12,.095,.075)),
              beam((side*.5,2.9,.02),(side*.45,3.2,.1),.085,(.17,.13,.09))]
        for i in range(10):
            a=i*math.tau/10;b=(i+1)*math.tau/10;z=side*.45
            p.append(beam((.79*math.sin(a),3.55+.79*math.cos(a),z),(.79*math.sin(b),3.55+.79*math.cos(b),z),.055,IRON))
    recipe('overhead_rider',p)
    recipe('ring_tick',[box((0,.06,0),(.25,.08,.7),(.96,.96,.96),tint=.95,opacity=.8)])
    p=[box((0,.15,0),(1.1,.3,1.1),DARK),cone((0,.3,0),.18,2.6,.13,IRON)]
    for y in (.6,1.8):p.append(cone((0,y,0),.25,.18,.25,BRASS))
    p+=[box((0,2.55,0),(2.1,.65,.26),RUST,finish='boards'),cone((0,2.9,0),.35,.68,.13,WARM),
        box((0,2.85,0),(.85,.13,.75),DARK),beam((0,3.45,0),(.5,3.75,0),.07,DARK)]
    for x,y in ((-.65,2.6),(-.25,2.6),(.15,2.6),(.55,2.6),(.9,2.9),(.9,2.3)):
        p.append(part('ellipsoid',(x,y,-.18),(.08,.08,.04),WARM,sides=6))
    recipe('points_box',p,lights=[lamp((0,3.05,0),WARM,12,.8)])
    recipe('points_handle',[beam((0,0,0),(0,.4,.35),.065,RUST),box((0,.42,.38),(.38,.14,.2),BRASS)])
    # The source depot is a rounded mechanical ore chest with twin exhausts,
    # not a building or a rectangular tunnel arch (604662 silhouette evidence).
    p=[box((0,-.3,1.4),(7.8,.6,7.2),DARK,finish='slate'),box((0,.9,3.5),(6.9,1.8,1.2),AGED,solid=True,finish='mineral')]
    for side in (-1,1):
        p += [box((side*3.35,1.15,1.3),(1.0,2.3,6.5),RUST,solid=True,finish='mineral'),
              box((side*3.36,.4,-1.3),(1.3,.8,1.4),IRON,solid=True),
              beam((side*2.05,.5,4.1),(side*2.05,4.2,4.1),.47,IRON),
              beam((side*2.05,4.1,4.1),(side*2.05,4.65,3.2),.47,IRON),
              cone((side*2.05,4.35,3.2),.65,.32,.65,BRASS)]
        for y in (.5,1.4,2.2):p.append(part('ellipsoid',(side*3.91,y,.3),(.11,.14,.14),BRASS,sides=6))
    recipe('depot_base',p,material='rail')
    p=[]
    for i in range(10):
        a=i*math.pi/10;b=(i+1)*math.pi/10
        x1,y1=3.15*math.cos(a),1.8+2.1*math.sin(a);x2,y2=3.15*math.cos(b),1.8+2.1*math.sin(b)
        p += [tri((x1,y1,-1.7),(x2,y2,-1.7),(x1,y1,3.4),AGED,finish='mineral'),
              tri((x2,y2,-1.7),(x2,y2,3.4),(x1,y1,3.4),AGED,finish='mineral')]
        for z in (-1.8,3.5):p.append(beam((x1,y1,z),(x2,y2,z),.22,RUST))
    for x in (-2.4,-1.2,0.,1.2,2.4):p.append(box((x,2.2,-1.81),(.15,.5,.12),BRASS))
    recipe('depot_shutter',p,material='rail')
    muster_gate()
    gallery_lining()
    recipe('room_beam',[box((0,0,0),(.65,.7,20.),WOOD,solid=True,finish='boards'),
                        box((0,-.45,0),(.23,.18,20.),BRASS)])
    p=[box((0,-.2,0),(14.2,.4,14.2),IRON,solid=True,walkable=True,finish='setts')]
    recipe('room_floor',p,material='rail',interiors=[{'center':[0,5,0],'size':[24,11,24]}])
    for i in range(5):
        grade=-i*.1
        p=[box((0,-.12,0),(8.6,.24,4.05),(.31,.29,.32),finish='mineral',rise_z=[grade,grade]),
           box((0,-1.,0),(8.6,.3,4.05),DEEP,solid=True)]
        for x in (-4.2,4.2):p.append(box((x,3.1,0),(.28,6.6,.3),WOOD,solid=True,finish='boards'))
        p.append(box((0,6.3,0),(8.7,.3,.4),WOOD,solid=True,finish='boards'))
        recipe('gallery_'+str(i),p,material='stone',surfaces=[{'center':[0,0,0],'size':[8.6,.1,4.05],'rise_z':grade}],
               route_points=[[0,grade*-1.8,-1.8],[0,grade*1.8,1.8]])
    for i,grade in enumerate((-.4,-.3,-.2,-.1,0.,.1,.2,.3,.4)):
        p=[box((0,-.16,0),(7.6,.32,4.4),WOOD,finish='boards',rise_z=[grade,grade]),
           box((0,-1.3,0),(7.6,.2,4.4),DARK,solid=True)]
        for x in range(-13,14):
            p.append(box((x*.265,.045,0),(.06,.065,4.35),AGED,rise_z=[grade,grade]))
        for z in range(-8,9):
            p.append(box((0,.045,z*.265),(7.15,.065,.06),AGED,rise_z=[grade,grade]))
        for x in (-3.7,3.7):p.append(beam((x,-3.,0),(x,-.25,0),.24,RUST))
        for x in (-3.8,3.8):p.append(beam((x,.03,-2.15),(x,.03,2.15),.09,BRASS))
        recipe('bridge_'+str(i),p,material='bridge',surfaces=[{'center':[0,0,0],'size':[7.6,.1,4.4],'rise_z':grade}])
    p=[box((0,-.25,0),(8.,.5,8.),OCHRE,solid=True,walkable=True,finish='masonry')]
    for i in range(8):p.append(box((0,.125+i*.25,-3.5+i),(8.,.25,1.04),OCHRE,solid=True,finish='masonry'))
    recipe('ruin_stairs',p,surfaces=[{'center':[0,1,0],'size':[8.,.1,8.],'rise_z':.25}],material='stairs')


def ruins_and_water():
    p=[box((0,6.4,1.6),(17.,13.4,2.6),OCHRE,solid=True,finish='masonry')]
    # Three dark, shallow facade niches. These are not invented rear passages.
    for x in (-5.6,0,5.6):
        p += [box((x,5.4,-.02),(3.3,8.7,.22),DEEP),box((x,10.1,-.24),(4.4,.72,.66),GREEN,finish='masonry')]
        for side in (-1,1):
            p.append(box((x+side*2.1,5.5,-.4),(.7,10.5,1.2),OCHRE,solid=True,finish='masonry'))
            for y in (2.,4.,6.,8.):
                p += [box((x+side*2.1,y,-1.02),(.44,.15,.12),GREEN),box((x+side*2.1-.14,y+.3,-1.02),(.14,.6,.13),GREEN)]
    for y in (11.4,12.3):p.append(box((0,y,-.23),(17.6,.55,.9),GREEN,finish='masonry'))
    for x in range(-8,9):p.append(tri((x,12.5,-.75),(x+.45,13.05,-.75),(x+.8,12.5,-.75),OCHRE))
    recipe('troll_facade',p,material='stone')
    p=[box((0,.45,0),(5.,.9,3.8),OCHRE,solid=True,finish='masonry')]
    for i in range(8):p.append(box((RNG.uniform(-2,2),RNG.uniform(.5,1.8),RNG.uniform(-1.5,1.5)),(RNG.uniform(.4,1.6),.6,RNG.uniform(.4,1.2)),GREEN,finish='masonry'))
    recipe('troll_rubble',p,material='rubble')
    p=[box((0,.35,0),(3.2,.7,2.2),OCHRE,solid=True,finish='masonry'),
       part('ellipsoid',(0,1.5,0),(1.0,.85,.65),OCHRE,sides=6),cone((0,2.2,0),.7,1.1,.4,OCHRE),
       box((0,2.1,-.65),(.8,.3,.4),GREEN)]
    for x in (-.55,.55):p.append(box((x,1.9,-.65),(.25,.16,.15),(.82,.64,.22)))
    recipe('statue',p,material='stone')
    p=[]
    for i in range(11):
        x=-4.8+i*.96
        p += [tri((x,18.,0),(x+.91,18.,.04),(x+.8,.4,.3),(.25,.59,.69),opacity=.62,finish='waterfall'),
              tri((x,18.,0),(x+.8,.4,.3),(x,.2,.15),(.28,.66,.75),opacity=.52,finish='waterfall')]
    p += [part('ellipsoid',(0,.25,.2),(5.4,.2,1.7),(.55,.80,.83),opacity=.40,sides=12)]
    recipe('cascade',p)
    recipe('foam',[part('ellipsoid',(0,.04,0),(3.3,.06,2.8),(.55,.79,.81),opacity=.35,sides=12)])
    recipe('mist',[part('ellipsoid',(0,1.4,0),(4.,1.4,3.),(.32,.47,.57),opacity=.06,sides=8)])
    for variant in range(3):
        p=[box((0,-.07,0),(3.84,.15,3.84),(.19,.075,.055),finish='mineral')]
        # Connected irregular fissures through a predominantly dark crust.
        # Common tile-edge junctions prevent isolated, evenly spaced specks.
        a=(-.65+variant*.10,.08,-.7);b=(.12-variant*.09,.08,.28)
        paths=[[(-1.92,.08,-1.2),a,b,(1.92,.08,1.2)],
               [a,(-.28,.08,-1.92)],[b,(-1.4,.08,1.92)],[b,(1.92,.08,-.6)]]
        for path in paths:
            for first,last in zip(path,path[1:]):
                p += [beam(first,last,.12,(.60,.095,.018)),beam((first[0],.105,first[2]),(last[0],.105,last[2]),.065,(1.,.39,.045))]
        recipe('slag_'+str(variant),p,lights=[lamp((0,.8,0),(1.,.25,.035),8,.16)])
    recipe('slag_vent',[part('flame',(0,0,0),(1.4,2.8,1.4),(1.,.28,.04),motion=6,opacity=.6)])
    p=[]
    # The large library/round-room/statue attachments are lava-effect meshes,
    # rather than buildings inferred from their filenames (offline model pass).
    # Do not fill the parent's broad transparent envelope with an invented
    # annular slab. With faithful enclosing rock it projects visibly beyond the
    # actual basin. The regular measured lava field owns the crust and fissures.
    # The archived parent envelope contains effects, not an opaque thirty-metre
    # wall of lava. Low tongues remain local to the basin and freeze on pause.
    for i in range(4):
        p.append(part('flame',(-3+i*2.,-5.,.5*math.sin(i)),(.45,1.1+.35*(i%2),.5),(.94,.25,.035),motion=6,opacity=.42))
    recipe('slag_flow',p)


def furniture():
    def cylinder(r,h,c):return [cone((0,0,0),r,h,r,c,solid=True,finish='mineral'),cone((0,h-.08,0),r+.04,.1,r+.04,DARK)]
    recipe('barrel',cylinder(.55,1.45,AGED)+[cone((0,y,0),.58,.12,.58,IRON) for y in (.2,1.13)],material='barrel')
    recipe('can',cylinder(.23,.65,BRASS),material='furniture')
    p=[]
    for i in range(6):p+= [cone(((i%3-.9)*.46,(i//3)*.64,0),.21,.62,.21,(BRASS,AGED,RUST)[i%3],solid=True)]
    recipe('cans',p,material='furniture')
    recipe('table',[box((0,1.15,0),(2.5,.18,1.4),WOOD,solid=True,walkable=True,finish='boards')]+
           [box((x,.55,z),(.14,1.1,.14),IRON,solid=True) for x in (-1,1) for z in (-.5,.5)],material='furniture')
    recipe('meal',[cone((0,.02,0),.28,.045,.3,IRON),part('ellipsoid',(0,.11,0),(.18,.09,.15),(.57,.29,.11)),
                    cone((.4,0,0),.11,.31,.1,AGED)],material='furniture')
    recipe('bed',[box((0,.35,0),(1.6,.7,2.7),WOOD,solid=True,finish='boards'),box((0,.73,0),(1.5,.16,2.6),(.33,.23,.20),finish='weave'),
                  box((0,.86,-.9),(1.1,.18,.6),(.63,.57,.43),finish='weave')],material='furniture')
    recipe('shelf',[box((0,1.3,.42),(2.,2.6,.18),WOOD,solid=True,finish='boards')]+
           [box((0,y,0),(2.1,.12,1.1),WOOD,solid=True,finish='boards') for y in (.1,.9,1.7,2.5)],material='furniture')
    recipe('chair',[box((0,.62,0),(.75,.15,.75),WOOD,solid=True,walkable=True,finish='boards'),box((0,1.1,-.35),(.75,1.1,.1),WOOD,solid=True)]+
           [box((x,.3,z),(.1,.6,.1),IRON,solid=True) for x in (-.3,.3) for z in (-.3,.3)],material='furniture')
    recipe('beanbag',[part('ellipsoid',(0,.45,0),(.8,.45,.75),(.44,.21,.15),solid=True,sides=8,finish='weave')])
    recipe('picture',[box((0,1.,0),(1.7,1.8,.14),BRASS),box((0,1.,-.09),(1.45,1.55,.06),(.32,.20,.18),finish='weave'),
                      tri((-.6,.3,-.13),(.1,1.7,-.13),(.6,.3,-.13),(.17,.30,.27))])
    recipe('clothes',[beam((-1,2,0),(1,2,0),.03,IRON),box((-.4,1.55,0),(.65,.9,.07),(.34,.20,.23),finish='weave'),
                      box((.4,1.4,0),(.6,1.2,.07),(.34,.40,.25),finish='weave')])
    recipe('fan',[beam((0,0,0),(0,-1.,0),.08,IRON),cone((0,-1.25,0),.22,.25,.22,BRASS)]+
           [beam((0,-1.3,0),(2*math.sin(a),-1.3,2*math.cos(a)),.13,WOOD) for a in (0,2.094,4.189)])
    recipe('stove',[box((0,.9,0),(1.6,1.8,1.1),IRON,solid=True,finish='slate'),box((0,1.,-.57),(1.15,.7,.1),RUST),
                    cone((.5,1.8,.25),.18,2.1,.18,IRON)],material='furniture')
    recipe('parasol',[cone((0,2.5,0),2.,.8,.05,(.38,.22,.16)),beam((0,0,0),(0,3.2,0),.055,WOOD)])
    recipe('tent',[part('roof',(0,1.8,0),(4.,2.1,4.),(.28,.25,.17),gable_color=WOOD,lining_color=WOOD,finish='weave'),
                   *[box((x,.9,z),(.15,1.8,.15),WOOD,solid=True) for x in (-1.9,1.9) for z in (-1.9,1.9)]],
           interiors=[{'center':[0,1.5,0],'size':[3.7,2.9,3.7]}])
    recipe('flamingo',[beam((-.1,0,0),(-.1,.9,0),.035,(.49,.22,.15)),part('ellipsoid',(0,1.,0),(.22,.27,.4),(.73,.34,.40),sides=8),
                       beam((0,1.1,.1),(0,1.75,.25),.065,(.74,.35,.42)),cone((0,1.75,.25),.13,.2,.08,(.79,.43,.43))])
    recipe('pool_toy',[part('ellipsoid',(0,.3,0),(1.,.3,.7),(.82,.38,.12),sides=10),beam((0,.2,.6),(0,1.3,.7),.17,(.84,.41,.15))])
    recipe('wagon',[box((0,.7,0),(2.,.7,3.),WOOD,solid=True,finish='boards')]+
           [part('ellipsoid',(x,.4,z),(.14,.45,.45),DARK,sides=10) for x in (-1,1) for z in (-1,1)])
    recipe('plunger',[box((0,.5,0),(.8,1.,.7),RUST,solid=True),beam((0,1.,0),(0,1.7,0),.05,IRON),box((0,1.7,0),(.75,.1,.1),BRASS)])
    recipe('gong',[cone((0,0,0),.8,.3,.8,OCHRE,solid=True),part('ellipsoid',(0,1.8,0),(1.2,1.2,.12),BRASS,sides=12),
                   *[beam((x,0,0),(x,3.,0),.13,WOOD) for x in (-1.5,1.5)],beam((-1.5,3.,0),(1.5,3.,0),.15,WOOD)])
    recipe('pipe',[beam((0,0,-2),(0,0,2),.35,AGED),cone((0,-.35,-2),.48,.7,.48,RUST)],material='rail')
    # The source road assembly has three distinct pieces. In particular its
    # cross-head has an open center above the girder, not a full-height post.
    recipe('trestle_base',[cone((0,0,0),1.6,2.73,1.05,AGED,solid=True),
                           box((0,.18,0),(2.8,.36,3.2),IRON,solid=True),
                           *[box((x,1.7,z),(.19,.3,.19),BRASS) for x in (-1.,1.) for z in (-1.,1.)]])
    recipe('trestle_head',[box((0,1.1,0),(4.54,.48,.65),WOOD,solid=True,finish='boards'),
                           box((0,.22,0),(.65,.44,.7),AGED,solid=True),
                           beam((0,.3,0),(-1.65,1.0,0),.18,BRASS),beam((0,.3,0),(1.65,1.0,0),.18,BRASS),
                           *[box((x,1.65,0),(.36,1.14,.7),WOOD,solid=True,finish='boards') for x in (-2.09,2.09)]])
    for name,height in [('short',4.021),('long',6.9001),('extra',14.037)]:
        recipe('trestle_'+name,[box((0,height*.5,0),(.67,height,.72),WOOD,solid=True,finish='boards'),
                              box((0,height*.47,0),(1.18,.68,1.5),AGED,solid=True)])
    recipe('cable',[beam((-4,0,0),(0,-.8,0),.035,DARK),beam((0,-.8,0),(4,0,0),.035,DARK)])
    p=[beam((-4,0,0),(4,0,0),.025,DARK)]
    for i in range(11):p.append(part('ellipsoid',(-4+i*.8,-.2,0),(.09,.15,.09),(WARM,COOL,(.73,.17,.15))[i%3],sides=6))
    recipe('light_string',p,lights=[lamp((0,-.2,0),WARM,8,.25)])
    recipe('hanging_lamp',[beam((0,3,0),(0,1.5,0),.045,DARK),cone((0,.5,0),.28,1.,.21,WARM),cone((0,1.45,0),.42,.3,.08,DARK),
                           *[beam((x,.5,z),(x,1.6,z),.04,DARK) for x in (-.25,.25) for z in (-.25,.25)]],lights=[lamp((0,1.1,0),WARM,16,.75)])
    recipe('moss',[part('leaf',(x,3,0),[.25,.5,.09],(.17,.25,.15),end=[x+.15,.2,0]) for x in (-.7,-.3,.1,.5)])
    recipe('litter',[box((x,.01,z),(.35,.02,.22),(.38,.34,.22)) for x,z in ((-.6,.2),(.3,-.4),(.6,.5))])
    recipe('teleporter',[cone((0,0,0),1.3,.25,1.2,AGED,solid=True),cone((0,.26,0),1.15,.08,1.15,COOL)],lights=[lamp((0,.7,0),COOL,5,.25)])
    recipe('pump',[box((0,.5,0),(2.,1.,1.4),IRON,solid=True),beam((-1.,1.3,0),(1.7,2.2,0),.19,RUST),beam((1.5,2,0),(1.5,.1,0),.08,IRON)])


def family(name):
    if 'spanishmoss03' in name:return 'moss_3'
    if name.startswith('blackwingdescent_lava_'):return 'slag_flow'
    if 'roadsupport_base' in name:return 'trestle_base'
    if 'roadsupport_single' in name:return 'trestle_head'
    if 'roadsupport_extralongsupport' in name:return 'trestle_extra'
    if 'roadsupport_longsupport' in name:return 'trestle_long'
    if 'roadsupport_shortsupport' in name:return 'trestle_short'
    for word,key in [('waterfall','cascade'),('ripples','foam'),('raindrip','mist'),('oildrip','mist'),('spray','mist'),('fog','mist'),('lightray','mist'),
                     ('steam','mist'),('heat','mist'),('ember','slag_vent'),('fire_orange','slag_vent'),('lavaparticle','slag_vent'),('lavabubble','slag_vent'),
                     ('christmaslight','light_string'),('wire','cable'),('hanginglamp','hanging_lamp'),
                     ('walllamp','hanging_lamp'),('tablelamp','hanging_lamp'),('lavalamp','hanging_lamp'),('can_stack','cans'),
                     ('can_','can'),('food','meal'),('table','table'),('oildrum','barrel'),('litter','litter'),('moss','moss'),
                     ('pipe','pipe'),('oilpump','pump'),('painting','picture'),('calendar','picture'),('clothes','clothes'),
                     ('shelf','shelf'),('bed_','bed'),('beanbag','beanbag'),('ceilingfan','fan'),('bbq','stove'),('parasol','parasol'),
                     ('flamingo','flamingo'),('poolpony','pool_toy'),('tent','tent'),('teleporter','teleporter'),('gong','gong'),
                     ('gate','troll_facade'),('ruins','troll_rubble'),('statue','statue'),('lava_library','troll_rubble'),
                     ('lava_round','troll_rubble'),('tnt','wagon'),('plunger','plunger'),('signpost','points_box'),('sparkles','mist'),('oilslick','litter')]:
        if word in name:return key
    raise ValueError('Unclassified source prop '+name)


def placements():
    survey=json.loads((HERE/'survey.json').read_text())
    dimensions={'trestle_base':2.73,'trestle_head':2.22,'trestle_extra':14.037,'trestle_long':6.9001,'trestle_short':4.021,'cascade':18.,'mist':6.,'foam':6.,'slag_vent':2.8,'cable':8.,'light_string':8.,'hanging_lamp':3.,
                'can':.65,'cans':1.25,'meal':.31,'table':1.3,'barrel':1.45,'moss':3.,'pipe':4.,'picture':1.9,'clothes':2.,
                'shelf':2.6,'bed':.9,'beanbag':.9,'fan':4.,'stove':3.9,'parasol':4.,'flamingo':1.95,'pool_toy':1.5,'moss_3':16.,
                'tent':4.,'teleporter':2.6,'gong':3.,'troll_facade':17.,'troll_rubble':5.,'statue':3.4,'wagon':3.,
                'plunger':1.8,'points_box':3.8,'crystal':10.,'pump':3.,'slag_flow':40.}
    horizontal={'pipe','cable','light_string','foam','fan','parasol','tent','teleporter','troll_facade','troll_rubble','wagon'}
    lines=['// Numeric static placements; procedural recipe replacements, never original model bytes.',
           'constexpr std::array detail_fixtures{']
    receipt=[]
    dimensions['moss']=16.
    for p in survey['props']:
        key=family(p['family']);dim=p['dimensions_native'];size=max(dim) if key in horizontal else dim[2]
        if key=='litter':scale=max(dim[0],dim[1])/1.8
        else:scale=size/dimensions[key]
        scale=max(.25,min(3.8,scale));e,n,h=p['native'];r=p['rotation'];yaw=native_yaw(e,n,math.atan2(r[1][0],r[0][0]))
        if key.startswith('trestle_'):yaw+=math.pi/2 # source long X maps across the rail, recipe long X is its side axis
        raw_height=h
        if key in ('fan','cable','light_string'):h=p.get('native_top_height',h)
        elif key=='slag_flow':h=p.get('native_base_height',h)+5*scale
        elif key not in ('mist','foam','cascade','slag_vent'):h=p.get('native_base_height',h)
        lines.append('  DetailFixture{"'+key+'",{'+','.join(f'{v:.5f}' for v in (e,n,h))+'},'+f'{yaw:.6f},{scale:.5f},"'+p['id']+'"},')
        receipt.append({'id':p['id'],'recipe_id':'cinderlock:'+key,'native_position':[e,n,h],'native_yaw':yaw,'native_scale':scale,
                        'source_file_id':p['source_file_id'],'source_dimensions_native':dim,'sector':p['sector'],
                        'source_origin_height':raw_height,'vertical_pivot_fit':h-raw_height,
                        'source_ids':['src.client-12.1.5.70961'],'copyright_sensitive':True,'distribution_review_required':True,
                        'adaptation':'Family silhouette fitted to measured bounds; orientation projects the source horizontal forward onto the native local frame. Original skeletal deformation and arbitrary pitch/roll are not reproduced.'})
    for p in survey['chairs']:
        x,y,z=[p['position_'+k] for k in ('x','y','z')]
        e=(195.43924-y)*.9144;n=(747.776062-x)*.9144;h=(z-319.54398)*.9144
        yaw=native_yaw(e,n,p['orientation'])-math.pi/2
        identifier='dynamic.chair.'+str(p['guid'])
        lines.append('  DetailFixture{"chair",{'+','.join(f'{v:.5f}' for v in (e,n,h))+'},'+f'{yaw:.6f},1.0,"'+identifier+'"},')
        receipt.append({'id':identifier,'recipe_id':'cinderlock:chair','native_position':[e,n,h],'native_yaw':yaw,'native_scale':1.,
                        'source_ids':['src.trinity-sql'],'evidence_type':'public-recreation-placement','copyright_sensitive':True,
                        'distribution_review_required':True,'adaptation':'Project-authored chair at the pinned dynamic placement; live-current placement is not established.'})
    lines.append('};')
    write_if_changed(HERE/'detail_placements.inc','\n'.join(lines)+'\n')
    write_if_changed(HERE/'placement-ledger.json',json.dumps({'schema':1,'build':survey['build'],'placements':receipt},separators=(',',':'))+'\n')


def main():
    geology();industry();ruins_and_water();furniture()
    spec=importlib.util.spec_from_file_location('powerups',ROOT/'tools/battlegrounds/author_powerups.py')
    shared=importlib.util.module_from_spec(spec);spec.loader.exec_module(shared)
    RECIPES.extend([dict(id='cinderlock:fury_capsule',**shared.fury()),dict(id='cinderlock:renewal_capsule',**shared.renewal())])
    recipe('supply_stand',[cone((0,-.03,0),.7,.06,.7,DEEP)])
    underfloor()
    author_fidelity(globals())
    author_flora(globals())
    assert len(RECIPES)<=128,'Keep the bundled catalog within its native definition budget'
    for p in RECIPES:
        assert len(p['parts'])<=640,p['id']
        for q in p['parts']:
            assert all(-20<=v<=20 for v in q['center']),(p['id'],q)
            for key in ('end','tip'):
                if key in q: assert all(-20<=v<=20 for v in q[key]),(p['id'],key,q)
            assert all(.005<=v<=30 for v in q['size']),(p['id'],q)
    files=[]
    for i,offset in enumerate(range(0,len(RECIPES),50)):
        filename='visuals.json' if i==0 else 'details.json' if i==1 else f'rock_{i-2}.json'
        files.append(filename)
        write_if_changed(HERE/'content'/filename,json.dumps({'schema':1,'visuals':RECIPES[offset:offset+50]},separators=(',',':'))+'\n')
    pack=json.loads((HERE/'content/pack.json').read_text());pack['files']=['teams.json',*files]
    write_if_changed(HERE/'content/pack.json',json.dumps(pack,indent=2)+'\n')
    placements()
    print(f'Authored {len(RECIPES)} editable recipes, 527 attached replacements and 18 qualified dynamic chairs.')


if __name__=='__main__':main()


# Keep generated numeric authoring controls in the actual runtime pack path.
if __name__ == '__main__':
    import pathlib as _landscape_paths
    import subprocess as _landscape_process
    import sys as _landscape_python
    _landscape_script = next(parent / 'tools' / 'pack-landscape.py'
        for parent in _landscape_paths.Path(__file__).resolve().parents
        if (parent / 'tools' / 'pack-landscape.py').is_file())
    _landscape_process.run([_landscape_python.executable, str(_landscape_script), '--migrate'],
                           cwd=_landscape_script.parent.parent, check=True)
