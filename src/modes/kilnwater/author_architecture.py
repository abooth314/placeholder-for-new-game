"""Editable primitive families fitted to the retained map-1280 measurements."""
import math
from recipe_kit import Kit, UNIT, STONE, PLASTER, WOOD, BOARDS, ROOF, MOSS, IRON
from author_roof_detail import house_roof, house_pitch, inn_roof, pointed_trim
from author_outbuildings import forge, sawmill, greenhouse, prison_longhouse


def house(b,abandoned=False):
    wall=[.50,.51,.40] if abandoned else PLASTER;roof=MOSS if abandoned else [.62,.52,.26]
    # Leave the raised entry stair's real notch through the stone foundation.
    for rect in ((-7.5,-3.9,-7.8,8.5),(.8,8,-7.8,8.5),(-3.9,.8,-5.95,8.5)):
        b.slab(*rect,3.98,STONE,'masonry',3.9)
    b.slab(-6.5,6.8,-6.1,8.2,4.10)
    b.wall('x',-6.5,-6,8.2,4.1,11.8,wall,windows=[(2.2,2.6,7,2.2)])
    b.wall('x',6.8,-6,8.2,4.1,11.8,wall,windows=[(.5,2.7,7,2.2)])
    b.wall('y',8.2,-6.5,6.8,4.1,11.8,wall,windows=[(0,2.9,7,2.4)])
    b.wall('y',-6.03,-6.5,6.8,4.1,11.8,wall,doors=[(-1.54,3.25,4.25)])
    b.frame(-6.62,6.92,-6.15,8.3,4.3,11.8,5.5)
    b.roof(-9.4,9.6,-9.1,9.2,11.9,5.0,roof,axis='y',gable=wall,finish='weave')
    b.stairs('y',-1.54,4.2,-14.5,-6.0,0,4.1,False)
    b.enclosure(-6.1,6.4,-5.7,7.8,4.1,11.8)
    for p in ((-1.54,-15,0),(-1.54,-4.7,4.1),(0,2,4.1)):b.point(*p)
    b.light(3.8,5.8,9.8)


def two_storey(b,abandoned=False):
    wall=[.45,.47,.34] if abandoned else PLASTER;roof=MOSS if abandoned else [.65,.54,.23]
    foundations=((-7,9.1,-8.7,5.2),(14.35,18,-8.7,5.2),(9.1,14.35,-7.08,5.2),(5.6,19.4,4.0,19.0))
    for rect in foundations[:3]:
        b.slab(*rect,-.5,STONE,'masonry',2.7)
    b.slab(5.6,19.4,4.0,19.0,-.5,STONE,'masonry',2.7)
    # Measured stonebase spans -4.4823..-.0177. Its broad battered faces
    # and upper timber tier are separate from the plain lower wall panels.
    # Decorative slopes preserve the tested entry notch and native supports.
    for x0,x1,y0,y1 in foundations:
        top=[(x0,y0,-.51),(x1,y0,-.51),(x1,y1,-.51),(x0,y1,-.51)]
        low=[(x0-.8,y0-.8,-4.48),(x1+.8,y0-.8,-4.48),(x1+.8,y1+.8,-4.48),(x0-.8,y1+.8,-4.48)]
        for i in range(4):
            j=(i+1)%4
            b.triangle(top[i],low[i],low[j],[.46,.46,.39],'masonry')
            b.triangle(top[i],low[j],top[j],[.46,.46,.39],'masonry')
    b.slab(-5.45,17.6,-7.15,15.1,-.50,STONE,'masonry')
    b.wall('x',-5.45,-7.15,4.58,-.50,5.3,wall,windows=[(-1.0,2.8,2.2,3.)])
    b.wall('y',-7.15,-5.45,17.45,-.5,3.92,wall,doors=[(11.72,3.15,4.25)],windows=[(-1.2,2.7,1.25,2.2)])
    for x0,x1 in ((-5.45,-1.95),(-1.95,1.55),(1.55,5.05)):
        b.wall('y',4.58,x0,x1,-.5,house_pitch(x0)-.85,wall,windows=[(0,3.0,2.3,3.0)])
    # Both original portals span this open living-room/gallery face. They are
    # not glazed windows; the upper stair must pass through the same opening.
    for yy in (-7.1,3.8):b.box(6.18,yy,3.8,.35,.35,8.3,WOOD)
    b.wall('x',17.6,-7.15,15.1,-.5,3.92,wall,windows=[(-1.35,3.3,.923,1.95),(9.28,3.3,.923,1.95)])
    b.wall('x',20.1,-9.56,18.28,4.26,8.7,BOARDS,windows=[(-1.91,3.3,5.68,1.95),(9.82,3.3,5.69,1.99)])
    b.wall('y',15.1,5.6,17.6,-.5,3.92,wall)
    b.wall('y',18.28,4.14,20.1,4.26,8.7,BOARDS,windows=[(11.986,3.3,5.9566,1.9509)])
    b.wall('x',5.6,4.6,15.1,-.5,3.92,wall,windows=[(10,2.8,1.3,2.5)])
    b.wall('x',4.14,4.6,18.28,4.26,8.7,BOARDS)
    b.wall('y',3.87,6.3,17.6,-.5,3.92,wall,doors=[(10,6.05,4.25)])
    b.wall('y',4.59,5.1,20.1,4.26,8.7,BOARDS,doors=[(12.24,3.15,4.25)])
    b.wall('y',-9.56,5.05,20.1,4.26,8.7,BOARDS,windows=[(7.92,2.719,5.6285,1.945),(14.602,3.30,5.6285,1.945)])
    for rect in ((6.2,20.1,-9.56,4.55),(4.14,20.1,4.6,18.3)):
        b.slab(*rect,4.26)
    b.stairs('x',-5.5,3.0,-3.3,6.2,-.50,4.26)
    house_roof(b,roof)
    b.frame(-5.5,17.65,-7.2,15.2,-.3,3.8,6.4)
    b.frame(4.14,20.2,-9.64,18.35,4.4,8.65,6.2)
    for y in (-9.80,18.50):
        for x in (7.0,13.5):b.beam((x,y,4.5),(x+4.,y,8.5),.15)
    for y in (-9.82,18.52):
        b.box(11.8,y,4.15,12.4,.34,.65,WOOD,'boards',False)
        for x in (6.2,9.2,14.4,17.6):b.box(x,y,6.25,.34,.32,3.8,WOOD,'boards',False)
    b.box(3.8,4.5,7.8,2.6,2.8,14.2,STONE,'masonry')
    b.box(3.8,4.5,15.1,3.4,3.6,.7,STONE,'masonry')
    b.stairs('y',11.72,4.5,-10.6,-7.1,-2.2,-.50,False)
    b.enclosure(-5.1,5.8,-6.7,4.1,-.5,8.1)
    b.enclosure(6.6,17.2,-6.7,14.6,-.5,3.7)
    b.enclosure(6.5,19.7,-6.7,17.8,4.26,10.8)
    b.enclosure(4.6,19.7,4.7,17.9,4.26,10.8)
    b.light(-2,1,5.7);b.light(11.4,11.5,8.9)
    for p in ((11.72,-11,-2.2),(11.72,-5.6,-.5),(9,1,-.5),(11.6,9,-.5),(12.2,3.5,4.26),(11.6,10,4.26)):b.point(*p)


def inn(b,abandoned=False):
    wall=MOSS if abandoned else PLASTER;roof=MOSS if abandoned else ROOF
    for rect in ((-34.5,-33.4,-10.7,14.6),(-20.2,16,-10.7,14.6),(-33.4,-20.2,-10.7,-8.8),(-33.4,-20.2,-5.4,14.6)):
        b.slab(*rect,.423,STONE,'masonry',.72)
    b.slab(-36.7,-17.05,-8.7,12.7,-6.37,STONE,'masonry',.7)
    b.slab(-36.8,-33.4,-8.8,12.8,.423,BOARDS,'boards',.5)
    # Native normal-height excavation ceilings and tangent slabs differ away
    # from the placement origin. A timber lining keeps the covered cellar
    # visually enclosed, with 2.7m standing headroom and the stair cut left open.
    for rect in ((-36.7,-33.4,-8.6,12.6),(-20.2,-17.1,-8.6,12.6),(-33.4,-20.2,-5.4,12.6)):
        b.box((rect[0]+rect[1])/2,(rect[2]+rect[3])/2,-1.32,rect[1]-rect[0],rect[3]-rect[2],.16,WOOD)
    for xx in (-36.6,-17.1):b.wall('x',xx,-8.7,12.7,-6.4,.42,STONE)
    for yy in (-8.65,12.65):b.wall('y',yy,-36.7,-17.1,-6.4,.42,STONE)
    b.stairs('x',-7.18,3.0,-20.5,-32.4,.423,-6.37)
    for xx in (-34.5,16):
        b.wall('x',xx,-10.7,14.6 if xx==16 else 4.3,.423,12.3,wall,doors=[(-2.62,4.43,4.25)] if xx==16 else [],
            windows=[(8.2,3.1,3.0,3.2),(-4.5,3.0,8.6,3.3),(8.2,3.1,8.6,3.3)])
    b.wall('y',-10.7,-34.5,16,.423,12.3,wall,windows=[
        (-8.68,5.48,1.52,2.62),(8.44,5.48,1.52,2.62),(-8.38,5.23,7.8,4.45),(8.10,5.23,7.8,4.45)])
    b.wall('y',14.6,-17.,16,.423,12.3,wall,windows=[(-.34,9.18,1.96,2.01),(-8.11,3.11,7.8,2.88),(7.55,3.30,7.8,2.88)])
    b.wall('x',-17.,-10.4,4.3,.423,6.5,wall,doors=[(2.2,3.25,4.4)])
    b.wall('x',-17.,4.3,14.6,.423,12.3,wall,windows=[(10.,3.1,3.,3.2),(10.,3.1,8.7,3.)])
    b.wall('y',4.3,-34.5,-17.,.423,12.3,wall,doors=[(-25.,3.5,4.25)],windows=[(-25.,3.1,8.7,3.)])
    # The cellar's western/northern cap is an outdoor terrace beside the L,
    # not an uncovered upper room enclosed by a fictitious full rectangle.
    for yy in (5.,12.5):b.beam((-36.5,yy,2.2),(-17.2,yy,2.2),.14)
    b.slab(16,20.45,-4.83,-.4,.423)
    for yy in (-4.84,-.4):b.wall('y',yy,16,20.45,.423,6.5,wall)
    b.wall('x',20.45,-4.84,-.4,.423,6.5,wall,doors=[(-2.62,4.43,4.25)])
    b.roof(14.4,23.4,-7.8,2.3,6.6,4.4,roof)
    b.stairs('x',-2.62,5.4,24.3,20.45,-1.1,.423,False)
    b.slab(-34,15.3,-10.2,4.15,7.294)
    b.slab(-5.,15.3,4.15,14.6,7.294)
    # Measured return stair: westward first flight, a turn, then eastward to
    # the upstairs gallery. No upper floor covers the standing body on a flight.
    b.stairs('x',12.4,3.6,-4.1,-10.6,.423,3.65)
    b.slab(-13.4,-10.55,5.4,14.4,3.65)
    b.stairs('x',7.0,3.6,-12.2,-4.9,3.65,7.294)
    b.wall('x',-15.45,-10.15,4.1,7.294,13.2,wall,doors=[(-4.6,3.25,4.25)])
    b.wall('x',-.7,-10.15,4.1,7.294,13.2,wall,doors=[(1.5,3.5,4.25)])
    b.wall('y',4.13,-34,-5,7.294,13.2,wall,doors=[(-25.,3.5,4.25),(-10.,3.5,4.25)])
    b.wall('y',4.13,-.5,15.3,7.294,13.2,wall,doors=[(7.,3.5,4.25)])
    b.wall('x',3.08,4.5,14.6,7.294,13.2,wall,doors=[(9.3,3.5,4.25)])
    for z0,z1 in ((.6,6.6),(7.4,12.3)):
        b.frame(-34.6,16.1,-10.9,4.4,z0,z1,7.2)
        b.frame(-17.1,16.1,4.4,14.8,z0,z1,7.2)
    inn_roof(b,roof,wall)
    b.box(-.3,-10.7,11.3,4.2,2.7,22.9,STONE,'masonry')
    b.box(-.3,-10.7,23.0,3.8,3.4,.5,STONE,'masonry')
    b.enclosure(-34,15.5,-10.2,4.1,.423,6.8);b.enclosure(-16.6,15.5,4.1,14.1,.423,6.8)
    b.enclosure(-34,15,-10.2,4.1,7.294,13.2);b.enclosure(-16.6,15,4.1,14.1,7.294,13.2)
    b.enclosure(-36.2,-17.55,-8.2,12.2,-6.35,.3)
    for p in ((6,0,5.5),(-20,2,5.5),(-28,6,-2.),(8,-6,11.7),(-20,-6,11.7)):b.light(*p)
    for p in ((23,-2.62,-1.1),(18,-2.62,.423),(10,-2,.423),(0,0,.423),(-15,2.2,.423),(-19.4,-7.18,.423),
        (-33,-7.18,-6.37),(-29,-3,-6.37),(-4.0,12.4,.423),(-10.6,12.4,3.65),(-10.6,7,3.65),
        (-4.0,7,7.294),(-25,2.5,7.294),(7,-4,7.294),(8,9.3,7.294)):b.point(*p)


def hall(b,abandoned=False):
    wall=MOSS if abandoned else PLASTER;roof=MOSS if abandoned else ROOF
    b.slab(-60,-40,-30,14,.98,STONE,'masonry',1.9);b.slab(-40.5,-24.3,-7.05,3.99,.998)
    b.slab(-41.6,-30.7,-20.2,-7.05,.998,STONE,'masonry')
    b.wall('x',-59,-29,13.1,.98,16.5,wall,windows=[(p,3.2,5,5) for p in (-21,-9,4)])
    b.wall('x',-41.58,-29,13.1,.98,16.5,wall,doors=[(-15.92,3.5,4.25),(-1.4,5.,6.9)],windows=[(7.5,3.,5.5,5.)])
    for yy in (-29,13.1):b.wall('y',yy,-59,-41.6,.98,16.5,wall,windows=[(-50.2,5.,6,5.5)])
    b.frame(-59.2,-41.4,-29.2,13.3,1.2,16.6,7.2)
    b.roof(-64,-37.5,-34,19.3,16.7,11.6,roof,axis='y')
    for yy in (-7.05,3.99):b.wall('y',yy,-40.2,-27.86,.99,10.5,wall,doors=[(-36.2,3.5,4.25)] if yy<0 else [])
    b.wall('x',-27.86,-7.05,3.99,.99,10.5,wall,doors=[(-1.4,4.6,6.9)])
    b.slab(-27.86,-24.32,-3.72,.87,.998)
    b.wall('x',-24.32,-3.72,.87,.998,8.,wall,doors=[(-1.42,4.6,6.9)])
    b.roof(-43,-24,-9.4,6.8,10.5,7.,roof)
    b.stairs('x',-1.42,6.5,-12.,-24.32,-.5,.998,False)
    for xx in (-41.58,-30.68):
        b.wall('x',xx,-20.15,-7.06,1.,44.8,WOOD,doors=[(-15.92,3.5,4.25)] if xx< -40 else [])
    b.wall('y',-20.15,-41.58,-30.68,1.,44.8,WOOD)
    b.wall('y',-7.06,-41.58,-30.68,1.,44.8,WOOD,doors=[(-36.2,3.5,4.25)])
    for zz in (7.,15.,23.,31.,39.,45.):b.box(-36.1,-13.6,zz,11.7,14.,.65,BOARDS)
    for xx in (-41.2,-31.1):
        for yy in (-19.7,-7.5):b.box(xx,yy,50.,.65,.65,10.,WOOD)
    b.cone(-36.1,-13.6,54.8,10.4,7.8,.1,roof,'shingles',4,False)
    b.box(-36.1,-13.6,48.7,3.,3.,3.2,[.52,.43,.22],'mineral')
    b.enclosure(-58.5,-42.05,-28.5,12.6,.98,16.2);b.enclosure(-40,-24.5,-6.5,3.5,.99,7.5)
    for x,y in ((-51,5),(-51,-21),(-35,-2)):b.light(x,y,7.)
    for p in ((-11,-1.42,-.5),(-25,-1.42,.998),(-35,-1.42,.998),(-36,-15.92,.998),(-45,-15.92,.998),(-51,3,.998)):b.point(*p)


def chapel(b):
    wall=[.56,.59,.48];roof=[.41,.44,.33]
    # Measured roof/material spans show a low nave and a separate narrow
    # front belfry. The former 22.7-unit nave wall hid that silhouette.
    for rect in ((-9,14.5,-10.8,10.8),(14.5,22.78,-5.5,5.5),
                 (22.78,26.7,-5.5,-3.5),(22.78,26.7,3.5,5.5)):
        b.slab(*rect,1.92,STONE,'masonry',4.6)
    b.slab(-7.9,14.5,-8.74,8.74,1.94,STONE,'masonry')
    b.slab(14.3,22.89,-4.15,4.15,1.94,STONE,'masonry')
    b.wall('x',-7.92,-8.74,8.74,1.94,8.3,wall,windows=[(0,3.,3.1,3.9)])
    for yy in (-8.74,8.74):
        b.wall('y',yy,-7.92,14.4,1.94,8.3,wall,windows=[(x,1.8723,3.9669,3.5215) for x in (-2.555,4.627,11.810)])
        for x in (-6.15,1.03,8.22,14.4):b.box(x,yy*1.05,5.9,.70,1.,8.,[.48,.52,.42],'plain')
        for x in (-2.555,4.627,11.810):pointed_trim(b,'y',yy*1.04,x,1.8723,3.97,3.99,[.43,.48,.40])
    # Close the shoulders beside the narrower belfry while leaving its aisle.
    for y0,y1 in ((-8.74,-4.15),(4.15,8.74)):b.wall('x',14.4,y0,y1,1.94,8.3,wall)
    b.roof(-10.63,17.3,-11.79,11.79,7.48,7.76,roof,gable=wall)
    pointed_trim(b,'x',-10.68,0.,3.2616,4.2933,6.9291,[.43,.48,.40],True)
    b.wall('x',14.3,-4.15,4.15,7.,25.3,wall,windows=[(0,2.,18.5,4.3)])
    b.wall('x',22.89,-4.15,4.15,1.94,25.3,wall,doors=[(0,3.6,4.4)],windows=[(0,2.,18.5,4.3)])
    for yy in (-4.15,4.15):
        b.wall('y',yy,14.3,22.89,1.94,25.3,wall,windows=[(18.4,2.,18.5,4.3),(18.4,2.,4.,3.4)])
        for xx in (14.3,22.89):b.box(xx,yy*1.04,13.6,.42,.60,23.4,[.44,.49,.40],'plain')
        pointed_trim(b,'y',yy*1.04,18.4,2.,18.5,4.3,[.43,.48,.40])
    pointed_trim(b,'x',23.27,0.,2.,18.5,4.3,[.43,.48,.40])
    apex=(18.406,0.,33.2)
    corners=[(12.114,-5.32,25.3),(24.698,-5.32,25.3),(24.698,5.32,25.3),(12.114,5.32,25.3)]
    for a,c in zip(corners,corners[1:]+corners[:1]):b.triangle(a,c,apex,roof,'shingles');b.beam(a,c,.21,WOOD)
    b.cone(18.406,0,33.1,.44,9.62,.02,IRON,'mineral',6,False)
    b.stairs('x',0,5.4,31.2,22.85,-1.,1.94)
    b.enclosure(-7.4,14.3,-8.2,8.2,1.94,8.2);b.enclosure(14.3,22.4,-4.1,4.1,1.94,25.)
    b.light(7,-6.5,6.7,(.78,.85,.59),11,.5)
    for p in ((31.3,0,-1.),(21,0,1.94),(8,0,1.94),(-4,0,1.94)):b.point(*p)


def barn(b,abandoned=False):
    roof=MOSS if abandoned else ROOF
    b.slab(-9,9,-12,12.45,1.86,BOARDS,'boards',1.7)
    for xx in (-9,9):b.wall('x',xx,-12,12.45,1.86,13.5,BOARDS,windows=[(4,3,6,3)])
    b.wall('y',12.45,-9,9,1.86,13.5,BOARDS,doors=[(0,6.8,7.5)])
    b.wall('y',-11.75,-9,9,1.86,13.5,BOARDS,doors=[(-2.35,5.,6.)])
    b.frame(-9.2,9.2,-12,12.6,1.9,13.6,6.)
    b.roof(-12.15,12.15,-18.5,18.5,13.9,7.5,roof,axis='y',gable=BOARDS)
    # The source barn's cargo is on storage ledges, not suspended in the aisle.
    for rect,z in (((-7.2,3.1,-7.8,-6.5),4.94),((-2.8,2.9,-5.15,-4.25),4.70),
                   ((7.15,8.6,-.5,9.),4.94),((3.9,8.6,6.4,8.25),7.0)):
        b.slab(*rect,z,BOARDS,'boards',.22)
        for xx in (rect[0]+.15,rect[1]-.15):
            b.box(xx,(rect[2]+rect[3])/2,(z+1.86)/2,.24,.24,z-1.86,WOOD)
    for yy in (-7.,0.,7.):b.beam((-8.6,yy,13.1),(8.6,yy,13.1),.25)
    b.stairs('y',-2.35,6.,-17.5,-11.75,-.1,1.86,False);b.stairs('y',0,7.8,17.2,12.45,-.1,1.86,False)
    b.enclosure(-8.55,8.55,-11.3,12.,1.86,13.4);b.light(-6,4,9.5)
    for p in ((-2.35,-18,-.1),(-2.35,-10,1.86),(0,0,1.86),(0,18,-.1)):b.point(*p)


def stable(b):
    b.slab(-10,9,-8.7,9,0,STONE,'masonry',.6)
    for xx in (-9.5,9):b.wall('x',xx,-8.7,9,0,7.,BOARDS)
    b.wall('y',9,-9.5,9,0,7,BOARDS)
    for x in (-9,-3,3,9):b.box(x,-8.1,3.5,.55,.55,7.,WOOD)
    for x in (-3,3):b.box(x,3.,1.5,.45,10.,3.,WOOD)
    b.roof(-12.5,10.7,-10.8,10.8,7.1,3.7,ROOF,axis='y',gable=BOARDS)
    for x in (-6,0,6):b.point(x,-9.5,0);b.point(x,-2,0)


def tower(b):
    # The reference is a tapered ROUND tower on a wide circular terrace, with
    # an open crenellated crown. No pitched lookout roof or square keep shell.
    b.cone(0,0,-5.8,27.,5.85,27.,[.40,.39,.32],'masonry',16)
    for rect in ((-19,19,-19,19),(-26,26,-7,7),(-7,7,-26,26)):
        b.slab(*rect,.05,STONE,'masonry')
    b.stairs('x',.15,7.,41.3,25.,-3.,.05,color=[.58,.58,.50],finish='masonry')
    rings=[]
    for band,(z0,z1,r0,r1) in enumerate(((.05,12.,15.1,13.6),(12.,24.4,13.6,12.0),
                                        (24.4,30.6,12.,10.1),(30.6,34.3,10.1,13.5))):
        for j in range(3):
            rings.append((band,z0+(z1-z0)*j/3,z0+(z1-z0)*(j+1)/3,r0+(r1-r0)*j/3,r0+(r1-r0)*(j+1)/3))
    for band,z0,z1,r0,r1 in rings:
        count=32
        for i in range(count):
            a=(i-.5)*2*math.pi/count;c=(i+.5)*2*math.pi/count;m=i*2*math.pi/count
            if band==0 and min(m,2*math.pi-m)<.37:continue
            # Small masonry blocks approximate the hollow curved wall. Their
            # bounding rectangles overlap at the joints and leave an empty core.
            pts=[(r*math.cos(t),r*math.sin(t)) for r in (r0,r1) for t in (a,c)]
            xs=[p[0] for p in pts];ys=[p[1] for p in pts]
            thick=1.25
            stone=[v*(1.+.025*math.sin(i*.91+band)) for v in ([.45,.49,.45] if band==2 else [.49,.50,.44])]
            b.box((min(xs)+max(xs))/2,(min(ys)+max(ys))/2,(z0+z1)/2,
                max(xs)-min(xs)+thick,max(ys)-min(ys)+thick,z1-z0,stone,'masonry',False)
            if band==2 and z0<25.<=z1 and i%2==0:
                r=(r0+r1)/2+.7
                b.box(r*math.cos(m),r*math.sin(m),26.5,1.,1.,5.3,[.15,.20,.19],'plain',False)
    b.box(14.5,0,9.3,2.,5.3,5.8,STONE,'masonry')
    for yy in (-2.7,2.7):b.cone(14.5,yy,.05,.55,6.5,.55,STONE,'masonry',8)
    for i in range(12):
        if i==0:continue # The measured front stair interrupts the terrace posts.
        a=i*math.pi/6
        b.box(math.cos(a)*26.1,math.sin(a)*26.1,3.645,1.4,1.4,7.29,[.57,.58,.50],'masonry')
    for i in range(32):
        a=i*math.pi/16
        if min(a,2*math.pi-a)<.20:continue
        p=(a-.5*math.pi/16,a+.5*math.pi/16)
        xx=[26.2*math.cos(t) for t in p];yy=[26.2*math.sin(t) for t in p]
        b.box(sum(xx)/2,sum(yy)/2,2.73,max(xx)-min(xx)+.9,max(yy)-min(yy)+.9,5.46,[.49,.50,.43],'masonry')
    # Source stair-surface probes show almost two descending-angle turns with
    # a shrinking radius, followed by a straight central final flight.
    nodes=tower_nodes()
    for a,c in zip(nodes[:21],nodes[1:21]):b.ramp(a,c,3.6)
    b.enclosure(-12,12,-12,12,.05,33.8)
    b.light(-7,7,8);b.light(5,-5,23)
    b.point(42,.15,-3);b.point(26,.15,.05);b.point(13,.15,.05)


def tower_collision(b):
    # Overlapping round columns represent the hollow shell. Conservative
    # diagonal AABBs falsely reached into the first spiral turn at head height.
    for band,(z0,z1,r0,r1) in enumerate(((.05,12.,15.1,13.6),(12.,24.4,13.6,12.),
                                        (24.4,30.6,12.,10.1),(30.6,34.3,10.1,13.5))):
        for j in range(3):
            bottom=z0+(z1-z0)*j/3;top=z0+(z1-z0)*(j+1)/3
            radius=r0+(r1-r0)*(j+.5)/3
            for i in range(32):
                a=i*math.pi/16
                if band==0 and min(a,2*math.pi-a)<.37:continue
                b.cone(radius*math.cos(a),radius*math.sin(a),bottom,radius*math.sin(math.pi/32)+.14,
                    top-bottom,radius*math.sin(math.pi/32)+.14,STONE,'masonry',8)
                b.row['parts'][-1]['collision_only']=True


def tower_nodes():
    points=[]
    for i in range(33):
        a=math.pi-i*math.pi/8;r=11.7-5.7*i/32
        points.append((r*math.cos(a),r*math.sin(a),.05+29.35*i/32))
    points += [(-.1,-4.7,29.54),(-.61,5.7,34.31)]
    return points


def tower_upper(b):
    nodes=tower_nodes()
    for a,c in zip(nodes[20:],nodes[21:]):b.ramp(a,c,3.6)
    # Thin rectangular supports tile the round floor while preserving the
    # source's central opening and clearance above the final stair.
    rows=(-13.4,-12.,-10.,-8.,-6.,-5.,-3.,-1.,1.,3.,5.5,6.5,8.,10.,12.,13.4)
    for y0,y1 in zip(rows,rows[1:]):
        x=math.sqrt(max(0,13.5**2-max(abs(y0),abs(y1))**2))
        if y0<5.5 and y1>-5:
            if x>4.9:
                b.slab(-x,-4.8,y0,y1,34.31);b.slab(4.8,x,y0,y1,34.31)
        elif x>.2:b.slab(-x,x,y0,y1,34.31)
    for i in range(32):
        a=i*math.pi/16;r=12.6
        p=(a-math.pi/32,a+math.pi/32)
        xx=[r*math.cos(t) for t in p];yy=[r*math.sin(t) for t in p]
        b.box(sum(xx)/2,sum(yy)/2,35.6,max(xx)-min(xx)+1.5,max(yy)-min(yy)+1.5,2.6,[.63,.64,.55],'masonry')
        if i%4==0:b.box(r*math.cos(a),r*math.sin(a),38.0,2.5,2.5,4.8,[.66,.66,.57],'masonry')


def dock(b):
    for y0,y1 in ((-11.3,7),(7,25),(25,43),(43,59)):
        b.slab(-4.3,4.1,y0,y1,.35)
        for xx in (-4.7,4.5):
            for yy in (y0+1.5,y1-1.5):b.cone(xx,yy,-19.,.55,20.8,.44,WOOD,'boards',8)
    b.slab(-16.4,26.,44.,53.5,.35);b.slab(-4.4,32.5,22.,31.,.35)
    for xx in (-16.,16.,31.):b.cone(xx,49.,-20,.7,21.5,.5,WOOD,'boards')
    for yy in (-10,17,35,51,58):b.point(0,yy,.35)


def bridge(b):
    # Continuous native deck; visible planks observe its four supported bays.
    for x0,x1 in ((-13.65,-8),(-8,0),(0,8),(8,12.58)):
        b.slab(x0,x1,-2.75,2.5,.65)
        for side in (-1,1):
            b.box((x0+x1)/2,side*3.1,2.25,x1-x0+.25,.35,.35,WOOD)
            for xx in (x0,x1):b.box(xx,side*3.1,1.05,.35,.35,4.,WOOD)
    for side in (-1,1):b.stairs('x',0,5.6,side*17.,side*11.8,.1,.65,False)
    for xx in (-14,-6,0,6,14):b.point(xx,0,.65)


def open_grave(b):
    b.row['material']='grave';b.slab(-3.2,3.2,-1.8,1.8,-2.8,STONE,'masonry')
    for yy in (-2,2):b.box(0,yy,-1.4,7,.45,3.3,STONE,'masonry')
    for xx in (-3.5,3.5):b.box(xx,0,-1.4,.45,4.4,3.3,STONE,'masonry')
    b.box(-3.8,0,1.7,.65,3.8,3.2,STONE,'masonry');b.cone(-3.8,0,3.,1.8,.8,1.,STONE,'masonry',4)


def generic(b,family,meta):
    dx,dy,dz=meta['source_size'];cx,cy=meta['source_local_center_xy']
    dx=min(dx,100);dy=min(dy,100);dz=min(dz,90)
    x0,x1=cx-dx*.46,cx+dx*.46;y0,y1=cy-dy*.46,cy+dy*.46
    if family in ('mine','cave'):
        width=min(dy*.20,14.);length=min(dx*.60,84.)
        b.slab(cx-length/2,cx+length/2,cy-width/2,cy+width/2,0,STONE,'mineral',1.)
        for yy in (cy-width/2,cy+width/2):b.wall('y',yy,cx-length/2,cx+length/2,-1.,9.,STONE,thick=1.6)
        b.box(cx,cy,8.8,length,width+2,2.,STONE,'mineral');b.wall('x',cx-length/2,cy-width/2,cy+width/2,-1,9,STONE)
        b.stairs('x',cy,width-1,cx+length/2+12,cx+length/2,5.,0,False)
        for x in range(int(cx-length/2)+2,int(cx+length/2),7):
            for yy in (cy-width/2+.9,cy+width/2-.9):b.box(x,yy,4,.7,.7,8,WOOD)
            b.box(x,cy,7.9,.7,width,.7,WOOD)
        b.enclosure(cx-length/2+.8,cx+length/2-.8,cy-width/2+.8,cy+width/2-.8,0,8.)
        b.point(cx+length/2+13,cy,5);b.point(cx+length/2,cy,0);b.point(cx-length/2+3,cy,0)
        b.light(cx,cy,5.7,(.96,.66,.30),15.)
    elif family in ('curtain_wall','broken_wall','wall_stairs','wall_gate','ruin_gate','wall_tunnel','wall_tower'):
        h=min(dz,43.)
        if family in ('wall_gate','ruin_gate','wall_tunnel'):
            b.wall('x',cx,y0,y1,0,h,STONE,doors=[(cy,min(12,dy*.35),min(h*.6,14.))],thick=max(2,dx*.55))
        elif family=='wall_tower':
            for xx in (x0,x1):b.wall('x',xx,y0,y1,0,h,STONE)
            for yy in (y0,y1):b.wall('y',yy,x0,x1,0,h,STONE)
            b.slab(x0,x1,y0,y1,h,STONE,'masonry');b.cone(cx,cy,h,max(dx,dy)*.7,9,.01,ROOF,'shingles',4,False)
        else:
            # Split long parts so the existing bounded primitive contract holds.
            for i in range(2):
                a=y0+(y1-y0)*i/2;end=y0+(y1-y0)*(i+1)/2
                b.box(cx,(a+end)/2,h/2,max(2,dx),end-a,h,STONE,'masonry')
                b.slab(x0,x1,a,end,h,STONE,'masonry')
            for t in range(7):b.box(cx,y0+t*(y1-y0)/6,h+1.4,max(2,dx),2.,2.8,STONE,'masonry')
            if family=='wall_stairs':b.stairs('y',x1+2,4,y0,y1,0,h)
    elif family in ('ruin','burnt_house'):
        b.slab(x0,x1,y0,y1,.1,STONE,'masonry',1.5)
        b.wall('x',x0,y0,y1,0,min(dz*.5,14.),STONE)
        b.wall('y',y0,x0,x1,0,min(dz*.72,21.),STONE,doors=[(cx,5,5)])
        for i in range(7):
            xx=x0+(x1-x0)*i/7;b.box(xx,cy,1.5,2,3,3,STONE,'mineral');b.beam((xx,y0,1),(xx+2,y1,5+i%3),.5)
    elif family=='grain_silo':
        b.cone(cx,cy,-1,min(dx,dy)*.45,dz*.78,min(dx,dy)*.44,BOARDS,'boards',12)
        b.cone(cx,cy,dz*.77,min(dx,dy)*.55,dz*.23,0,ROOF,'shingles',12,False)
    elif family=='greenhouse':
        b.slab(x0,x1,y0,y1,.1,STONE,'masonry')
        for xx in (x0,x1):b.wall('x',xx,y0,y1,0,dz*.65,PLASTER,doors=[(cy,5,5)])
        for yy in (y0,y1):b.wall('y',yy,x0,x1,0,dz*.65,PLASTER,windows=[(cx,dx*.65,2,dz*.4)])
        b.frame(x0,x1,y0,y1,0,dz*.65,6);b.roof(x0-1,x1+1,y0-1,y1+1,dz*.65,dz*.3,[.36,.47,.39])
    elif family=='ship':
        for t in range(7):b.box(cx+(t-3)*dx/8,cy,-2+abs(t-3)*.3,dx/7,dy*(.95-.12*abs(t-3)),5,BOARDS)
        b.slab(x0,x1,y0,y1,1.2);b.cone(cx,cy,0,.7,dz,.4,WOOD,'boards')
        for sign in (-1,1):b.triangle((cx,cy,5),(cx,cy+sign*dy*.45,dz*.8),(cx,cy,dz*.9),[.67,.61,.43],'weave')
    elif family=='shrine':
        b.slab(x0,x1,y0,y1,0,STONE,'masonry');b.cone(cx,cy,0,min(dx,dy)*.35,dz*.25,min(dx,dy)*.28,STONE)
        b.box(cx,cy,dz*.5,dx*.25,dy*.23,dz*.55,STONE,'masonry')
    elif family=='hut':
        b.cone(cx,cy,0,min(dx,dy)*.45,dz*.65,min(dx,dy)*.35,BOARDS,'boards',8)
        b.cone(cx,cy,dz*.6,min(dx,dy)*.6,dz*.4,0,ROOF,'weave',8,False)
    else:
        b.slab(x0,x1,y0,y1,1.,STONE,'masonry',1.5)
        for xx in (x0,x1):b.wall('x',xx,y0,y1,1,dz*.60,PLASTER,doors=[(cy,5.5,5.5)])
        for yy in (y0,y1):b.wall('y',yy,x0,x1,1,dz*.60,PLASTER,windows=[(cx,dx*.2,4.,min(5.,dz*.25))])
        b.frame(x0,x1,y0,y1,1,dz*.60,7);b.roof(x0-1,x1+1,y0-1,y1+1,dz*.6,dz*.35,ROOF)
        b.enclosure(x0+.8,x1-.8,y0+.8,y1-.8,1,dz*.59);b.point(x1+2,cy,1);b.point(cx,cy,1)


def build_families(structures):
    byid={s['placement_id']:s for s in structures}
    preferred={'south_inn':9860326,'small_house':9861235,'two_storey':9861238,'town_hall':9861239,'stable':9860327,
        'dock':9865495,'guard_tower':9871686,'abandoned_barn':10268968,'abandoned_house':10268969,
        'abandoned_two_storey':10268971,'chapel':10268972,'open_grave':10293403,'footbridge':9856985}
    families={}
    for s in structures:families.setdefault(s['recipe'].split(':')[1],s)
    for f,pid in preferred.items():families[f]=byid[pid]
    recipes=[];metadata={}
    for family,s in families.items():
        unit=UNIT
        if family not in preferred and not family.startswith('abandoned'):
            unit=min(UNIT,26/max(min(100,s['source_size'][0]),min(100,s['source_size'][1]),min(90,s['source_size'][2])))
        # Shared abandoned houses/halls use their canonical family coordinate frame.
        canonical=byid[9860326] if family=='abandoned_inn' else byid[9861239] if family=='abandoned_hall' else s
        center=canonical['source_local_center_xy']
        b=Kit(family,center,unit)
        if family in ('small_house','abandoned_house'):house(b,family.startswith('abandoned'))
        elif family in ('two_storey','abandoned_two_storey'):two_storey(b,family.startswith('abandoned'))
        elif family in ('south_inn','abandoned_inn'):inn(b,family.startswith('abandoned'))
        elif family in ('town_hall','abandoned_hall'):hall(b,family.startswith('abandoned'))
        elif family=='chapel':chapel(b)
        elif family in ('barn','abandoned_barn'):barn(b,family.startswith('abandoned'))
        elif family=='stable':stable(b)
        elif family=='guard_tower':tower(b)
        elif family=='dock':dock(b)
        elif family=='footbridge':bridge(b)
        elif family=='open_grave':open_grave(b)
        elif family=='forge':forge(b)
        elif family=='sawmill':sawmill(b)
        elif family=='greenhouse':greenhouse(b)
        elif family=='prison_longhouse':prison_longhouse(b)
        else:generic(b,family,s)
        recipes.append(b.validate());metadata[family]={'unit':unit,'center':center,'source_size':canonical['source_size'],
            'reference_model_id':s['model_id'],'reference_structure_id':s['placement_id']}
    tower_meta=metadata['guard_tower']
    upper=Kit('guard_tower_upper',tower_meta['center'],tower_meta['unit']);tower_upper(upper)
    recipes.append(upper.validate());metadata['guard_tower_upper']=dict(tower_meta)
    shell=Kit('guard_tower_collision',tower_meta['center'],tower_meta['unit']);tower_collision(shell)
    recipes.append(shell.validate());metadata['guard_tower_collision']=dict(tower_meta)
    return recipes,metadata
