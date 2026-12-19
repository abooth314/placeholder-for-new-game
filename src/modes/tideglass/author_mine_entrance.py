"""The raised Gilnean mine House, independently authored from numeric sections.

WMO 313786 group 3 has a timber building above an open undercroft, a front
stair, and a large curled gable roof. It is not a small roof on tunnel walls.
Local X is source Y, local Z source X, with the explicit .72 physical fit.
"""
import math
from author_buildings import box, beam, part, face, soffit, window, FIT, TIMBER, WOOD, STONE, PLASTER, SLATE, IRON, GLASS


def build():
    p=[];xc,back,front=4.1,-10.8,1.9;left,right=-5.1,13.3;floor,eave=FIT['mine_house_floor'],9.72
    # A real lower floor closes the clipped earth under the stilted building.
    # The pre-existing graded central route lies above it toward the mouth.
    p.append(box([xc,-2.90,-3.8],[20.,.60,16.0],STONE,True,walkable=True,finish='mineral'))
    for a,b in [(-5.9,.35),(9.45,14.1)]:
        p.append(box([(a+b)/2,.88,back],[b-a,7.06,1.3],STONE,True,finish='mineral'))
    p.append(box([4.9,3.5,back],[9.35,1.8,1.5],STONE,True,finish='mineral'))
    # The source's two dominant horizontal bands are 6.5 and 4.9 source units.
    # A thin playable floor retains the upper band; the lower passage stays
    # open for the existing explicitly native mine-entry route.
    p.append(box([xc,floor-.20,(front+back)/2],[right-left,.40,front-back],WOOD,True,walkable=True))
    for x in [left+.45,right-.45]:
        for z in [back+.45,-4.3,front-.25]:
            p.extend([box([x,-2.20,z],[1.05,1.2,1.05],STONE,True,finish='masonry'),
                      box([x,1.32,z],[.66,6.72,.72],TIMBER,True),
                      box([x,floor-.35,z],[1.06,.38,1.16],WOOD)])
            for sign in [-1,1]:
                p.append(beam([x,2.9,z],[x,floor-.32,z+sign*1.15],.19,TIMBER))
        p.append(box([x,floor-.43,(front+back)/2],[.52,.52,front-back+.7],TIMBER))
    # Front landing and its load-bearing sill, matching the raised porch.
    p.extend([box([xc,floor-.18,2.7],[18.8,.36,2.0],WOOD,True,walkable=True),
              box([xc,floor-.46,3.55],[19.15,.45,.45],TIMBER)])
    for x in [-4.5,12.7]:
        p.extend([box([x,1.17,3.3],[.6,7.0,.6],TIMBER,True),
                  beam([x,2.9,3.3],[x+(-1.3 if x>0 else 1.3),4.4,3.3],.2,TIMBER)])

    def panels(length,position,side,holes,center):
        xs=sorted(set([-length/2,length/2]+[v for h in holes for v in h[:2]]))
        ys=sorted(set([floor,eave]+[v for h in holes for v in h[2:]]))
        for a,b in zip(xs,xs[1:]):
            for lo,hi in zip(ys,ys[1:]):
                u,y=(a+b)/2,(lo+hi)/2
                if any(h[0]<u<h[1] and h[2]<y<h[3] for h in holes):continue
                at=[position,y,u+center] if side else [u+center,y,position]
                size=[.40,hi-lo,b-a] if side else [b-a,hi-lo,.40]
                p.append(box(at,size,PLASTER,True,finish='plain'))
    door=4.65;door_half=1.42;door_top=8.18
    panels(right-left,front,False,[(door-door_half-xc,door+door_half-xc,floor,door_top),
           (-6.5,-4.9,6.15,8.25),(4.4,6.0,6.15,8.25)],xc)
    # The rear House-to-ext aperture is source-wide; leave its lower native
    # passage clear. Upper room enclosure occupies only the raised storey.
    panels(right-left,back,False,[(-1.5,1.5,floor,8.3)],xc)
    # The reference does not establish an ordinary upper rear exit. Close
    # this service opening with supported timber leaves; the lower portal
    # remains the usable native connection into the mine.
    for x in [xc-.73,xc+.73]:
        p.append(box([x,6.49,back-.05],[1.47,3.66,.35],WOOD,True))
        for y in [5.25,7.65]:p.append(box([x,y,back+.16],[1.28,.10,.08],IRON,finish='plain'))
    for x in [left,right]:panels(front-back,x,True,[(-1.0,.6,6.15,8.25)],(front+back)/2)
    for z in [front+.23,back-.23]:
        for x in [left+.2,-1.2,2.6,6.7,10.1,right-.2]:
            if z>0 and abs(x-door)<door_half+.2:continue
            p.append(box([x,(floor+eave)/2,z],[.27,eave-floor+.3,.27],TIMBER))
        for y in [floor+.20,eave-.05]:p.append(box([xc,y,z],[right-left+.5,.25,.32],TIMBER))
    for x in [left-.22,right+.22]:
        for z in [back+.25,-7.0,-3.3,front-.2]:
            p.extend([box([x,(floor+eave)/2,z],[.28,eave-floor+.2,.28],TIMBER),
                      beam([x,floor+.6,z],[x,8.9,z+1.7],.105,TIMBER)])
        for y in [floor+.22,eave-.05]:p.append(box([x,y,(front+back)/2],[.28,.24,front-back+.5],TIMBER))
    for x in [-1.6,9.3]:window(p,x,7.2,front+.25,1.6,2.1)
    for x in [left-.25,right+.25]:window(p,x,7.2,-4.7,1.6,2.1,True)
    # Pointed oak portal, with a real opening and a proper wall/roof junction.
    path=[[door-door_half,floor,front+.26],[door-door_half,7.45,front+.26],
          [door,8.40,front+.26],[door+door_half,7.45,front+.26],[door+door_half,floor,front+.26]]
    for a,b in zip(path,path[1:]):p.append(beam(a,b,.19,TIMBER))

    # Swept gable, with its ridge running across the façade. End curls are
    # silhouettes from the reference, rather than another little hip tower.
    profile=[(-12.,9.66),(-10.6,10.15),(-7.8,14.5),(-3.1,20.1),(.8,15.7),(4.2,10.4),(5.1,9.66)]
    xs=[-7.5,-6.5,-3.,1.,5.,9.,13.8,16.5]
    def roofpoint(x,z,y):
        lift=max(0.,(abs(x-xc)-9.5)/2.9)*.52
        return [x,y+lift,z]
    for xa,xb in zip(xs,xs[1:]):
        for (za,ya),(zb,yb) in zip(profile,profile[1:]):
            a,b,c,d=[roofpoint(x,z,y) for x,z,y in [(xa,za,ya),(xb,za,ya),(xb,zb,yb),(xa,zb,yb)]]
            p.extend([face(a,b,c,SLATE),face(a,c,d,SLATE)])
            low=lambda v:[v[0],v[1]-.16,v[2]]
            p.extend([face(low(a),low(c),low(b),TIMBER,'boards'),face(low(a),low(d),low(c),TIMBER,'boards')])
    # Thin conservative solids follow the actual cross-roof bands. They
    # shield the occupied room from weather and projectiles, without filling
    # the whole gable or leaving only an invisible obstruction at the ridge.
    for (za,ya),(zb,yb) in zip(profile,profile[1:]):
        count=math.ceil((zb-za)/.60);dz=(zb-za)/count
        for i in range(count):
            t=(i+.5)/count;z=za+(zb-za)*t;y=ya+(yb-ya)*t
            p.append(box([4.5,y+.02,z],[24.3,abs(yb-ya)/count+.36,dz+.025],TIMBER,True,collision_only=True))
    for x in [left,right]:
        for (za,ya),(zb,yb) in zip(profile,profile[1:]):
            p.append(face([x,eave-.10,-3.1],[x,ya,za],[x,yb,zb],PLASTER,'plain'))
            p.append(beam([x,ya,za],[x,yb,zb],.18,TIMBER))
        p.extend([beam([x,9.6,-10.8],[x,19.9,-3.1],.17,TIMBER),
                  beam([x,19.9,-3.1],[x,9.6,2.0],.17,TIMBER)])
    for z in [-12.,5.1]:p.append(box([4.5,9.65,z],[24.3,.60,.32],TIMBER))
    for x in [-7.5,16.5]:
        for (za,ya),(zb,yb) in zip(profile,profile[1:]):
            p.append(face([x,9.42,-3.45],roofpoint(x,za,ya),roofpoint(x,zb,yb),TIMBER,'boards'))
    soffit(p,(24.3,17.1),(18.2,12.5),9.42,(4.5,-3.45),(xc,(front+back)/2))
    # The floor and rafters are in the same placement as the walls and roof.
    for z in [back+.4,-4.3,front-.4]:
        p.append(box([xc,9.4,z],[right-left-.2,.28,.36],TIMBER))
    for sign,x in [(-1,-7.5),(1,16.5)]:
        curl=[[x,20.55,-3.1],[x+sign*1.4,21.35,-3.1],
              [x+sign*3.0,22.6,-3.1],[x+sign*3.8,21.8,-3.1],
              [x+sign*3.3,21.3,-3.1]]
        for a,b in zip(curl,curl[1:]):p.append(beam(a,b,.22,WOOD))
    # Roof obstruction is outside occupied room headroom; visible shells
    # remain hollow. The native upper floor is deliberately reachable.
    low=FIT['mine_house_stair_foot']
    surfaces=[];start,end=14.0,3.65;rise=(floor-low)/abs(end-start);count=30
    for i in range(count):
        z=start+(end-start)*(i+.5)/count;y=low+(floor-low)*(i+1)/count
        p.append(box([door,y-.13,z],[3.25,.26,abs(end-start)/count+.025],WOOD,finish='boards',material='stairs'))
    surfaces.append(dict(center=[door,(floor+low)/2,(start+end)/2],size=[3.25,.04,start-end+.05],rise_z=-rise,material='stairs'))
    p.append(box([door,low-.3,14.05],[3.6,.60,1.15],STONE,True,walkable=True,finish='masonry'))
    for x in [door-1.72,door+1.72]:
        p.append(beam([x,low+.95,start],[x,floor+.95,end],.11,TIMBER))
        for t in [0.,.25,.5,.75,1.]:
            z=start+(end-start)*t;y=low+(floor-low)*t
            p.append(box([x,y+.48,z],[.16,.96,.16],TIMBER))
    # The porch rail stops at the stair opening.
    for a,b in [(left,door-1.8),(door+1.8,right)]:
        p.append(box([(a+b)/2,floor+.96,3.55],[b-a,.16,.18],WOOD))
        for i in range(1,7):p.append(box([a+(b-a)*i/7,floor+.48,3.55],[.11,.96,.12],TIMBER))
    for x,y,z in [(door-2.,6.9,2.25),(door+2.,6.9,2.25),(-3.8,.8,-2.0),(11.9,.8,-7.)]:
        from author_mine import lantern
        lantern(p,x,y,z)
    # Source house dressing is not transplanted. A modest workbench and empty
    # wall shelves establish the room's mining use without invented floating cargo.
    p.append(box([-2.6,5.68,-6.6],[2.7,.16,1.35],WOOD,True))
    for x in [-3.7,-1.5]:
        for z in [-7.1,-6.1]:p.append(box([x,5.13,z],[.18,.94,.18],TIMBER))
    assert len(p)<=640,len(p)
    return dict(parts=p,surfaces=surfaces,
        route_points=[[door,low,start],[door,(floor+low)/2,(start+end)/2],[door,floor,end],[door,floor,0.],[xc,floor,-6.]],
        interiors=[dict(center=[xc,7.1,-4.4],size=[18.,4.8,12.2])],
        lights=[dict(center=[x,y,z],color=[1.,.61,.26],radius=10.,intensity=.64,flicker=.08,emitter='lantern') for x,y,z in [(door,7.1,.8),(-3.8,1.,-2.),(11.9,1.,-7.)]],
        material='wood')
