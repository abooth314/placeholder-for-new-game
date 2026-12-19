"""Procedural silhouettes and fixtures; normalized native physical metres."""
import math
from recipe_kit import Kit, STONE, WOOD, BOARDS, ROOF, IRON
from author_foliage import add as add_foliage
from author_fixtures import add as add_fixture, HEIGHTS as FIXTURE_HEIGHTS


HEIGHTS={'herb':.65,'fence':1.5,'fence_post':1.5,'barrel':1.2,'crate':1.2,'lamp':3.1,'gravestone':1.7,'stump':1.5,
    'boulder':1.6,'dead_wood':1.2,'well':3.3,'windpump':6.,'dome':30.,'hay':1.1,'wagon':1.6,'rowboat':.8,
    'small_goods':.5,'table':1.,'bench':1.1,'chair':1.1,'vessel':.55,'sack':.8,'book':.15,'shelf':2.6,
    'sign':2.5,'ruined_silo':4.7,'scarecrow':2.6,'fire':1.1,'bed':2.1,'outhouse':2.8,'shelter':2.8,
    'tools':1.5,'bone':.5,'boardwalk':.2,'coffin':.7,'trough':.8,'ruin_prop':2.5,'cargo_net':6.,'carcass':.7,'hanging_lamp':2.,'cobweb':1.6}


def height(name):
    name=name.split('_m')[0]
    return 16. if 'pine' in name else 8. if name in ('broad_tree','canopy_tree') else 1. if name.startswith('shrub') else {**HEIGHTS,**FIXTURE_HEIGHTS}[name]


def build(name,profile=None):
    b=Kit(name,unit=1.)
    if profile:
        add_foliage(b,profile['family'],profile['bounds'],profile['model_id']%97)
        return b.validate()
    if add_fixture(b,name):return b.validate()
    if 'pine' in name or name in ('broad_tree','canopy_tree'):
        add_foliage(b,name)
    elif name.startswith('shrub_'):
        i=int(name[-1]);c=[.36+.05*i,.43+.015*i,.18]
        for j in range(3):b.row['parts'].append(dict(primitive='canopy',center=b.p((j-1)*.35,math.sin(j)*.2,.45+j*.13),
            size=[.65,.55,.68],color=c,finish='foliage'))
    elif name=='herb':
        for i in range(5):
            a=i*2.399;b.row['parts'].append(dict(primitive='leaf',center=b.p(0,0,0),end=b.p(.5*math.cos(a),.5*math.sin(a),.65),
                size=[.12,.10,.03],color=[.42,.48,.20],finish='foliage'))
    elif name in ('fence','fence_post'):
        for x in (-1.7,1.7) if name=='fence' else (0,):b.box(x,0,.58,.18,.18,1.5,WOOD)
        if name=='fence':
            for z in (.4,.95):b.beam((-1.8,0,z),(1.8,0,z+.06),.08,BOARDS)
    elif name in ('boulder','gravestone','stump','ruined_silo'):
        if name=='boulder':b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(0,0,.45),size=[1.1,.8,.9],color=STONE,finish='mineral',solid=True))
        elif name=='stump':
            b.cone(0,0,0,.62,1.5,.44,WOOD,'bark',7)
            for i in range(5):
                a=i*1.256;b.beam((math.cos(a)*.3,math.sin(a)*.3,.3),(math.cos(a),math.sin(a),-.1),.13,WOOD,'bark')
        elif name=='gravestone':
            b.box(0,0,.7,.28,1.,1.4,STONE,'masonry');b.cone(0,0,1.35,.53,.35,.35,STONE,'masonry',4)
            b.box(.17,0,.85,.03,.48,.08,[.23,.25,.23],'masonry',False)
        else:
            for i in range(8):
                a=i*math.pi/4;b.box(math.cos(a)*1.1,math.sin(a)*1.1,1.7,.21,.25,3.4,BOARDS)
            b.cone(0,0,3.3,1.4,1.4,0,ROOF,'shingles',8,False)
    elif name in ('barrel','crate','hay','sack','vessel','book','small_goods','tools','bone'):
        if name=='barrel':
            b.cone(0,0,0,.52,1.2,.5,BOARDS,'boards',10)
            for z in (.18,.95):b.cone(0,0,z,.54,.07,.54,IRON,'mineral',10,False)
        elif name=='crate':
            b.box(0,0,.6,1.2,1.2,1.2,BOARDS)
            for x in (-.5,.5):b.box(x,.62,.6,.1,.05,1.25,WOOD)
        elif name=='hay':b.box(0,0,.55,2,1.3,1.1,[.60,.52,.23],'weave')
        elif name=='sack':b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(0,0,.35),size=[.4,.5,.36],color=[.55,.49,.32],finish='weave',solid=True))
        elif name=='book':
            b.box(0,0,.06,.45,.34,.12,[.32,.20,.16],'plain',False);b.box(0,0,.08,.39,.30,.06,[.73,.66,.45],'plain',False)
        elif name=='vessel':b.cone(0,0,0,.21,.55,.13,[.51,.36,.23],'mineral',8,False)
        elif name=='bone':
            b.beam((-.6,0,.1),(.6,0,.2),.08,[.66,.62,.44]);b.cone(.5,0,.12,.14,.23,.12,[.66,.62,.44],'mineral',6,False)
        elif name=='tools':b.beam((0,0,0),(.12,0,1.4),.04);b.box(.15,0,1.3,.14,.45,.20,IRON,'mineral',False)
        else:
            b.box(0,0,.13,.45,.45,.26,[.47,.37,.25],'boards',False);b.cone(.2,.1,.1,.12,.38,.09,STONE,'mineral',6,False)
    elif name in ('bench','chair','table','bed','shelf','coffin','trough'):
        if name in ('bench','chair','table'):
            width=1.35 if name=='table' else 2.5 if name=='bench' else .85;h=.85 if name=='table' else .5
            b.box(0,0,h,width,.80,.17,BOARDS,walk=True)
            for x in (-width*.38,width*.38):
                for y in (-.27,.27):b.box(x,y,h*.5,.13,.13,h,WOOD)
            if name!='table':b.box(0,.34,h+.40,width,.15,.7,BOARDS)
        elif name=='bed':
            b.box(0,0,.3,2.8,2.6,.5,WOOD);b.box(0,0,.6,2.6,2.4,.20,[.47,.29,.23],'weave')
            b.box(-.9,0,.77,.45,2.1,.18,[.71,.67,.52],'weave')
            for x in (-1.3,1.3):
                for y in (-1.2,1.2):b.box(x,y,1.05,.12,.12,2.1,WOOD)
            b.box(0,0,2.08,2.9,2.7,.1,[.42,.26,.22],'weave',False)
        elif name=='coffin':b.box(0,0,.35,2.,.75,.7,[.26,.19,.13])
        elif name=='trough':
            b.box(0,0,.15,2.4,.8,.25,BOARDS)
            for y in (-.38,.38):b.box(0,y,.45,2.4,.12,.7,BOARDS)
        else:
            for y in (-.8,.8):b.box(0,y,1.3,.55,.15,2.6,WOOD)
            for z in (.2,1.3,2.4):b.box(0,0,z,.6,1.75,.14,BOARDS)
    elif name=='hanging_lamp':
        b.beam((0,0,.45),(0,0,2.),.025,IRON,'mineral')
        b.box(0,0,.25,.35,.35,.5,IRON,'mineral',False)
        b.box(0,0,.25,.27,.27,.35,[.90,.69,.29],'plain',False,opacity=.65)
        b.light(0,0,.25,radius=5,intensity=.6)
    elif name in ('lamp','fire','sign'):
        if name=='lamp':
            b.cone(0,0,0,.12,3.,.085,WOOD,'boards',6);b.box(.3,0,2.85,.42,.42,.65,IRON,'mineral')
            b.box(.3,0,2.85,.30,.30,.48,[.90,.69,.29],'plain',False,opacity=.65);b.light(.3,0,2.85,radius=5,intensity=.6)
        elif name=='fire':
            for i in range(5):
                a=i*1.256;b.beam((-.6*math.cos(a),-.6*math.sin(a),.12),(.6*math.cos(a),.6*math.sin(a),.2),.10)
            b.row['parts'].append(dict(primitive='flame',center=b.p(0,0,.1),size=[.6,1.,.6],color=[1,.57,.20],opacity=.72,motion=6))
            b.light(0,0,.8,radius=7,intensity=.6)
        else:b.box(0,0,1.25,.18,.18,2.5,WOOD);b.box(0,0,2.2,.2,1.5,.7,BOARDS)
    elif name=='cobweb':
        top=(0.,0.,1.6);ends=[(-.9+1.8*i/6,0.,.12*abs(i-3)) for i in range(7)]
        for end in ends:b.beam(top,end,.012,[.67,.68,.59],'weave')
        for t in (.3,.55,.8,1.):
            ring=[tuple(top[k]+(end[k]-top[k])*t for k in range(3)) for end in ends]
            for a,c in zip(ring,ring[1:]):b.beam(a,c,.009,[.67,.68,.59],'weave')
    elif name=='cargo_net':
        # Hanging rope lattices, not fallen timber. Source local bounds place
        # their low end above the floor; none of these thin ropes blocks bodies.
        for x in (-.45,-.15,.15,.45):
            b.beam((x,-.25,0),(x,.12,6),.035,[.40,.35,.24],'weave')
        for i in range(13):
            z=i*.5;b.beam((-.5,-.25+z*.06,z),(.5,-.25+z*.06,z),.035,[.40,.35,.24],'weave')
    elif name=='carcass':
        c=[.38,.33,.24]
        b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(0,0,.32),size=[.28,.35,.85],color=c,finish='plain',solid=False))
        b.box(.95,0,.30,.6,.35,.4,c,'plain',False)
        for x in (-.6,.55):
            for side in (-1,1):b.beam((x,side*.2,.25),(x+.2,side*.7,.1),.085,c)
        b.beam((-.8,0,.25),(-1.25,-.3,.08),.035,c)
    elif name in ('dead_wood','boardwalk'):
        if name=='dead_wood':b.beam((-1.5,0,.25),(1.5,0,.35),.23,WOOD,'bark');b.beam((0,0,.3),(.45,.7,1.1),.10,WOOD,'bark')
        else:b.slab(-2,2,-.8,.8,0)
    elif name in ('well','windpump','scarecrow','wagon','rowboat','outhouse','shelter','ruin_prop'):
        if name=='well':
            for i in range(8):
                a=i*math.pi/4;b.box(math.cos(a)*.75,math.sin(a)*.75,.45,.4,.4,.9,STONE,'masonry')
            for x in (-.8,.8):b.box(x,0,1.3,.15,.15,2.6,WOOD)
            b.roof(-1.3,1.3,-1.1,1.1,2.6,.7,ROOF)
        elif name=='windpump':
            for sign in (-1,1):
                b.beam((sign*1.,-.7,0),(sign*.30,-.25,4.6),.13);b.beam((sign*1.,.7,0),(sign*.30,.25,4.6),.13)
            b.box(0,0,3.,1.2,1.,1.8,BOARDS)
            for i in range(4):
                a=i*math.pi/2+.45;b.beam((.70,0,4),(.70,math.cos(a)*2,4+math.sin(a)*2),.08)
                b.triangle((.72,math.cos(a)*.5,4+math.sin(a)*.5),(.72,math.cos(a)*2,4+math.sin(a)*2),
                    (.72,math.cos(a+.4)*1.8,4+math.sin(a+.4)*1.8),[.64,.59,.42],'weave')
        elif name=='scarecrow':
            b.box(0,0,1.3,.15,.15,2.6,WOOD);b.beam((-.8,0,1.9),(.8,0,1.9),.10)
            b.cone(0,0,1.,.45,.95,.2,[.43,.31,.20],'weave',6,False);b.cone(0,0,2.15,.24,.45,.2,[.65,.51,.30],'weave',6,False)
        elif name=='wagon':
            b.box(0,0,.7,2.4,1.3,.25,BOARDS)
            for y in (-.65,.65):b.box(0,y,1.15,2.4,.15,.8,BOARDS)
            for x in (-.8,.8):
                for y in (-.8,.8):b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(x,y,.55),size=[.15,.58,.58],color=WOOD,finish='boards',solid=True))
            b.beam((1,0,.6),(2.6,0,.3),.10)
        elif name=='rowboat':
            b.slab(-1.8,1.8,-.65,.65,.2)
            for y in (-.65,.65):b.box(0,y,.5,3.6,.18,.65,BOARDS)
            for x in (-1.8,1.8):b.box(x,0,.5,.20,1.2,.65,BOARDS)
        elif name in ('outhouse','shelter'):
            for xx in (-.9,.9):b.wall('x',xx,-.8,.8,0,2.2,BOARDS)
            b.wall('y',.8,-.9,.9,0,2.2,BOARDS);b.roof(-1.1,1.1,-1,1,2.2,.55,ROOF)
            if name=='outhouse':b.wall('y',-.8,-.9,.9,0,2.2,BOARDS,doors=[(0,1.2,2.)])
        else:b.box(0,0,.6,2.8,.7,1.2,STONE,'mineral');b.box(-1,0,1.5,.7,.7,2,STONE,'masonry')
    elif name in ('dome','staging_dome'):
        radius=18 if name=='staging_dome' else 30
        b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(0,0,0),size=[radius,radius,radius],
            color=[.70,.37,.86] if name=='staging_dome' else [.63,.50,.89],finish='plain',opacity=.10,latitude_bands=12,sides=16))
        if name=='staging_dome':
            for i in range(48):
                a=i*math.pi/24;b.box(math.sin(a)*18,math.cos(a)*18,1.2,2.5,2.5,6,[.58,.38,.75],'plain',True,opacity=.08)
    elif name in ('sprint_cache','aid_cache'):
        c=[.42,.72,.91] if name=='sprint_cache' else [.32,.84,.47]
        b.cone(0,0,0,.65,.23,.65,STONE,'masonry',8,False)
        b.row['parts'].append(dict(primitive='ellipsoid',center=b.p(0,0,.65),size=[.38,.38,.38],color=c,finish='plain',opacity=.72))
        for i in range(6):
            a=i*math.pi/3;b.beam((.55*math.cos(a),.55*math.sin(a),.24),(.15*math.cos(a),.15*math.sin(a),1.),.035,c,'mineral')
    return b.validate()
