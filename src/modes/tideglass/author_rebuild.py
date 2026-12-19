"""Editable Gilnean procedural silhouettes, furnishings and native supports.

No external mesh, raster material or waveform is consumed. Reference group
dimensions and nine-view sheets guide these independently authored primitives.
"""
import copy
import importlib.util
import json
import math
from pathlib import Path
from author_fit import values

HERE=Path(__file__).resolve().parent
STONE=[.29,.32,.30];PALE=[.53,.53,.44];TIMBER=[.16,.13,.10];WOOD=[.32,.25,.17]
ROOF=[.13,.21,.22];IRON=[.12,.16,.16];WARM=[.95,.53,.19];TEAL=[.24,.44,.39]
SHIP_PAINT=[.30,.39,.35] # Weathered green boards; source 129509/129485 palette only.
visuals=[]
FIT=values();GALLERY_RISE=FIT['house_gallery_rise']
def part(kind,p,s,c,**kw):return dict(primitive=kind,center=list(p),size=list(s),color=list(c),**copy.deepcopy(kw))
def box(p,s,c=STONE,solid=False,walkable=False,finish='masonry',**kw):return part('box',p,s,c,solid=solid,walkable=walkable,finish=finish,**kw)
def beam(a,b,r=.1,c=TIMBER,**kw):return part('beam',a,[r,.01,.01],c,end=b,finish='boards',**kw)
def cone(p,r,h,top,c=WOOD,**kw):return part('cone',p,[r,h,top],c,sides=kw.pop('sides',8),**kw)
def orb(p,s,c=STONE,**kw):return part('ellipsoid',p,s,c,sides=7,**kw)
def visual(name,parts,**kw):
    assert len(parts)<=640,(name,len(parts))
    visuals.append(dict(id='tideglass:'+name,parts=parts,**kw))
def light(p,color=WARM):return dict(center=p,color=color,radius=8,intensity=.62,flicker=.13,emitter='lantern')
def lamp(p):
    x,y,z=p
    return [box([x,y,z],[.36,.55,.36],IRON,finish='plain'),box([x,y,z],[.27,.38,.27],WARM,finish='plain'),cone([x,y+.27,z],.33,.30,.05,IRON)]
def surface(p,w,d,rise=0):return dict(center=p,size=[w,.04,d],rise_z=rise,material='stairs')
def stairs(parts,x,a,b,low,high,w,n=24,wood=False):
    for i in range(n):
        z=a+(b-a)*(i+.5)/n;y=low+(high-low)*(i+1)/n
        parts.append(box([x,y-.12,z],[w,.24,abs(b-a)/n+.02],WOOD if wood else STONE,material='wood' if wood else 'stairs',finish='boards' if wood else 'masonry'))
    result=surface([x,(low+high)*.5,(a+b)*.5],w,abs(b-a)+.04,(high-low)/(b-a))
    if wood:result['material']='wood'
    return result
def windows(parts,x,y,z,side=False):
    from author_buildings import window
    window(parts,x,y,z,1.45,2.1,side)
def roof(parts,x,y,z,w,h,d):
    parts.append(part('roof',[x,y,z],[w,h,d],ROOF,solid=True,finish='slate',gable_color=PALE,gable_finish='masonry',lining_color=TIMBER))
    for side in [-1,1]:parts.append(beam([x+side*w*.5,y,z-d*.51],[x+side*w*.5,y,z+d*.51],.14,WOOD))
def cottage(name='cottage',tall=True,large=False):
    w,d=(FIT['house_c_width'],FIT['house_c_depth']) if name=='house_c' else (18.9,29.7) if name=='stronghold_hall' else (FIT['house_e_width'],FIT['house_e_depth']) if name=='house_e' else (FIT['house_a_width'],FIT['house_a_depth'])
    e=8.0
    parts=[box([0,-.20,0],[w,.45,d],STONE,True,True),box([0,-1.3,0],[w+1.2,2.3,d+1.],STONE,True)]
    # The source House A entrance is offset to one side. A broad clear door
    # and a recessed lintel retain its asymmetry without a solid painted door.
    door=0. if large else 2.15;front=d*.5
    def panels(length,position,side,holes):
        xs=sorted(set([-length/2,length/2]+[v for hole in holes for v in hole[:2]]))
        ys=sorted(set([0.,8.]+[v for hole in holes for v in hole[2:]]))
        for a,b in zip(xs,xs[1:]):
            for low,high in zip(ys,ys[1:]):
                middle=(a+b)*.5;y=(low+high)*.5
                if any(h[0]<middle<h[1] and h[2]<y<h[3] for h in holes):continue
                p=[position,y,middle] if side else [middle,y,position]
                size=[.48,high-low,b-a] if side else [b-a,high-low,.48]
                parts.append(box(p,size,PALE,True,finish='plain'))
    windows_front=[(x-.725,x+.725,2.15,4.25) for x in [-5.2,4.8]]
    panels(w,front,False,windows_front+[(door-1.5,door+1.5,0.,4.)])
    panels(w,-front,False,windows_front+([(-1.7,1.7,4.2,8.)] if name=='house_c' else []))
    for side in [-1,1]:panels(d,side*w*.5,True,[(z-.725,z+.725,2.05,4.15) for z in [-d*.25,d*.25]])
    parts += [box([door,4.0,front+.20],[3.5,.35,.9],WOOD,True,finish='boards'),
              box([door,-.05,front+.35],[3.7,.15,1.2],STONE,True,True)]
    for x in [-w*.5,-4.5,door-1.7,door+1.7,w*.5]:
        parts.append(box([x,4.,front+.27],[.30,8.4,.35],TIMBER,True,finish='boards'))
        if x<door-3.2:parts.append(beam([x,1.,front+.28],[min(x+3.0,w*.5),4.5,front+.28],.11))
    for y in [1.,4.3,7.9]:
        parts.append(box([0,y,-front-.28],[w+.4,.25,.35],TIMBER,finish='boards'))
        for lo,hi in ([(-w*.5,door-1.5),(door+1.5,w*.5)] if y<4 else [(-w*.5,w*.5)]):
            parts.append(box([(lo+hi)*.5,y,front+.28],[hi-lo,.25,.35],TIMBER,finish='boards'))
    for side in [-1,1]:
        for z in [-d*.5,-d*.25,0,d*.25,d*.5]:parts.append(box([side*(w*.5+.1),4.,z],[.3,8.3,.28],TIMBER,finish='boards'))
        for y in [1.,4.3,7.9]:parts.append(box([side*(w*.5+.13),y,0],[.27,.24,d+.3],TIMBER,finish='boards'))
        for z in [-d*.38,-d*.12,d*.12,d*.38]:
            parts += [beam([side*(w*.5+.19),1.,z-1.],[side*(w*.5+.19),4.1,z+1.],.10),
                      beam([side*(w*.5+.19),4.6,z+1.],[side*(w*.5+.19),7.6,z-1.],.09)]
        for z in [-d*.25,d*.25]:windows(parts,side*(w*.5+.27),3.1,z,True)
        for x in [-5.2,4.8]:windows(parts,x,3.2,side*(front+.28))
    if name!='house_c':roof(parts,0,8.1,0,w+2.4,6.2,d+1.9)
    # Stacked steep slate roof silhouette, low dormers and a crooked chimney.
    if tall:
        parts += [box([1.1,14.2,-1.],[6.7,7.8,6.2],PALE,True,finish='plain'),cone([1.1,19.8,-1.],5.8,5.9,.45,ROOF,sides=4,solid=True,finish='slate'),
                  cone([1.1,14.3,-1.],6.7,2.4,3.4,ROOF,sides=4,solid=True,finish='slate'),
                  box([1.1,18.3,-1.],[5.2,3.9,4.8],PALE,True,finish='plain'),
                  cone([1.1,19.8,-1.],.55,6.3,.03,IRON),box([1.1,18.,-1.],[8.3,.35,7.9],WOOD,finish='boards')]
        for x in [-2.0,4.2]:parts.append(box([x,14.1,2.15],[.24,7.2,.25],TIMBER,finish='boards'))
        windows(parts,1.1,18.2,1.45)
    if name!='house_c':
        parts += [box([-5.8,11.5,-front+1.7],[1.45,9.,1.4],STONE,True),box([-5.8,16.1,-front+1.7],[2.,.6,1.9],STONE,True)]
        for x in [-5.,5.]:
            parts.append(box([x,9.2,front-1.],[2.2,2.8,2.1],PALE,True));roof(parts,x,10.6,front-1.,3.1,2.,3.)
    # Structural hearth stays part of the building. Selected numeric attachment
    # furniture is fitted per room by author_furnishings.py, avoiding clones.
    parts += [box([-5.8,.9,-front+1.7],[3.2,1.8,2.0],STONE,True),box([-5.8,1.5,-front+2.74],[2.1,1.4,.10],IRON),
              part('flame',[-5.8,.45,-front+2.82],[1.3,1.6,.15],WARM,motion=6)]
    for z in [-d*.32,0,d*.32]:
        parts += [box([0,9.2 if name=='house_c' else 7.75,z],[w-.5,.35,.38],TIMBER,finish='boards')]
    for side in [-1,1]:parts+=lamp([door+side*2.2,3.2,front+.55])
    lights=[light([-5.8,2.2,-front+2.4]),light([door,3.3,front+.8])]
    supports=[];routes=[];rooms=[dict(center=[0,3.9,0],size=[w-.5,8.2,d-.6])]
    supports.append(stairs(parts,door,front+4.4,front+.65,-.85,.025,3.5,8))
    if large and name=='house_c':
        # Resolve only the low room around its measured floor, not the whole
        # WMO/roof envelope. Attachment positions retain the original root.
        for item in parts+lights+rooms+supports:
            for key in ('center','end','tip'):
                if key in item:item[key][2]+=FIT['house_c_body_z']
        # Two circulation openings leave both stairs clear of the upper floor.
        # Source heights are measured; these usable connections are native.
        parts += [box([4.7,GALLERY_RISE-.15,-4.95],[4.7,.3,1.7],WOOD,True,True,finish='boards'),
                  box([2.8,GALLERY_RISE-.15,-4.5],[1.5,.3,2.6],WOOD,True,True,finish='boards'),
                  box([-2.15,GALLERY_RISE-.15,2.7],[9.3,.3,12.2],WOOD,True,True,finish='boards'),
                  box([-4.35,GALLERY_RISE-.15,-4.75],[4.9,.3,2.1],WOOD,True,True,finish='boards')]
        sx,head,top=FIT['house_stair_x'],FIT['house_stair_head_z'],FIT['house_stair_top_z']
        supports.append(stairs(parts,sx,head,top,.05,GALLERY_RISE,2.7,34,wood=True))
        routes=[[sx,.05,head],[sx,GALLERY_RISE,top],[sx,GALLERY_RISE,FIT['house_gallery_z']],
                [2.6,GALLERY_RISE,-4.3],[2.4,GALLERY_RISE,-3.1],[0,GALLERY_RISE,-3.1]]
        parts.append(box([2.8,GALLERY_RISE+.55,3.4],[.18,1.3,10.5],WOOD,True,finish='boards'))
        # The rear source projection is carried on four posts. It gets an
        # independently supported floor instead of a flattened riverbank.
        rear=FIT['house_rear_floor'];bay_front=-6.15;bay_back=-15.5
        parts += [box([0,rear-.18,(bay_front+bay_back)*.5],[9.6,.36,bay_front-bay_back],WOOD,True,True,finish='boards')]
        for x in [-3.98,3.98]:
            for z in [-8.54,-11.53]:
                parts += [box([x,1.76,z],[.65,5.25,.65],STONE,True),
                          beam([x,1.8,z],[x,4.25,z-1.6],.23,WOOD),
                          box([x,4.15,-10.82],[.35,.4,9.4],TIMBER,True,finish='boards')]
        for x in [-4.6,4.6]:
            parts.append(box([x,6.5,-10.82],[.4,4.2,9.35],PALE,True,finish='plain'))
            for z in [-7.0,-10.8,-14.9]:parts.append(box([x,6.5,z],[.48,4.3,.28],TIMBER,finish='boards'))
            for y in [4.7,8.45]:parts.append(box([x,y,-10.82],[.48,.25,9.5],WOOD,finish='boards'))
        # Rear wall is panelled around two actual window apertures.
        for x,width in [(-4.,1.2),(0.,3.2),(4.,1.2)]:parts.append(box([x,6.5,bay_back],[width,4.2,.42],PALE,True,finish='plain'))
        for y,height in [(4.9,1.),(8.05,1.1)]:parts.append(box([0,y,bay_back],[9.2,height,.42],PALE,True,finish='plain'))
        for x in [-2.5,2.5]:windows(parts,x,6.5,bay_back-.26)
        roof(parts,0,8.65,-10.8,10.6,9.5,10.6)
        supports.append(stairs(parts,0,FIT['house_rear_stair_head_z'],FIT['house_rear_stair_foot_z'],GALLERY_RISE,rear,3.0,18,wood=True))
        routes += [[0,GALLERY_RISE,FIT['house_rear_stair_head_z']],[0,rear,FIT['house_rear_stair_foot_z']],[0,rear,-13.5]]
        rooms += [dict(center=[0,6.5,-10.8],size=[9.2,4.4,9.4])]
        lights += [light([0,7.8,-13.8])]
        # Side eaves are small projecting roofs, not expanded foundations.
        for side in [-1,1]:
            a=[side*7.35,8.1,-2.8];b=[side*10.2,6.75,-2.8];c=[side*10.2,6.75,4.5];d1=[side*7.35,8.1,4.5]
            parts += [part('triangle',a,[.01,.01,.01],ROOF,end=b,tip=c,finish='slate'),
                      part('triangle',a,[.01,.01,.01],ROOF,end=c,tip=d1,finish='slate')]
            for z in [-2.8,4.5]:parts.append(beam([side*7.3,5.,z],[side*10.0,6.7,z],.17,WOOD))
    visual(name,parts,lights=lights,interiors=rooms,surfaces=supports,route_points=routes,material='stone')

cottage();cottage('house_e',False);cottage('house_c',False,True);cottage('stronghold_hall',False,True)

# House C's measured upper floor needs an actual attic. A separate anchored
# roof keeps every recipe coordinate bounded and avoids a solid filled wedge.
# Its max top is 36.0255*.72 above the source root, including the chimney.
parts=[];w,h,d=17.8,13.8,20.4;base=8.1-12.;roof_z=2.4
for sign in [-1,1]:
    for za,zb in [(-d*.5,0),(0,d*.5)]:
        quad=[[sign*w*.5,base,za+roof_z],[0,base+h,za+roof_z],[0,base+h,zb+roof_z],[sign*w*.5,base,zb+roof_z]]
        for color,shift,finish in [(ROOF,0,'slate'),(TIMBER,-.06,'boards')]:
            q=[[x,y+shift,z] for x,y,z in quad]
            for a,b,c in [(q[0],q[1],q[2]),(q[0],q[2],q[3])]:parts.append(part('triangle',a,[.01,.01,.01],color,end=b,tip=c,finish=finish))
for z in [-d*.5+roof_z,d*.5+roof_z]:parts.append(part('triangle',[-w*.5,base,z],[.01,.01,.01],PALE,end=[w*.5,base,z],tip=[0,base+h,z],finish='masonry'))
count=24;dx=w/count
for i in range(count):
    x=-w*.5+(i+.5)*dx;top=base+h*(1-abs(x)/(w*.5))
    parts.append(box([x,top,roof_z],[dx+.02,h*dx/(w*.5)+.20,d],TIMBER,True,collision_only=True))
    height=h*(1-abs(x)/(w*.5))
    for z in [-d*.5+roof_z,d*.5+roof_z]:parts.append(box([x,base+height*.5,z],[dx+.02,max(.01,height),.28],PALE,True,collision_only=True))
for z in [-7.6,2.4,12.4]:
    for sign in [-1,1]:parts.append(beam([sign*w*.5,base+.08,z],[0,base+h-.15,z],.14,TIMBER))
# High front projection and curved ridge ornaments are source silhouettes,
# separate from the low entrance and the supported rear bay.
parts.append(box([0,4.1,13.5],[4.8,2.7,3.0],PALE,True,finish='plain'))
roof(parts,0,5.5,13.5,7.4,2.5,4.5);windows(parts,0,4.1,15.1)
for z,sign in [(-7.8,-1),(12.6,1)]:
    for x in [-3.6,3.6]:
        parts += [beam([x,8.8,z],[x,10.1,z+sign*1.2],.20,WOOD),
                  beam([x,10.1,z+sign*1.2],[x,9.8,z+sign*2.2],.16,WOOD)]
top=36.0255*.72-values()['house_c_floor']
parts += [box([4.7,(top+7.)*.5-12.,.9],[1.45,top-7.,1.4],STONE,True),box([4.7,top-12.-.3,.9],[2.,.6,1.9],STONE,True)]
visual('house_c_roof',parts,interiors=[dict(center=[0,0,2.4],size=[16.8,14.,19.8])],material='stone')

# Source 6996187's upper stonework spans about 14.84 source units, or
# 10.68 m at the .72 fit. The 29 m length follows its 40.27-unit axis;
# its deeply buried foundation is not the exposed parapet width.
parts=[box([0,-2.1,0],[9.7,.3,29.],STONE,True,False)]
surfaces=[]
for side in [-1,1]:
    mid=side*7.25;rise=-side*(1.15/14.5)
    parts.append(box([0,-.18+abs(mid)*-1.15/14.5,mid],[9.6,.35,14.5],STONE,True,False,rise_z=rise))
    surfaces.append(surface([0,-.575,mid],9.6,14.55,rise))
    for x in [-4.95,4.95]:
        parts.append(box([x,.14,mid],[.7,1.2,14.5],STONE,True,rise_z=rise))
        parts.append(box([x,.82,mid],[.95,.18,14.5],PALE,True,rise_z=rise))
def bridge_arch_height(z):return -3.45-5.0*(min(abs(z)/8.,1.))**1.5
for x in [-4.4,4.4]:
    for z in [-13.6,13.6]:parts.append(box([x,-8.2,z],[1.6,14.3,2.2],STONE,True))
    for i in range(9):
        z=-12+i*3.;height=-1.5-bridge_arch_height(z)
        parts.append(box([x,-height*.5-1.5,z],[1.6,height,3.1],STONE,True))
# The two visible masonry faces follow the source's pointed water arch. The
# narrow ribs are visual dressing on the native stepped solid, not a second
# walking plane or an imported mesh. The lower portions can be below water.
for side in [-1,1]:
    x=side*5.22
    for i in range(16):
        a=-8.+i; b=a+1.
        rib=beam([x,bridge_arch_height(a),a],[x,bridge_arch_height(b),b],.27,PALE)
        rib['finish']='masonry';parts.append(rib)
    for z in [-8.,-6.,-4.,-2.,0.,2.,4.,6.,8.]:
        y=bridge_arch_height(z)
        joint=beam([x,y,z],[x,y+.65,z],.12,STONE)
        joint['finish']='masonry';parts.append(joint)
visual('fixed_bridge',parts,surfaces=surfaces,route_points=[[0,-1.15,-14.5],[0,0,0],[0,-1.15,14.5]],material='bridge')

# Gates, fence segments and retaining walls have real separate colliders.
visual('closed_gate',[box([0,2.4,0],[15.4,4.8,.45],IRON,True,finish='plain')]+[cone([x,4.8,0],.16,.8,.01,IRON,sides=4) for x in range(-7,8)])
visual('open_leaf',[box([0,2.4,0],[5.8,4.8,.28],IRON,True,finish='plain')],
    route_points=[[-t-2.9,0,z] for t in [-12.,-8.,-4.,0,4.,8.,12.] for z in [-8.1,8.1]])
visual('wall',[box([0,.9,0],[7.,1.8,.8],STONE,True),box([0,1.85,0],[7.3,.24,1.1],PALE,True)])
# Build-70783 M2 + its opaque masonry material prove a single retaining block.
# Recipe X=-source local Y, recipe Z=-source local X (the common M2 basis).
visual('gatewall',[box([0,7.2787,0],[7.74965,14.5574,4.45470],STONE,True)])
visual('gate',[box([0,1.15,0],[3.1,2.3,.3],IRON,True,finish='plain')])
def fence_parts(length,height,timber=False):
    pieces=[]
    for x in [-length*.5,length*.5]:
        pieces.append(box([x,height*.47,0],[.30 if timber else .20,height*.94,.32 if timber else .22],WOOD if timber else IRON,True,finish='boards' if timber else 'plain'))
        if not timber:pieces.append(cone([x,height*.92,0],.18,height*.08,.025,IRON,sides=4))
    for y in ([.72,1.78] if timber else [.48,1.92]):
        pieces.append(box([0,y,0],[length,.20 if timber else .10,.18 if timber else .12],WOOD if timber else IRON,True,finish='boards' if timber else 'plain'))
    if timber:
        pieces += [beam([-length*.5,.65,0],[length*.5,1.9,0],.105,WOOD),beam([-length*.5,1.9,.05],[length*.5,.65,.05],.105,WOOD)]
    else:
        count=max(3,round(length/.48))
        for i in range(1,count):
            x=-length*.5+length*i/count
            pieces += [box([x,1.16,0],[.065,1.9,.075],IRON,True,finish='plain'),cone([x,2.1,0],.12,.26,.01,IRON,sides=4)]
    return pieces

# Bound spans come from the four measured M2 families; long rural fences
# are timber rails, while the shorter town fences are pointed ironwork.
for name,length,height,timber,count in [('fence',8.22706,2.55476,False,3),('fence_short',3.10204,2.36888,False,1),
                                       ('fence_rail',9.21182,2.90961,True,3),('fence_long',18.09570,3.36785,True,6)]:
    visual(name,fence_parts(length,height,timber))
    visual(name+'_panel',fence_parts(length/count,height,timber))
for name,w in [('stronghold_fence',7.7),('stronghold_gate_return',16.8)]:
    wall=[box([0,1.,0],[w,2.,.85],STONE,True)]
    for i in range(math.ceil(w/1.1)):
        x=-w*.5+(i+.5)*w/math.ceil(w/1.1)
        wall += [orb([x,2.05,0],[.61,.23,.54],PALE,solid=True),cone([x,2.23,0],.13,.32,.01,STONE,sides=4)]
    for x in [-w*.5,w*.5]:wall += [box([x,1.2,0],[.65,2.4,.75],STONE,True),orb([x,2.5,0],[.42,.35,.42],PALE,solid=True)]
    visual(name,wall)
visual('signal_post',[cone([0,-.12,0],.75,.3,.75,STONE,solid=True),cone([0,.18,0],.09,5.,.07,IRON),
    box([.92,3.45,0],[1.85,1.6,.045],[.72,.72,.62],finish='weave',tint=1.)])
visual('contention',[part('beacon',[0,.2,0],[1.6,7.,1.],WARM,opacity=.20)])

# Tall tapering intact island lighthouse, assembled in physical height stages.
visual('lighthouse_base',[box([0,-2.,0],[16.,4.,22.],STONE,True),cone([0,0,0],6.6,22.,5.2,PALE,solid=True,finish='masonry')]+
    [box([x,7.,z],[3.7,14.,2.1],STONE,True) for x,z in [(-6.4,0),(6.4,0),(0,-6.4),(0,6.4)]])
visual('lighthouse_shaft',[cone([0,0,0],5.2,26.,3.9,PALE,solid=True,finish='masonry')]+
    [box([0,y,4.9],[1.2,2.4,.12],WARM,finish='plain') for y in [4,12,19]])
visual('lighthouse_upper',[cone([0,0,0],3.9,15.,3.2,PALE,solid=True,finish='masonry')]+[box([0,y,3.7],[1.,2.,.12],WARM,finish='plain') for y in [3,10]])
visual('lighthouse_lantern',[cone([0,0,0],5.7,1.,5.7,STONE,solid=True),cone([0,1.,0],4.,5.,3.8,TEAL,solid=True),
    cone([0,6.,0],6.3,5.3,.15,ROOF,solid=True,finish='slate'),cone([0,11.,0],.3,2.,.01,IRON)]+
    [box([3.8*math.cos(i*math.tau/8),3.4,3.8*math.sin(i*math.tau/8)],[.22,4.8,.22],IRON,True) for i in range(8)],lights=[light([0,3.,0],[.85,.87,.58])])
visual('broken_lighthouse',[cone([0,-2.,0],7.8,29.,5.4,STONE,solid=True,finish='masonry')]+
    [box([5.5*math.cos(i*math.tau/9),19.+(i%2)*.7,5.5*math.sin(i*math.tau/9)],[1.5,16.+i%3,1.5],STONE,True) for i in range(9)])
# Tower axis follows source local (3.68,11.47); 53.18619*.72m above WMO root.
turret=[cone([0,0,0],4.8,11.5,4.35,PALE,solid=True,finish='masonry'),
        cone([0,10.6,0],6.0,6.2,3.15,ROOF,sides=10,solid=True,finish='slate'),
        cone([0,16.8,0],3.05,3.2,3.05,PALE,solid=True,finish='plain')]
for i in range(8):
    a=i*math.tau/8;x,z=4.35*math.cos(a),4.35*math.sin(a)
    turret += [beam([x,7.5,z],[x,10.9,z],.11,TIMBER)]
for y in [4.2,8.7]:
    for x in [-2.,2.]:windows(turret,x,y,4.1)
visual('stronghold_tower',turret)
visual('stronghold_spire',[cone([0,0,0],3.05,4.,3.05,PALE,solid=True,finish='plain'),
    cone([0,3.8,0],5.1,4.6,1.95,ROOF,sides=10,solid=True,finish='slate'),
    cone([0,8.4,0],1.9,3.0,1.75,PALE,solid=True,finish='plain'),
    cone([0,11.25,0],2.65,4.3,.25,ROOF,sides=10,solid=True,finish='slate'),
    cone([0,15.5,0],.26,2.794,.015,IRON),
    cone([0,8.25,0],2.4,.25,2.4,PALE,solid=True)]+
    [box([x,2.,z],[.22,4.,.22],TIMBER,finish='boards') for x in [-2.15,2.15] for z in [-2.15,2.15]]+
    [box([0,1.9,3.07],[1.35,2.4,.08],WARM,finish='plain')])

# Dock, gangway, divided deck, hold and upper cabin support a connected ship.
visual('dock',[box([0,-.22,0],[14.,.45,25.4],WOOD,True,True,finish='boards')]+
    [cone([x,-7.,z],.45,7.5,.42,TIMBER,solid=True,finish='boards') for x in [-6.4,6.4] for z in [-11.,0,11.]]+
    [box([6.7,1.,-4.],[.18,1.8,15.],WOOD,True,finish='boards')]+
    [box([-6.7,1.,z],[.18,1.8,3.5],WOOD,True,finish='boards') for z in [-9.75,1.75]],
    route_points=[[x,.005,z] for z in [-12.,-6.,0,6.,12.6] for x in [-4.,0,4.]],material='bridge')
visual('gangway',[box([0,-.18,0],[12.,.35,30.],WOOD,True,rise_z=-.16,finish='boards')],
    surfaces=[surface([0,0,0],12.,30.,-.16)],route_points=[[0,-.16*z,z] for z in [-15.,-10.,-5.,0,5.,10.,15.]],material='bridge')
visual('side_pier',[box([0,-.22,0],[16.5,.45,7.],WOOD,True,True,finish='boards'),
    box([7.,-.22,5.],[5.,.45,9.],WOOD,True,True,finish='boards')]+
    [cone([x,-7.,z],.35,8.4,.28,TIMBER,solid=True,finish='boards') for x in [-7.2,7.2] for z in [-2.7,2.7]]+
    [beam([x,-4.,z],[x+3.,-.3,z+4.],.15,TIMBER) for x,z in [(-7.2,-2.7),(7.2,-2.7)]],
    route_points=[[-8.,.005,0],[0,.005,0],[8.,.005,0],[7.,.005,5.]],material='bridge')
def hull_skin(parts,span,prow=0):
    # Curved hull is an editable rib-and-strake recipe, not a client mesh.
    rings=[]
    for i in range(7):
        z=-span*.5+span*i/6
        taper=1 if not prow else max(.04,1-(i/6)**2.4) if prow>0 else max(.58,math.sqrt(max(0,1-(1-i/6)**2)))
        rings.append((z,[11.*taper,11.6*taper,10.4*max(.12,taper),1.8*max(.2,taper)]))
    for sign in [-1,1]:
        for i in range(6):
            z0,w0=rings[i];z1,w1=rings[i+1]
            ys=[0.,-2.6,-5.6,-7.0]
            for band in range(3):
                a=[sign*w0[band],ys[band],z0];b=[sign*w1[band],ys[band],z1]
                c=[sign*w1[band+1],ys[band+1],z1];d=[sign*w0[band+1],ys[band+1],z0]
                color=[SHIP_PAINT,[.24,.32,.29],[.19,.26,.25]][band]
                for aa,bb,cc in [(a,b,c),(a,c,d)]:parts.append(part('triangle',aa,[.02,.02,.02],color,end=bb,tip=cc,finish='boards'))
                parts.append(beam(a,b,.07,WOOD))
            parts.append(beam([sign*w0[0],.3,z0],[sign*(w0[0]+1.8),3.1,z0-.6],.16,IRON))
    for z,widths in rings:
        parts.append(beam([-widths[0],.2,z],[widths[0],.2,z],.09,WOOD))
    if prow:
        z,widths=rings[-1 if prow>0 else 0]
        for sign in [-1,1]:
            edge=[[sign*widths[k],y,z] for k,y in enumerate([0.,-2.6,-5.6,-7.])]
            for a,b in zip(edge,edge[1:]):parts.append(part('triangle',a,[.01,.01,.01],TEAL,end=b,tip=[0,-7.,z],finish='boards'))
ship=[box([x,-.22,0],[7.,.45,28.],TEAL,True,True,finish='boards') for x in [-7.5,7.5]]
ship += [box([0,-.22,z],[8.1,.45,7.],TEAL,True,True,finish='boards') for z in [-10.5,10.5]]
# Close the portions above the lower stair where there is full headroom. Keep
# a 5 m authoring-frame by 8 m opening at the upper stair rather than a
# deck-sized skylight. The hull-width fit below narrows it to about 4.1 m.
# These are real walkable deck pieces, not painted covers.
ship += [box([x,-.22,-3.],[1.5,.45,8.],TEAL,True,True,finish='boards') for x in [-3.25,3.25]]
ship += [box([0,-.22,4.],[8.,.45,6.],TEAL,True,True,finish='boards')]
ship += [box([x,.065,0],[.14,.13,13.8],WOOD,finish='boards') for x in [-4.05,4.05]]
ship += [box([0,.065,z],[8.2,.13,.14],WOOD,finish='boards') for z in [-7.05,7.05]]
ship += [box([0,-5.,0],[21.,.45,28.],WOOD,True,True,finish='boards')]
# Visible hull ribs, longitudinal stringers and deck beams are independent
# editable timber, leaving the selected source cargo and the stair aisle clear.
for sign in [-1,1]:
    for z in [-12.,-8.,-4.,4.,8.,12.]:
        ship.append(beam([sign*9.25,-4.7,z],[sign*10.25,-.55,z],.22,TIMBER))
    for y in [-3.8,-1.3]:
        ship.append(beam([sign*9.55,y,-13.5],[sign*9.55,y,13.5],.14,WOOD))
for z in [-10.5,10.5]:ship.append(beam([-10.,-.65,z],[10.,-.65,z],.18,TIMBER))
# Sparse, translucent web strands from the dated hold view. They are observer
# detail only and stay outside the stair and boarding lanes.
for side,z0 in [(-1,-11.),(1,8.)]:
    anchor=[side*9.0,-.8,z0]
    ends=[[side*9.0,-.8-3.0*t,z0+3.0*(1-t)] for t in [0.,.25,.5,.75,1.]]
    for end in ends:ship.append(beam(anchor,end,.018,[.45,.64,.55],opacity=.32))
    for fraction in [.35,.68,1.]:
        points=[[a+(b-a)*fraction for a,b in zip(anchor,end)] for end in ends]
        for a,b in zip(points,points[1:]):ship.append(beam(a,b,.015,[.45,.64,.55],opacity=.32))
for x in [-10.7,10.7]:
    # Starboard boarding aperture faces the measured side dock. Its floor is
    # the same deck; retain the hull below feet and the rails outside the gap.
    for z,length in ([(-8.5,11.),(8.5,11.)] if x>0 else [(0,28.)]):
        ship += [box([x,-2.2,z],[.65,6.,length],TEAL,True,finish='boards'),box([x,1.2,z],[.25,2.,length],IRON,True,finish='plain')]
    if x>0:ship.append(box([x,-3.,0],[.65,5.9,6.],TEAL,True,finish='boards'))
    for z in [-13,-8,-3,3,8,13]:ship.append(box([x,2.1,z],[.55,.25,.55],WOOD,finish='boards'))
ship += [cone([0,-.1,2.],.55,27.,.16,TIMBER,solid=True,finish='boards')]
for x in [-9,9]:ship += [beam([x,1.,-10.],[0,20.,2.],.055),beam([x,1.,12.],[0,20.,2.],.055)]
ship += [beam([-9.,20.,2.],[9.,20.,2.],.23),part('triangle',[-8.,19.5,2.],[.1,.1,.1],[.22,.26,.28],end=[8.,19.5,2.],tip=[1.,9.,2.],finish='weave')]
hull_skin(ship,28)
ss=stairs(ship,0,-7.,6.,0,-4.75,3.5,26,wood=True)
visual('ship_mid',ship,surfaces=[ss],interiors=[dict(center=[0,-2.4,0],size=[20.,5.,27.])],lights=[light([7.,-2.,8.],TEAL),light([-7.,-2.,-8.],TEAL)],route_points=[[9.8,0,0],[6.1,0,-7.],[0,0,-7.],[0,-4.75,6.]],material='wood')
for name,point in [('ship_bow',1),('ship_stern',-1)]:
    hull=[box([0,-.22,0],[20.,.45,24.],TEAL,True,True,finish='boards'),box([0,-5.,0],[17.,.45,24.],WOOD,True,True,finish='boards')]
    for x in [-10.,10.]:hull.append(box([x,-2.5,0],[.65,5.5,24.],TEAL,True,finish='boards'))
    hull += [box([0,-2.5,point*11.5],[20.,5.3,.7],TEAL,True,finish='boards')]
    if name=='ship_bow':
        hull=[]
        for i in range(6):
            z=-7.5+i*3.;w=11*max(.06,1-((i+.5)/6)**2.4)
            hull.append(box([0,-.22,z],[w*2,.45,3.05],TEAL,True,True,finish='boards'))
            hull.append(box([0,-4.4,z],[max(1,w*1.25),.45,3.05],WOOD,True,True,finish='boards'))
            for x in [-w,w]:hull.append(box([x,-2.0,z],[.35,4.0,3.05],TEAL,True,finish='boards'))
    hull_skin(hull,18 if name=='ship_bow' else 24,point)
    if name=='ship_stern':
        # Build-70783 aft cabin is 7.6223 m deep. The previous sixteen-metre
        # box confused the whole stern deck with the narrower cabin group.
        cabin_front,cabin_back=-.7568344,-8.3791576
        cabin_z=(cabin_front+cabin_back)*.5;cabin_depth=cabin_front-cabin_back
        for y in [5.7]:
            hull += [box([x,y,cabin_z],[6.7,.4,cabin_depth],TEAL,True,True,finish='boards') for x in [-5.15,5.15]]
            hull.append(box([0,y,-7.65],[4.,.4,1.45],WOOD,True,True,finish='boards'))
        for x in [-8.4,8.4]:hull.append(box([x,3.,cabin_z],[.45,5.8,cabin_depth],TEAL,True,finish='boards'))
        hull.append(box([0,3.,cabin_back],[17.,6.,.45],TEAL,True,finish='boards'))
        for x in [-5.4,5.4]:hull.append(box([x,3.,cabin_front],[6.1,6.,.45],TEAL,True,finish='boards'))
        # A small raised wheelhouse leaves the quarterdeck outdoors. The two
        # actual cabin elevations are the main deck and the lower hold.
        for x in [-4.,4.]:hull.append(box([x,7.6,-6.3],[.35,3.1,3.8],TEAL,True,finish='boards'))
        hull.append(box([0,7.6,-8.2],[8.,3.1,.35],TEAL,True,finish='boards'))
        for x in [-2.8,2.8]:hull.append(box([x,7.6,-4.4],[2.4,3.1,.35],TEAL,True,finish='boards'))
        roof(hull,0,9.3,-6.3,9.2,3.2,4.6)
        windows(hull,0,7.8,-8.43)
        for y in [1.4,4.4]:
            for x in [-5.6,5.6]:windows(hull,x,y,cabin_back)
        for x in [-8.7,8.7]:
            hull += [beam([x,5.9,cabin_back],[x,5.9,cabin_front],.16,WOOD),
                     beam([x,0,cabin_back],[x,4.6,cabin_back+1.8],.22,WOOD)]
        sh=stairs(hull,0,11.,-7.,0,5.9,3.1,32,wood=True)
        visual(name,hull,surfaces=[sh],interiors=[dict(center=[0,2.9,cabin_z],size=[16.,6.,cabin_depth-.4]),dict(center=[0,-2.5,0],size=[17.,5.,22.]),dict(center=[0,7.6,-6.3],size=[7.8,3.2,3.6])],lights=[light([6.,4.,-6.],TEAL),light([6.,-2.,-6.],TEAL)],route_points=[[0,0,11.],[0,5.9,-7.]],material='wood')
    else:
        hull += [beam([-6.5,.8,5.5],[-1.1,3.7,9.6],.23),beam([6.5,.8,5.5],[1.1,3.7,9.6],.23)]
        visual(name,hull,material='wood')
visual('ship_bowsprit',[beam([0,0,0],[-.043,.121,7.146],.23,WOOD),
    beam([0,-1.7,-2.0],[-.043,.121,7.146],.045,IRON),
    beam([-3.,-2.2,-3.2],[-.043,.121,7.146],.035,IRON),
    beam([3.,-2.2,-3.2],[-.043,.121,7.146],.035,IRON)],material='wood')
visual('ship_rig',[cone([0,0,0],.24,18.306,.05,TIMBER,finish='boards'),beam([-9,5,0],[9,5,0],.18),
    beam([-7,13,0],[7,13,0],.14),part('triangle',[-8,4.8,0],[.1,.1,.1],[.22,.26,.28],end=[8,4.8,0],tip=[2,-5,0],finish='weave'),
    part('triangle',[-6,12.8,0],[.1,.1,.1],[.20,.23,.25],end=[6,12.8,0],tip=[-2,6.,0],finish='weave')])

# Transform the measured hull beam and raised-deck delta together with every
# native support, room and route. The hatch/stair remain native adaptations.
for recipe in visuals:
    family=recipe['id'].split(':')[1]
    if family not in ('ship_mid','ship_bow','ship_stern'):continue
    for p in recipe['parts']:
        if p['color']==TEAL:p['color']=SHIP_PAINT.copy()
        if p['primitive']=='box' and p['center'][1]<0 and p['size'][1]>3:
            p['collision_only']=True
        for key in ('center','end','tip'):
            if key in p:p[key][0]*=.82
        if p['primitive'] not in ('beam','triangle'):p['size'][0]*=.82
    for key in ('surfaces','interiors'):
        for p in recipe.get(key,[]):p['center'][0]*=.82;p['size'][0]*=.82
    for point in recipe.get('route_points',[]):point[0]*=.82
    if family!='ship_stern':continue
    ratio=((14.495-9.286)*.72)/5.9
    for p in recipe['parts']:
        if p['center'][1]<=0:continue
        for key in ('center','end','tip'):
            if key in p:p[key][1]*=ratio;p[key][0]*=.85
        if p['primitive'] not in ('beam','triangle'):
            p['size'][1]*=ratio;p['size'][0]*=.85
    for p in recipe.get('surfaces',[]):
        p['center'][1]*=ratio;p['rise_z']*=ratio
    for p in recipe.get('interiors',[]):
        if p['center'][1]>0:p['center'][1]*=ratio;p['size'][1]*=ratio;p['size'][0]*=.85
    for point in recipe.get('route_points',[]):point[1]*=ratio

# Mine segments expose a lower air volume; their caps are separate from the
# continuous terrain roof. The topology is fitted from the five source portals.
visual('mine_entry_ramp',[box([0,-.22,0],[10.2,.44,20.],STONE,True,rise_z=-.13,finish='mineral')]+
    [box([x,3.5,0],[1.2,8.,20.],STONE,True,rise_z=-.13,finish='mineral') for x in [-4.9,4.9]],
    surfaces=[surface([0,0,0],9.6,20.1,-.13)],route_points=[[0,1.3,-10.],[0,-1.3,10.]],material='crypt')
mine=[box([0,-.3,0],[8.,.6,20.],STONE,True,True,finish='mineral'),box([0,5.4,0],[8.8,.8,20.],STONE,True,finish='mineral')]
for x in [-4.1,4.1]:mine.append(box([x,2.4,0],[.6,5.4,20.],STONE,True,finish='mineral'))
for side in [-1,1]:
    for z in [-7.5,-2.,4.,8.]:
        mine.append(orb([side*4.2,2.3,z],[.8,2.4,1.9],STONE,solid=True,finish='mineral'))
        mine.append(orb([side*2.3,5.0,z+1.],[1.6,.8,1.8],STONE,solid=True,finish='mineral'))
for z in [-9.,-3.,3.,9.]:
    for x in [-3.55,3.55]:mine.append(box([x,2.25,z],[.45,4.5,.5],WOOD,True,finish='boards'))
    mine.append(box([0,4.6,z],[7.4,.45,.55],WOOD,True,finish='boards'))
for x in [-.95,.95]:mine.append(box([x,.035,0],[.08,.07,20.],IRON,finish='plain'))
mine+=lamp([3.5,2.8,1.])
visual('mine_segment',mine,lights=[light([3.4,2.8,1.])],interiors=[dict(center=[0,2.4,0],size=[8.,5.2,20.])],material='crypt')
visual('mine_open_segment',[box([0,-.3,0],[8.,.6,20.],STONE,True,True,finish='mineral'),box([0,5.4,0],[8.8,.8,20.],STONE,True,finish='mineral')],material='crypt')
room=[box([0,-.25,0],[26.,.5,26.],STONE,True,True,finish='mineral'),box([0,7.,0],[26.,.8,26.],STONE,True,finish='mineral')]
for x in [-8.,8.]:
    for z in [-8.,8.]:room.append(cone([x,0,z],.85,7.,.65,STONE,solid=True,finish='mineral'))
room+=[orb([-7.,.6,5.],[3.4,.9,3.],IRON,solid=True,finish='mineral'),box([8.,.8,-8.],[3.,1.6,2.],WOOD,True,finish='boards')]
visual('mine_room',room,lights=[light([-8.,3.,-8.]),light([8.,3.,8.])],interiors=[dict(center=[0,3.2,0],size=[25.,7.,25.])],material='crypt')
visual('mine_room_wall',[box([0,3.4,0],[1.8,7.4,8.8],STONE,True,finish='mineral')]+
    [orb([-.8,2.+i,(-1 if i%2 else 1)*2.4],[.8,2.,1.6],STONE,solid=True,finish='mineral') for i in range(3)],material='crypt')
visual('mine_entrance',[box([x,4.,0],[1.2,8.,1.8],WOOD,True,finish='boards') for x in [-5.1,5.1]]+
       [box([0,8.,0],[12.,1.2,1.8],WOOD,True,finish='boards'),part('roof',[0,8.6,0],[14.,4.2,7.],ROOF,solid=True,finish='slate')]+
       [beam([-5.,5.,0],[-2.,8.,0],.4),beam([5.,5.,0],[2.,8.,0],.4)])

# Visible M2 families: individual numeric placements retain source IDs/scales.
# 57.838-source-unit pine04, normalized 1.8. Irregular drooping boughs leave
# the lower trunk open. A second observer prop keeps every endpoint bounded.
pine=[cone([0,-2.04645488,0],.44,22.1,.16,TIMBER,finish='bark'),
      cone([0,0,0],.44,20.05354512,.16,TIMBER,solid=True,collision_only=True)]
crown=[cone([0,0,0],.16,10.08578618,.025,TIMBER,finish='bark')]
for i in range(10):
    y=10.+i*2.1;r=5.15*(1-(i/11)**1.25)
    target=pine if y<19 else crown;lift=0 if y<19 else 20
    for j in range(5):
        a=j*math.tau/5+i*1.81;reach=r*(.77+.21*math.sin(i*3+j*2)**2)
        base=[0,y-lift,0];tip=[reach*math.cos(a),y-lift-.9,reach*math.sin(a)]
        target.append(beam(base,tip,.07,TIMBER))
        tip2=[reach*1.12*math.cos(a),y-lift-2.1,reach*1.12*math.sin(a)]
        target += [part('leaf',[base[0],base[1]+.3,base[2]],[.7,.25,.06],[.14+i*.003,.235+i*.003,.16+i*.002],end=tip2,finish='foliage'),
                   part('triangle',[reach*.25*math.cos(a-.6),y-lift+.1,reach*.25*math.sin(a-.6)],[.01,.01,.01],[.13,.22,.15],end=tip2,tip=[reach*.7*math.cos(a+.35),y-lift-.6,reach*.7*math.sin(a+.35)],finish='foliage')]
crown.append(cone([0,9.1,0],1.0,.98578618,.015,[.16,.25,.17],finish='foliage'))
visual('pine',pine);visual('pine_upper',crown)
visual('oak',[cone([0,0,0],.72,11.,.28,TIMBER,solid=True,finish='bark')]+[orb([math.cos(i)*4.,10.+i%3,math.sin(i)*4.],[4.3,3.8,4.], [.17,.25,.15],finish='foliage') for i in range(6)])
visual('bush',[part('canopy',[math.sin(i)*.8,.6,math.cos(i)*.7],[1.2,.9,1.], [.18,.25,.13],finish='foliage') for i in range(3)])
visual('stump',[cone([0,0,0],.75,1.5,.6,WOOD,solid=True,finish='bark')]+[beam([0,.5,0],[math.cos(i)*1.4,.1,math.sin(i)*1.4],.2) for i in range(5)])
for name,height in [('reeds',1.9),('grass',.8),('vines',2.8)]:
    visual(name,[part('leaf',[math.cos(i)*.5,0,math.sin(i)*.5],[.10,.15,.03],[.28,.33,.15],end=[math.cos(i)*.9,height*(.7+i%3*.15),math.sin(i)*.9],finish='foliage') for i in range(12)])
visual('rock',[orb([-.5,.2,0],[2.8,2.,2.3],STONE,solid=True,finish='mineral'),orb([1.5,.1,.5],[1.8,1.2,1.6],[.36,.39,.35],solid=True,finish='mineral')])
visual('rubble',[orb([math.cos(i)*1.6,.2,math.sin(i)*1.4],[.7,.5,.6],STONE,solid=True,finish='mineral') for i in range(7)])
visual('coal',[orb([0,.3,0],[3.,1.5,2.5],[.10,.12,.11],solid=True,finish='mineral')])
visual('mound',[orb([0,.1,0],[1.0,.3,2.], [.23,.22,.17],finish='mineral')])
visual('grave',[box([0,1.1,0],[1.5,2.2,.5],STONE,True),cone([0,2.1,0],.8,.6,.6,STONE,sides=4),box([0,1.6,.28],[.65,.08,.02],PALE)])
visual('crate',[box([0,.411,0],[.874,.822,.896],WOOD,True,True,finish='boards')]+[beam([-.437,y,-.45],[.437,.822-y,-.45],.04) for y in [0,.822]])
visual('barrel',[cone([0,0,0],.65,1.2864,.56,WOOD,solid=True,finish='boards')]+[cone([0,y,0],.66,.08,.66,IRON) for y in [.15,1.08]])
visual('flotsam',[box([0,.06,0],[3.4,.12,1.3],WOOD,finish='boards')])
visual('paper',[box([0,.01,0],[.5,.02,.7],[.67,.62,.46],finish='weave')])
visual('bottle',[cone([0,0,0],.19,.55,.08,TEAL),cone([0,.55,0],.07,.18,.06,TEAL)])
visual('candle',[cone([0,0,0],.12,.5,.10,PALE),part('flame',[0,.5,0],[.11,.3,.11],WARM,motion=6)])
visual('lantern',lamp([0,.7,0]),lights=[light([0,.7,0])])
visual('lamp',[cone([0,0,0],.18,5.,.10,IRON,solid=True),beam([0,5.,0],[1.2,5.,0],.1,IRON)]+lamp([1.2,4.7,0]),lights=[light([1.2,4.7,0])])
visual('chair',[box([0,.56,0],[1.238,.13,1.084],WOOD,True,finish='boards'),box([0,1.06,-.48],[1.238,.88,.13],WOOD,True,finish='boards')]+[box([x,.23,z],[.11,.46,.11],WOOD,True,finish='boards') for x in [-.48,.48] for z in [-.4,.4]])
visual('table',[box([0,.99,0],[1.9375,.15,2.3338],WOOD,True,finish='boards')]+[box([x,.45,z],[.14,.9,.14],WOOD,True,finish='boards') for x in [-.78,.78] for z in [-.95,.95]])
visual('bench',[box([0,.59,0],[1.3819,.11,.5024],WOOD,True,finish='boards')]+[box([x,.27,0],[.18,.54,.43],WOOD,True,finish='boards') for x in [-.48,.48]])
visual('shelf',[box([-.0476,.07,.032],[3.7328,.115,.826],WOOD,True,finish='boards')]+
    [beam([x,-.50,-.28],[x,0,.35],.09,TIMBER) for x in [-1.3,1.3]])
visual('bed',[box([0,.45,0],[3.6,.7,2.89],WOOD,True,finish='boards'),box([0,.87,0],[3.3,.18,2.7],TEAL,finish='weave'),
    box([0,1.1,-.94],[3.0,.28,.75],PALE,finish='weave'),box([0,1.35,-1.37],[3.6,1.76,.15],WOOD,True,finish='boards')])
visual('rug',[box([0,.015,0],[3.2,.025,4.5],[.35,.17,.22],finish='weave'),box([0,.031,0],[2.8,.01,4.1],[.28,.30,.27],finish='weave')])
visual('books',[box([.05*math.sin(i),.08+i*.12,0],[.7,.10,.45],[.22+i*.045,.18,.12+i*.02],finish='boards') for i in range(4)])
visual('mug',[cone([0,0,0],.12,.22,.14,PALE),cone([0,.22,0],.11,.01,.11,TIMBER)])
visual('bowl',[cone([0,0,0],.13,.23,.35,WOOD),cone([0,.23,0],.29,.015,.29,TIMBER)])
visual('apple',[orb([0,.09,0],[.10,.10,.10],[.47,.17,.10]),beam([0,.18,0],[.025,.23,0],.015,WOOD)])
visual('sack',[orb([0,.5,0],[.52,.6,.5],[.39,.34,.23],solid=True,finish='weave'),cone([0,1.,0],.18,.2,.1,WOOD,finish='weave')])
visual('cannon',[box([0,1.,.8],[4.4,1.,5.6],WOOD,True,finish='boards'),
    beam([0,2.8,1.],[0,3.4,-2.95],.80,IRON),cone([0,1.4,.7],1.1,1.5,1.1,IRON,solid=True),
    orb([0,3.05,.8],[1.4,1.35,1.3],IRON,solid=True),beam([0,2.8,1.],[0,2.7,3.45],.45,IRON),
    orb([0,3.1,-.975],[.8,.9,2.775],IRON,solid=True,collision_only=True),
    orb([0,2.75,2.2],[.45,.5,1.7],IRON,solid=True,collision_only=True),
    orb([0,3.4,-3.75],[.58,.58,.012],[.035,.045,.045])]+
    [orb([x,.95,z],[.35,.98,.98],WOOD,solid=True,finish='boards') for x in [-2.5,2.5] for z in [-1.1,2.5]])
visual('torch',[beam([0,-.2,0],[0,1.1,.4],.15,IRON),part('flame',[0,1.1,.4],[.45,.9,.45],WARM,motion=6)],lights=[light([0,1.5,.4])])
rail_unit=11.295457/8
visual('track',[box([x,.10,-.345527],[.13,.14,11.295457],IRON,finish='plain') for x in [-1.55,1.55]]+[box([0,.05,-.345527+z],[4.35506,.10,.25],WOOD,finish='boards') for z in [-4.5,-3.,-1.5,0,1.5,3.,4.5]])
for index in range(-3,4):
    slope=index*.20
    # Short sections follow the actual native grade; these are observer rails,
    # with no hidden collider bridging the air over a dip in the ground.
    visual('track_grade_'+str(index+3),[
        box([x,.10,0],[.13,.14,rail_unit*1.045],IRON,rise_z=[slope,slope],finish='plain') for x in [-1.55,1.55]]+[
        box([0,.05+slope*z,z],[4.35506,.10,.22],WOOD,finish='boards') for z in [-.36*rail_unit,.36*rail_unit]])
visual('wheel',[beam([0,1.4,0],[1.4*math.cos(i*math.tau/12),1.4+1.4*math.sin(i*math.tau/12),0],.07) for i in range(12)]+
       [beam([1.4*math.cos(i*math.tau/12),1.4+1.4*math.sin(i*math.tau/12),0],[1.4*math.cos((i+1)*math.tau/12),1.4+1.4*math.sin((i+1)*math.tau/12),0],.1,IRON) for i in range(12)])
for name in ['wagon','minecart']:
    p=[box([0,1.0,0],[3.4,.3,5.2],WOOD,True,True,finish='boards')]+[box([x,1.8,0],[.18,1.6,5.2],WOOD,True,finish='boards') for x in [-1.6,1.6]]
    for x in [-1.8,1.8]:
        for z in [-1.7,1.7]:p+= [orb([x,.75,z],[.20,.8,.8],IRON,solid=True)]
    visual(name,p)
visual('barricade',[beam([x-1,0,-.8],[x+1,2.5,.8],.24) for x in [-2,0,2]]+[box([0,1.,0],[7.,.5,.4],WOOD,True,finish='boards')])
visual('shed',[box([0,-.1,0],[7.,.2,8.],STONE,True,True)]+[box([x,2.8,z],[.5,5.6,.5],WOOD,True,finish='boards') for x in [-3,3] for z in [-3.5,3.5]]+
    [part('roof',[0,5.5,0],[8.,3.,9.],ROOF,solid=True,finish='slate'),box([0,2.,-3.5],[6.,4.,.3],WOOD,True,finish='boards')])
for name,w,d,h in [('stable_short',20.41362,8.29337,9.92463),('stable_long',28.11148,8.37530,9.63507)]:
    # These two source assets are open plank lean-tos, not gabled buildings.
    stable=[]
    for side in [-1,1]:
        for z,y in [(-d*.42,h-1.),(d*.42,h*.63)]:
            stable.append(box([side*(w*.5-.6),y*.5,z],[.5,y,.5],WOOD,True,finish='boards'))
        stable.append(beam([side*(w*.5-.6),1.,-d*.42],[side*(w*.5-.6),h*.63,d*.42],.20,TIMBER))
    slope=-.34
    for i in range(14):
        x=-w*.5+(i+.5)*w/14
        stable.append(box([x,h-1.5+(i%3)*.08,0],[w/14-.09,.2,d],WOOD,True,rise_z=slope,finish='boards'))
        stable.append(box([x,h*.33,-d*.43],[w/14-.09,h*.66,.20],WOOD,True,finish='boards'))
    for z in [-d*.43,d*.43]:stable.append(beam([-w*.5,h-1.5+slope*z,z],[w*.5,h-1.5+slope*z,z],.18,TIMBER))
    visual(name,stable)
visual('rowboat',[box([0,.5,0],[2.3,.3,5.8],WOOD,True,True,finish='boards')]+[box([x,.9,0],[.3,.8,5.8],WOOD,True,finish='boards') for x in [-1.2,1.2]]+[box([0,.8,z],[2.4,.2,.5],WOOD,True,True,finish='boards') for z in [-1.6,0,1.6]])
# Build 70783 model 304843: its long local Y axis spans about 19 units,
# with a 4.68-unit deck and low open railings. The native support and posts
# are separate from the visible planking, leaving water beneath the bridge.
footbridge=[box([0,.06,.05],[4.68,.52,18.8],WOOD,True,True,finish='boards')]
for i in range(22):
    z=-9.24+(i+.5)*18.58/22
    footbridge.append(box([0,.33,z],[4.62,.055,.79],WOOD,finish='boards'))
for x in [-2.52,2.52]:
    for z in [-8.4,-5.7,-2.8,0.,2.8,5.7,8.4]:
        footbridge.append(box([x,.83,z],[.22,1.30,.22],TIMBER,True,finish='boards'))
    footbridge.append(box([x,1.46,0],[.20,.19,17.0],WOOD,True,finish='boards'))
    for side in [-1,1]:
        footbridge.append(beam([x,-.12,side*4.4],[x,-2.38,side*9.35],.16,TIMBER))
visual('footbridge',footbridge,material='bridge')
wheel=[]
for i in range(20):
    a=i*math.tau/20;b=(i+1)*math.tau/20
    for z in [-4.2,4.2]:wheel += [beam([10.17*math.cos(a),3.614+10.17*math.sin(a),z],[10.17*math.cos(b),3.614+10.17*math.sin(b),z],.24),beam([0,3.614,z],[10.17*math.cos(a),3.614+10.17*math.sin(a),z],.20)]
    x,y=10.*math.cos(a),3.614+10.*math.sin(a)
    wheel.append(beam([x,y,-4.7],[x,y,4.7],.32))
    aa=[9.5*math.cos(a),3.614+9.5*math.sin(a),-4.6];bb=[10.7*math.cos(a),3.614+10.7*math.sin(a),-4.6]
    cc=[bb[0],bb[1],4.6];dd=[aa[0],aa[1],4.6]
    wheel += [part('triangle',aa,[.02,.02,.02],WOOD,end=bb,tip=cc,finish='boards'),part('triangle',aa,[.02,.02,.02],WOOD,end=cc,tip=dd,finish='boards')]
wheel += [beam([0,3.614,-8.14],[0,3.614,8.14],.45),orb([0,3.614,4.4],[.65,.65,.25],IRON)]
visual('waterwheel',wheel)
visual('windpump',[box([x,5.,0],[.35,10.,.35],WOOD,True,finish='boards') for x in [-1.2,1.2]]+[beam([-1.2,0,0],[1.2,10.,0],.15),beam([1.2,0,0],[-1.2,10.,0],.15)]+
       [beam([0,10.,0],[4.*math.cos(i*math.tau/6),10+4.*math.sin(i*math.tau/6),0],.28) for i in range(6)])
visual('well',[cone([0,-.2,0],3.3,2.7,3.3,STONE,solid=True),cone([0,2.5,0],2.5,.1,2.5,IRON)]+
    [box([x,5.,0],[.32,7.,.32],WOOD,True,finish='boards') for x in [-3.2,3.2]]+
    [part('roof',[0,8.,0],[8.9,2.6,7.46],ROOF,solid=True,finish='slate'),beam([-3.2,6.8,0],[3.2,6.8,0],.20,WOOD),beam([0,6.8,0],[0,1.5,0],.06,TIMBER)])
visual('sign',[box([0,2.,0],[.2,4.,.2],WOOD,True,finish='boards'),box([0,3.,0],[2.5,1.,.2],WOOD,True,finish='boards')])
visual('cage',[box([0,-.1,0],[2.,.2,2.],IRON,True,True)]+[box([x,1.4,z],[.08,2.8,.08],IRON,True,finish='plain') for x in [-1.,-.5,0,.5,1.] for z in [-1.,1.]])
visual('gibbet',[box([0,3.4,0],[.4,6.8,.4],WOOD,True,finish='boards'),beam([0,6.5,0],[2.,6.5,0],.18),beam([2.,6.5,0],[2.,3.8,0],.03)])
visual('trough',[box([0,.5,0],[3.5,1.,1.4],WOOD,True,finish='boards')])
visual('cauldron',[orb([0,.9,0],[1.2,.8,1.2],IRON,solid=True),cone([0,1.4,0],1.05,.15,1.05,TEAL)])
# An editable tapered sheet, guided by the pinned waterfall's broad lower
# spread and narrower upper bands. The dimensions include the existing 4.4
# normalization used by each source placement; the shader animates the flow.
falls=[]
levels=[(-.058,4.06,.40),(2.5,3.70,.82),(5.,3.05,1.70),(7.5,2.60,2.56),
        (10.,2.50,3.45),(12.5,2.35,4.50),(15.,2.24,5.50),(17.4,2.22,7.0),(19.44,2.20,8.3)]
for i,((y0,w0,z0),(y1,w1,z1)) in enumerate(zip(levels,levels[1:])):
    for j in range(4):
        left=-1+j*.5;right=left+.5
        a=[left*w0,y0,z0];b=[right*w0,y0,z0];c=[right*w1,y1,z1];d=[left*w1,y1,z1]
        color=[.47,.64,.67] if j in (0,3) else [.54,.72,.74]
        opacity=.49 if j in (0,3) else .72
        falls += [part('triangle',a,[.02,.02,.02],color,end=b,tip=c,finish='waterfall',opacity=opacity),
                  part('triangle',a,[.02,.02,.02],color,end=c,tip=d,finish='waterfall',opacity=opacity)]
visual('waterfall',falls)
visual('ripples',[orb([.159,.2086,-7.637],[16.08,.025,12.263],[.61,.69,.65],opacity=.12)])
rainbow=[]
# The source effect is a broad partial arc: one end reaches the low edge and
# the other terminates high above the cut. Build translucent editable color
# ribbons within its measured envelope, with both faces visible from below.
for band,color in enumerate([[.8,.23,.2],[.86,.59,.19],[.74,.76,.29],[.26,.61,.34],[.23,.49,.71],[.53,.35,.69]]):
    outer_x,outer_y=19.60-band*.56,19.83-band*.56
    inner_x,inner_y=outer_x-.56,outer_y-.56
    for i in range(24):
        a=i*2.06/24;b=(i+1)*2.06/24
        q=lambda r,h,t:[5.22-r*math.cos(t),h*math.sin(t),0]
        p0,p1,p2,p3=q(outer_x,outer_y,a),q(outer_x,outer_y,b),q(inner_x,inner_y,b),q(inner_x,inner_y,a)
        for x,y,z in [(p0,p1,p2),(p0,p2,p3),(p2,p1,p0),(p3,p2,p0)]:
            rainbow.append(part('triangle',x,[.02,.02,.02],color,end=y,tip=z,finish='plain',opacity=.19))
visual('rainbow',rainbow)
visual('lamp_short',[box([0,.75,0],[.5,1.5,.5],STONE,True)]+lamp([0,1.55,0]),lights=[light([0,1.55,0])])
visual('mailbox',[box([0,.65,0],[.18,1.3,.18],IRON,True,finish='plain'),box([0,1.55,0],[1.05,.55,.75],TEAL,True,finish='boards'),box([.3,1.95,0],[.12,.5,.08],WOOD)])
# 308869 is a roofless, fractured House C, not an intact roof emerging
# from the cliff. Its source envelope is about 19.6 x 32.1 x 23.5 m at
# this fit. Irregular surviving frames remain separate editable pieces.
ruin=[box([x,5.,z],[.8,10.,10.],PALE,True,finish='plain') for x in [-9.8,9.8] for z in [-10.,1.]]
ruin += [box([0,3.,-15.],[20.,6.,1.2],STONE,True),box([-6.5,8.,-15.],[6.,10.,.8],PALE,True,finish='plain'),
    part('roof',[-5.,12.,-9.],[9.2,5.5,11.5],ROOF,solid=True,finish='slate')]
for x in [-9.9,9.9]:
    for z in [-14.,-4.,6.,14.]:
        top=19.8 if z in [-4.,6.] else 15.4
        ruin.append(beam([x,0,z],[x+(0.4 if z>0 else -.3),top,z],.24,TIMBER))
    ruin += [beam([x,8.,-14.],[x,9.4,10.],.18,TIMBER),
             beam([x,10.,-4.],[x,17.5,6.],.18,TIMBER)]
ruin += [beam([-9.7,10.,6.],[-2.,3.,12.],.22,TIMBER),
         beam([9.7,12.,-4.],[3.,4.,2.],.22,TIMBER)]
for i in range(9):ruin.append(orb([math.sin(i)*8.,.15,math.cos(i*2)*13.],[1.,.5,.8],STONE,solid=True,finish='mineral'))
visual('ruin',ruin)
# Raised companion keeps the tall fragmented gables within per-part limits.
ruin_upper=[]
for z in [-4.,6.]:
    ruin_upper += [beam([-9.9,9.8,z],[0,13.2,z],.25,TIMBER),
                   beam([9.9,9.8,z],[2.7,11.9,z],.25,TIMBER)]
visual('ruin_upper',ruin_upper)
visual('wreck',[box([x,-1.,0],[.6,5.,27.],WOOD,True,finish='boards') for x in [-8.,8.]]+[box([0,-3.,0],[16.,.4,27.],WOOD,True,True,finish='boards'),beam([0,-2.,0],[5.,14.,5.],.65)])
visual('wall_foundation',[box([0,15.,0],[4.8,30.,12.],STONE,True)]+
    [box([x,12.,0],[1.5,24.,3.],STONE,True) for x in [-2.8,2.8]])
curtain=[box([0,9.6,0],[4.8,19.2,9.],STONE,True),box([0,19.3,0],[5.8,.7,9.4],PALE,True)]
for z in [-3.6,0,3.6]:curtain.append(box([0,20.,z],[6.1,1.5,1.8],STONE,True))
for sign in [-1,1]:
    curtain += [box([sign*2.9,8.,0],[1.8,16.,2.2],STONE,True),cone([sign*2.9,16.,0],1.5,3.,.12,ROOF,sides=4)]
    for y in [5.,11.,16.]:curtain.append(box([sign*2.43,y,2.5],[.05,2.7,.55],IRON,finish='plain'))
visual('great_wall',curtain)
tower=[box([0,12.5,0],[18.,25.,18.],STONE,True),box([0,1.,0],[23.,2.,23.],STONE,True)]
for x in [-9.,9.]:
    for z in [-9.,9.]:tower += [box([x,11.,z],[3.5,22.,3.5],STONE,True),cone([x,20.,z],2.5,8.,.1,ROOF,sides=4)]
for y in [5.,12.,19.]:
    for x in [-4.5,4.5]:tower += [box([x,y,9.02],[1.25,3.4,.1],IRON,finish='plain'),box([9.02,y,x],[.1,3.4,1.25],IRON,finish='plain')]
visual('wall_tower',tower)
visual('wall_tower_roof',[box([0,-.6,0],[20.,1.2,20.],PALE,True),cone([0,0,0],14.8,20.,.12,ROOF,sides=4,solid=True,finish='slate'),
    cone([0,20.,0],.3,4.,.01,IRON)]+[beam([x,0,z],[0,19.8,0],.15,IRON) for x in [-10.,10.] for z in [-10.,10.]])

# Source start footage distinguishes the stone/torch compound from the
# timber dock gate and its two red standards. Closed-gate admission remains
# a native invisible collision volume, released by the shared match owner.
def dock_gate_parts(width):
    gate=[box([0,2.4,0],[width,4.8,.45],WOOD,True,collision_only=True)]
    for x in [-width*.48,0,width*.48]:gate.append(box([x,.95,0],[.28,1.9,.28],TIMBER,finish='boards'))
    for y in [.5,1.35]:gate.append(box([0,y,0],[width,.20,.22],WOOD,finish='boards'))
    gate += [beam([-width*.46,.48,0],[-.25,1.35,0],.11,TIMBER),
             beam([width*.46,.48,0],[.25,1.35,0],.11,TIMBER)]
    return gate
visual('stronghold_closed_gate',[box([0,2.4,0],[15.4,4.8,.45],IRON,True,collision_only=True)])
visual('stronghold_open_leaf',[box([0,2.4,0],[5.8,4.8,.28],IRON,True,collision_only=True)],
    route_points=[[-t-2.9,0,z] for t in [-12.,-8.,-4.,0,4.,8.,12.] for z in [-8.1,8.1]])
visual('landing_closed_gate',dock_gate_parts(15.4))
visual('landing_open_leaf',dock_gate_parts(5.8),
    route_points=[[-t-2.9,0,z] for t in [-12.,-8.,-4.,0,4.,8.,12.] for z in [-8.1,8.1]])
visual('landing_standard',[cone([0,0,0],.45,.35,.35,STONE,solid=True),
    cone([0,.35,0],.17,5.8,.12,TIMBER,finish='boards'),
    box([.62,3.72,0],[1.12,2.95,.08],[.95,.95,.95],finish='weave',tint=1.),
    part('triangle',[.06,2.25,0],[.01,.01,.01],[.95,.95,.95],end=[1.18,2.25,0],tip=[.7,1.82,0],finish='weave',tint=1.),
    cone([0,6.1,0],.27,.48,.02,IRON,sides=4)])
visual('stronghold_gate_torch',[box([0,.8,0],[1.0,1.6,1.0],STONE,True),
    cone([0,1.6,0],.65,.45,.46,PALE,solid=True),
    cone([0,2.05,0],.38,.62,.55,IRON),
    part('flame',[0,2.55,0],[.55,1.05,.55],WARM,motion=6)],lights=[light([0,2.7,0])])

# Separate 308640 from the generic horizontal rail. Dimensions are the pinned
# bind-pose extent; board holes and footings are an editable approximation.
# Keep the existing conservative central collision until source collision is
# established; the visible broken ends remain observer detail.
worgen_barricade=[box([0,1.,0],[7.,.5,.4],WOOD,True,collision_only=True)]
for i in range(7):
    x=-4.2+i*1.35
    worgen_barricade += [beam([x,.05,-1.5],[x+.35,3.2,1.1],.22,TIMBER),
        box([x,2.35,.55],[1.12,2.1,.18],WOOD,finish='boards')]
worgen_barricade += [beam([-4.6,.1,-1.7],[4.8,.1,-1.7],.24,TIMBER),
    beam([-4.6,3.45,.9],[4.7,3.7,.9],.23,TIMBER),
    beam([-4.3,.15,-1.9],[-5.,4.2,1.1],.16,TIMBER),
    beam([3.7,.1,-1.9],[4.6,4.4,1.1],.16,TIMBER)]
visual('worgen_barricade',worgen_barricade)

# The waterfall cut uses three different source rock families, not one
# repeated boulder. These low-poly procedural forms use their measured
# bind-pose envelopes; collision cores and the flat standing patch are native
# approximations. The ground and wall recipes compensate for large source
# placement scales so they remain within the ordinary instance-scale limit.
def rock_face(a,b,c,light=1.):
    return part('triangle',a,[.02,.02,.02],[v*light for v in STONE],end=b,tip=c,finish='mineral')

# The previous ellipsoid left the corners of the rectangular collision-only
# standing patch visibly unsupported. The smaller plateau and its surrounding
# bevel are now one closed, faceted skin over a matching native support. Its
# dimensions still fit the measured ground-rock envelope; the flat patch is
# an explicit native gameplay approximation, not a copied source mesh.
cx,cz=-.008,.104
top=[[-.05,-.95],[.80,-.95],[1.65,-.95],[1.65,0],
     [1.65,.95],[.80,.95],[-.05,.95],[-.05,0]]
edge=[[-1.92,-1.50],[.05,-1.66],[1.96,-1.48],[2.125,.06],
      [1.88,1.53],[-.08,1.66],[-1.98,1.48],[-2.125,-.09]]
low=[[-1.43,-1.12],[0,-1.27],[1.48,-1.10],[1.65,0],
     [1.48,1.14],[0,1.24],[-1.47,1.10],[-1.64,0]]
upper=[[cx+x,1.424,cz+z] for x,z in top]
middle=[[cx+x,.17+(.06 if i%3==0 else -.03),cz+z] for i,(x,z) in enumerate(edge)]
bottom=[[cx+x,-.708,cz+z] for x,z in low]
ground=[]
for i in range(8):
    j=(i+1)%8
    ground += [rock_face([cx+.80,1.424,cz],upper[i],upper[j],1.03),
               rock_face(upper[i],middle[i],middle[j],.95+.025*(i%3)),
               rock_face(upper[i],middle[j],upper[j],1.01),
               rock_face(middle[i],bottom[i],bottom[j],.92+.02*(i%3)),
               rock_face(middle[i],bottom[j],middle[j],.96),
               rock_face([cx,-.708,cz],bottom[j],bottom[i],.89)]
ground += [box([cx,.159,cz],[3.40,1.73,2.70],STONE,True,finish='plain',collision_only=True),
           box([cx+.80,.359,cz],[1.70,2.13,1.90],STONE,True,True,finish='plain',collision_only=True)]
visual('waterfall_rock_ground',ground)

# Broken shoulder facets and an offset point replace the regular cone. Close
# the submerged base as well, so the rock has an underside when diving nearby.
pillar=[]
cx,cz=-.754,-.164
outer=[[-6.68,-4.4],[-4.2,-7.4],[.4,-8.5],[5.3,-6.5],
       [6.68,-.7],[4.8,5.9],[-.2,7.9],[-5.3,5.6]]
ring=[[cx+x,-1.62,cz+z] for x,z in outer]
shoulder=[[cx+x*f,2.3+(i%3)*.45,cz+z*f] for i,((x,z),f) in
          enumerate(zip(outer,[.72,.74,.68,.71,.76,.69,.73,.70]))]
tip=[cx+.35,9.98,cz-.20]
for i in range(8):
    j=(i+1)%8
    pillar += [rock_face(ring[i],ring[j],shoulder[j],.94+.025*(i%3)),
               rock_face(ring[i],shoulder[j],shoulder[i],.98),
               rock_face(shoulder[i],shoulder[j],tip,1.02-.02*(i%3)),
               rock_face([cx,-1.62,cz],ring[j],ring[i],.88)]
pillar.append(box([cx,2.55,cz],[6.0,8.0,8.0],STONE,True,finish='plain',collision_only=True))
visual('waterfall_rock_pillar',pillar)

visual('waterfall_rock_wall',[
    orb([-.557,.820,1.424],[5.007,5.280,6.861],STONE,finish='mineral'),
    box([-.557,.820,1.424],[7.00,8.40,9.40],STONE,True,finish='plain',collision_only=True)])

# Reuse project-authored powerup recipes without introducing another runtime pack.
spec=importlib.util.spec_from_file_location('powerups',HERE.parents[2]/'tools/battlegrounds/author_powerups.py')
powerups=importlib.util.module_from_spec(spec);spec.loader.exec_module(powerups)
for name,fn in [('swiftness',powerups.speed),('renewal',powerups.renewal),('fury',powerups.fury)]:
    recipe=fn();recipe['id']='tideglass:'+name;visuals.append(recipe)

if __name__=='__main__':
    from author_buildings import polish as polish_buildings
    from author_ship_detail import polish as polish_ship
    from author_mine import polish as polish_mine
    polish_buildings(visuals)
    polish_ship(visuals)
    polish_mine(visuals)
    from author_fit import synchronize_rooms
    synchronize_rooms()
    # Sloped native walk planes remain continuous. Their visual skins are
    # non-solid as required by the recipe contract; short horizontal solids
    # sit immediately below them for body/projectile obstruction.
    for v in visuals:
        authored=[]
        for p in v['parts']:
            if p.get('solid') and p.get('rise_z'):
                skin=copy.deepcopy(p);skin['solid']=False;skin['walkable']=False;skin['rise_z']=[p['rise_z'],p['rise_z']]
                if not p.get('collision_only'):authored.append(skin)
                count=max(8,math.ceil(p['size'][2]/.7));dz=p['size'][2]/count;slope=p['rise_z']
                for i in range(count):
                    solid=copy.deepcopy(p);solid.pop('rise_z');solid['walkable']=False
                    z=-p['size'][2]/2+(i+.5)*dz
                    solid['center'][2]+=z;solid['center'][1]+=slope*z-abs(slope)*dz*.5-.02
                    solid['size'][2]=dz+.01;authored.append(solid)
            elif p['primitive'] in ('box','roof') and p['size'][2]>30:
                for sign in [-1,1]:
                    half=copy.deepcopy(p);half['center'][2]+=sign*p['size'][2]/4;half['size'][2]=p['size'][2]/2+.01;authored.append(half)
            else:authored.append(p)
        v['parts']=authored
    # Bound by actual encoded bytes as well as recipe count. Detailed closed
    # shells must not push an otherwise valid 64-recipe file over 2 MiB.
    chunks=[[]]
    for recipe in visuals:
        candidate=chunks[-1]+[recipe]
        if len(candidate)>64 or len(json.dumps(dict(schema=1,visuals=candidate),indent=2).encode())>1600000:
            chunks.append([])
        chunks[-1].append(recipe)
    names=['scenery.json','details.json','interiors.json']
    assert len(chunks)<=len(names),'Add another explicit bounded scenery input'
    for index,name in enumerate(names):
        (HERE/'content'/name).write_text(json.dumps(dict(schema=1,visuals=chunks[index] if index<len(chunks) else []),indent=2)+'\n')
    pack_path=HERE/'content/pack.json';pack=json.loads(pack_path.read_text())
    pack['files']=['teams.json',*names,'sounds.json']
    pack_path.write_text(json.dumps(pack,indent=2)+'\n')
    print(len(visuals),'editable procedural recipes;',sum(len(v['parts']) for v in visuals),'parts')
