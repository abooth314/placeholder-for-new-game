"""Distinct project recipes for source fixture identities previously conflated."""
import math
from recipe_kit import WOOD,BOARDS,IRON

HEIGHTS={'broken_barrel':.8,'keg':1.3,'bed_plain':.95,'weapon_rack':2.6,'wardrobe':2.6,
         'bookcase':2.6,'rug_rack':2.6,'cargo_bundle':2.4,'coral':1.7,
         'church_pew':1.1,'chandelier':1.8,'candelabra':2.4,'candelabra_tipped':.8,'rug':.04,'painting':1.4,'cloth_roll':1.3}

def add(b,name):
    if name not in HEIGHTS:return False
    if name=='church_pew':
        b.box(0,0,.48,3.8,.85,.16,BOARDS)
        b.box(0,.38,.83,3.8,.14,.54,BOARDS)
        for x in (-1.55,1.55):
            b.box(x,0,.25,.23,.75,.50,WOOD)
            b.box(x,.02,.73,.20,.84,.18,WOOD)
    elif name=='rug':
        b.box(0,0,.018,3.8,2.5,.035,[.37,.24,.18],'weave',False)
        for x in (-1.72,1.72):b.box(x,0,.045,.13,2.3,.02,[.56,.44,.25],'weave',False)
        for y in (-1.08,1.08):b.box(0,y,.045,3.45,.13,.02,[.56,.44,.25],'weave',False)
        for i in range(7):b.box(-1.3+i*.43,0,.046,.18,1.7,.02,[.43,.31,.22],'weave',False)
    elif name=='painting':
        b.box(0,0,.7,.055,1.10,1.4,[.31,.38,.27],'plain',False)
        for y in (-.58,.58):b.box(-.04,y,.7,.10,.09,1.5,WOOD,'boards',False)
        for z in (-.02,1.42):b.box(-.04,0,z,.10,1.25,.09,WOOD,'boards',False)
        # Original geometric landscape motif, no source image/pixels.
        b.triangle((-.04,-.52,.3),(-.04,.15,1.05),(-.04,.52,.3),[.39,.44,.32],'plain')
        b.triangle((-.05,-.52,.22),(-.05,-.10,.72),(-.05,.52,.22),[.26,.34,.25],'plain')
    elif name=='cloth_roll':
        b.cone(0,0,0,.22,1.3,.22,[.43,.40,.28],'weave',10,False)
        for z in (.1,.65,1.2):b.cone(0,0,z,.232,.04,.232,[.55,.49,.33],'weave',10,False)
    elif name in ('candelabra','candelabra_tipped'):
        tipped=name.endswith('tipped')
        def point(x,y,z):return (z-1.2,y,x+.4) if tipped else (x,y,z)
        def stem(a,c,r=.055):b.beam(point(*a),point(*c),r,IRON,'mineral')
        stem((0,0,.12),(0,0,2.1),.07)
        for y in (-.45,0,.45):
            stem((0,0,1.55),(0,y,1.9));stem((0,y,1.9),(0,y,2.2),.045)
            a=point(0,y,2.25)
            b.box(*a,.10,.12,.25,[.76,.70,.49],'weave',False)
        for y in (-.45,.45):stem((0,0,.12),(0,y,.02),.065)
    elif name=='chandelier':
        b.beam((0,0,1.1),(0,0,1.8),.045,IRON,'mineral')
        for i in range(8):
            a=i*math.pi/4;c=(i+1)*math.pi/4
            p=(.9*math.cos(a),.9*math.sin(a),.7);q=(.9*math.cos(c),.9*math.sin(c),.7)
            b.beam(p,q,.055,IRON,'mineral')
            if i%2==0:
                b.beam((0,0,1.4),p,.035,IRON,'mineral')
                b.box(p[0],p[1],.88,.12,.12,.35,[.77,.71,.51],'weave',False)
    elif name=='bed_plain':
        b.box(0,0,.27,2.8,1.5,.30,WOOD);b.box(0,0,.52,2.65,1.35,.27,[.45,.29,.23],'weave')
        b.box(-.92,0,.70,.55,1.12,.16,[.70,.65,.49],'weave',False)
        for x in (-1.3,1.3):b.box(x,0,.45,.15,1.5,.9,BOARDS)
    elif name=='broken_barrel':
        for i in range(9):
            a=i*math.tau/9;h=.40+.40*((i*7)%5)/4
            b.box(math.cos(a)*.54,math.sin(a)*.54,h/2,.17,.17,h,BOARDS)
        b.cone(0,0,.16,.57,.07,.57,IRON,'mineral',9,False)
        b.box(0,0,.10,.8,.8,.12,WOOD)
        for x,y in ((.8,-.2),(-.8,.4)):b.beam((x,y,.03),(x+.5,y+.1,.10),.10,BOARDS)
    elif name=='keg':
        b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(0,0,.73),size=[.68,.55,1.05],color=BOARDS,finish='boards',solid=True))
        for x in (-.72,.72):
            for i in range(10):
                a=i*math.tau/10;c=(i+1)*math.tau/10
                b.beam((x,math.cos(a)*.70,.73+math.sin(a)*.57),(x,math.cos(c)*.70,.73+math.sin(c)*.57),.035,IRON,'mineral')
        for x in (-.68,.68):b.box(x,0,.12,.26,1.2,.24,WOOD)
        b.beam((1.0,0,.60),(1.23,0,.55),.055,IRON,'mineral')
    elif name=='cargo_bundle':
        for x,y,z in ((-.55,-.3,.55),(.55,-.3,.55),(0,.45,1.05)):
            b.box(x,y,z,1.05,1.05,1.05,BOARDS)
        for i in range(6):
            x=-1.2+i*.48
            b.beam((x,-.95,.05),(x,-.95,1.9),.025,[.44,.38,.25],'weave')
            b.beam((x,-.95,1.9),(x,.95,2.4),.025,[.44,.38,.25],'weave')
        for z in (.35,.8,1.25,1.7):b.beam((-1.2,-.96,z),(1.2,-.96,z),.025,[.44,.38,.25],'weave')
    elif name in ('weapon_rack','rug_rack'):
        for y in (-.85,.85):b.box(0,y,1.3,.30,.20,2.6,WOOD)
        for z in (.25,1.35,2.45):b.box(0,0,z,.45,2.,.17,BOARDS)
        if name=='weapon_rack':
            for y in (-.62,-.20,.23,.64):
                b.beam((.10,y,.35),(.06,y+.09,2.25),.045,IRON,'mineral')
                b.beam((.04,y-.14,1.95),(.04,y+.28,1.95),.035,IRON,'mineral')
                b.box(.08,y+.04,1.25,.07,.15,1.3,[.53,.57,.55],'mineral',False)
        else:
            for y in (-.55,0,.55):
                b.box(.04,y,1.35,.24,.46,1.9,[.42+.06*y,.29,.23],'weave',False)
    elif name=='wardrobe':
        b.box(0,0,1.3,.65,1.7,2.6,BOARDS)
        for y in (-.41,.41):b.box(-.36,y,1.35,.10,.74,2.2,[.32,.26,.19])
        for y in (-.12,.12):b.box(-.44,y,1.20,.07,.05,.08,IRON,'mineral',False)
        b.box(0,0,2.57,.8,1.9,.15,WOOD)
    elif name=='bookcase':
        for y in (-.85,.85):b.box(0,y,1.3,.65,.15,2.6,WOOD)
        b.box(.30,0,1.3,.12,1.8,2.6,BOARDS)
        for z in (.12,.90,1.68,2.48):b.box(0,0,z,.65,1.8,.14,BOARDS)
        for level in range(3):
            for col in range(6):
                b.box(-.08,-.68+col*.26,.45+level*.78,.42,.16,.52+col%2*.09,
                    [[.32,.24,.17],[.39,.31,.24],[.29,.36,.29]][(level+col)%3],'plain',False)
    elif name=='coral':
        for i in range(5):
            a=i*2.4;tip=(.8*math.cos(a),.8*math.sin(a),1.0+.15*i)
            b.beam((0,0,.05),tip,.10,[.38,.48,.35],'mineral')
            b.beam(tip,(tip[0]+.2,tip[1]-.2,tip[2]+.25),.065,[.42,.51,.37],'mineral')
    return True
