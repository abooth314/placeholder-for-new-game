"""Independent rock, bracing and entry recipes guided by WMO 313786.

The five surveyed portal connections remain native. Its flattened playable
floor and reduced chamber height are explicit adaptations, not source meshes.
"""
import math
from author_buildings import box, beam, part, face, hip, TIMBER, WOOD, STONE, IRON, GLASS

ROCK=[.245,.255,.225]
COAL=[.085,.095,.09]


def stone_face(a,b,c,factor=1.):
    return face(a,b,c,[v*factor for v in ROCK],'mineral')


def vault(parts,width,depth,base,crown,nx=6,nz=6):
    # A closed, overlapping faceted rock surface with a consistent boundary.
    # Adjacent modules meet without an open crack or a hanging flat slab.
    rows=[]
    for j in range(nz+1):
        row=[]
        for i in range(nx+1):
            x=-width/2+width*i/nx;z=-depth/2+depth*j/nz
            bulge=math.sin(math.pi*i/nx)*math.sin(math.pi*j/nz)
            y=base+(crown-base)*bulge+.18*math.sin(i*4.3+j*1.7)*bulge
            row.append([x,y,z])
        rows.append(row)
    for j in range(nz):
        for i in range(nx):
            a,b,c,d=rows[j][i],rows[j][i+1],rows[j+1][i+1],rows[j+1][i]
            f=.89+.045*((i+3*j)%5)
            parts.extend([stone_face(a,c,b,f),stone_face(a,d,c,f+.035)])


def lantern(parts,x,y,z):
    parts.extend([beam([x,y+.40,z],[x,y+.78,z],.035,IRON),
                  box([x,y+.31,z],[.36,.11,.36],IRON),
                  box([x,y,z],[.25,.48,.25],GLASS,finish='plain'),
                  box([x,y-.29,z],[.34,.10,.34],IRON)])
    for dx in [-.15,.15]:
        for dz in [-.15,.15]:parts.append(beam([x+dx,y-.29,z+dz],[x+dx,y+.31,z+dz],.025,IRON))


def rock_wall(parts):
    # Keep the measured solid envelope. Its visible inside face is irregular
    # bedrock and coal seams, rather than a rectangular warehouse partition.
    for p in parts:
        if p['primitive']=='box' and p.get('solid'):p['collision_only']=True
    for sign in [-1,1]:
        rows=[]
        for j in range(4):
            y=-.30+7.8*j/3
            rows.append([[sign*(.96+(.18 if i%2==j%2 else .03)),y,-4.6+9.2*i/5] for i in range(6)])
        for j in range(3):
            for i in range(5):
                a,b,c,d=rows[j][i],rows[j][i+1],rows[j+1][i+1],rows[j+1][i]
                parts.extend([stone_face(a,b,c,.91+.04*((i+j)%4)),stone_face(a,c,d,1.02)])
        for i in range(3):
            y=1.3+i*1.85;z=-3.8+i*.5
            parts.append(beam([sign*1.18,y,z],[sign*1.18,y+.5,z+5.2],.075,COAL))


def throat():
    # A flared vestibule joins the broad House portal to the narrower gallery
    # on its different heading. Extending an ordinary straight tunnel backward
    # puts its side wall across the sloping incoming route.
    p=[box([0,-.22,1.5],[14.6,.44,13.4],ROCK,True,walkable=True,finish='mineral')]
    stations=[(-5.,6.9),(-1.,5.4),(4.,4.1),(8.,4.0)]
    for (za,wa),(zb,wb) in zip(stations,stations[1:]):
        for sign in [-1,1]:
            for j in range(3):
                lo,hi=5.45*j/3,5.45*(j+1)/3
                a,b,c,d=[sign*wa,lo,za],[sign*wb,lo,zb],[sign*wb,hi,zb],[sign*wa,hi,za]
                p.extend([stone_face(a,b,c,.91+.04*j),stone_face(a,c,d,1.01)])
            count=4;dz=(zb-za)/count
            for i in range(count):
                t=(i+.5)/count;w=wa+(wb-wa)*t
                p.append(box([sign*(w+.36),2.6,za+(zb-za)*t],
                             [.70+abs(wb-wa)/count,5.7,dz+.03],ROCK,True,collision_only=True,finish='mineral'))
        p.extend([stone_face([-wa,5.45,za],[wb,5.45,zb],[wa,5.45,za]),
                  stone_face([-wa,5.45,za],[-wb,5.45,zb],[wb,5.45,zb]),
                  box([0,5.61,(za+zb)/2],[max(wa,wb)*2,.32,zb-za+.05],ROCK,True,collision_only=True,finish='mineral')])
    return dict(id='tideglass:mine_throat',parts=p,material='crypt',interiors=[dict(center=[0,2.6,1.5],size=[8.,5.2,12.8])])


def polish(visuals):
    by_id={v['id']:v for v in visuals}
    for name in ['mine_segment','mine_open_segment','mine_room']:
        r=by_id['tideglass:'+name];p=r['parts'];room=name=='mine_room'
        for item in p:
            if item.get('walkable'):
                item['color']=[.235,.245,.22];item['finish']='mineral'
            elif item['primitive']=='box' and item['center'][1]>5:
                item['collision_only']=True
            if item['primitive']=='cone' and item.get('solid'):
                item['color']=ROCK
        if room:
            # The terrain owner's excavation ceiling is 5.75 m above the
            # retained flat floor. Keep the visible bedrock inside that cavity.
            vault(p,29.8,29.8,5.38,5.68,7,7)
            # Low angular talus around the existing four physical rock columns.
            for x in [-8.,8.]:
                for z in [-8.,8.]:
                    for i in range(5):
                        a=i*math.tau/5
                        p.append(part('ellipsoid',[x+math.cos(a)*.57,.26,z+math.sin(a)*.57],
                                      [.61,.30,.48],ROCK,sides=5,latitude_bands=4,finish='mineral'))
                    p.append(beam([x-.62,2.,z-.35],[x+.5,4.8,z+.3],.11,COAL))
            for x,z in [(-8.,-7.12),(8.,8.88)]:
                lantern(p,x,3.4,z)
                r.setdefault('lights',[]).append(dict(center=[x,3.3,z],color=[1.,.62,.27],radius=12.,intensity=.92,flicker=.10,emitter='lantern'))
            # Work planks, a pick and shovel belong to a support, clear of the
            # traversable loop. Their arrangement is an authored approximation.
            p.extend([box([8.9,.35,-8.7],[.22,.7,2.7],WOOD),
                      beam([8.85,.25,-7.7],[8.45,2.25,-8.15],.055,WOOD),
                      beam([8.02,2.18,-8.15],[8.92,2.35,-8.15],.055,IRON),
                      beam([-8.7,.16,7.9],[-8.5,2.45,7.9],.055,WOOD),
                      box([-8.74,.38,7.9],[.36,.52,.08],IRON,finish='plain')])
        else:
            vault(p,8.8,21.4,4.86,5.02,6,6)
            if name=='mine_segment':
                # Rail ties sit on the physical floor, with rails bearing on
                # their top faces. Nothing is suspended above an empty floor.
                for z in [-9.,-7.5,-6.,-4.5,-3.,-1.5,0.,1.5,3.,4.5,6.,7.5,9.]:
                    p.append(box([0,.025,z],[2.8,.05,.28],TIMBER))
                for item in p:
                    if item['primitive']=='box' and item['size']==[.08,.07,20.]:item['center'][1]=.085
                for z in [-9.,-3.,3.,9.]:
                    for sign in [-1,1]:
                        p.append(beam([sign*3.55,3.55,z],[sign*2.6,4.6,z],.16,TIMBER))
    rock_wall(by_id['tideglass:mine_room_wall']['parts'])
    ramp=by_id['tideglass:mine_entry_ramp']['parts']
    for item in ramp:
        if item['primitive']=='box' and abs(item['center'][0])>4:
            # Side rocks meet the terrain cavity's 5.3 m ceiling. The former
            # eight-metre plates poked through the raised room's floor.
            item['center'][1]=2.5;item['size'][1]=6.;item['collision_only']=True
    for sign in [-1,1]:
        for side in [4.28,5.52]:
            rows=[]
            for j in range(4):
                rows.append([[sign*(side+.075*math.sin(i*2.3+j)),
                              -.5+6.*j/3-.13*(-10+20*i/7),-10+20*i/7] for i in range(8)])
            for j in range(3):
                for i in range(7):
                    a,b,c,d=rows[j][i],rows[j][i+1],rows[j+1][i+1],rows[j+1][i]
                    ramp.extend([stone_face(a,b,c,.94+.035*((i+j)%4)),stone_face(a,c,d,1.02)])
        for z in [-10.,10.]:
            y=-.13*z
            a,b,c,d=[sign*4.2,-.5+y,z],[sign*5.6,-.5+y,z],[sign*5.6,5.5+y,z],[sign*4.2,5.5+y,z]
            ramp.extend([stone_face(a,b,c),stone_face(a,c,d)])
    from author_mine_entrance import build
    by_id['tideglass:mine_entrance'].update(build())
    visuals.append(throat())
    for name in ['mine_segment','mine_open_segment','mine_room','mine_room_wall','mine_entrance']:
        assert len(by_id['tideglass:'+name]['parts'])<=640
