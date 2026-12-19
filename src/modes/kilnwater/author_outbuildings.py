"""Independent procedural smithy, lumbermill, timber shelter and longhouse.

Numeric basis: measurement.detail-profile-106848/106834/114127/107111.
Secondary model variants still share a disclosed approximate family recipe.
"""
import math
from recipe_kit import STONE,WOOD,BOARDS,ROOF,MOSS,IRON

def forge(b):
    floor=1.7558
    # Keep stair notches through the raised foundation; the large native body
    # needs each final flight to continue slightly beyond the source portal.
    for rect in ((-7.8,8.8,-9.,9.),(-10.5,-7.8,-9.,-7.2),(-10.5,-7.8,-1.2,9.),
                 (8.8,11.3,-9.,-3.),(8.8,11.3,3.,9.)):
        b.slab(*rect,floor,STONE,'masonry',3.5)
    for x,c in ((-9.3618,-4.2083),(10.3451,0.)):
        b.wall('x',x,-7.5,7.5,floor,7.6,STONE,doors=[(c,4.465,4.25)])
    for y in (-7.5,7.5):b.wall('y',y,-9.36,10.35,floor,7.6,STONE,windows=[(-3.5,2.8,3.,2.6),(5.,2.8,3.,2.6)])
    b.roof(-13.6,14.58,-10.8,10.8,7.55,6.25,[.42,.42,.36])
    for x in (-9.5,10.5):
        for y in (-7.7,7.7):b.box(x,y,4.5,1.1,1.1,7.2,WOOD)
    b.stairs('x',-4.2083,5.2,-15.,-7.7,0.,floor,False)
    b.stairs('x',0.,5.2,15.,8.6,0.,floor,False)
    # Broad attached octagonal kiln and a crooked flue, absent from the old
    # generic rectangle. Closed native solids are an envelope approximation.
    cx,cy=-15.5,11.4
    for z,r,h,top in ((-1.,11.7,4.5,11.1),(3.5,11.1,7.,8.3),(10.5,8.3,5.,4.5),(15.5,4.5,4.,2.4)):
        b.cone(cx,cy,z,r,h,top,[.44,.45,.39],'masonry',12)
    b.beam((cx,cy,18.5),(cx-3.2,cy,25.8),1.9,[.43,.44,.38],'masonry')
    b.cone(cx-3.2,cy,25.0,2.7,1.0,2.7,STONE,'masonry',8,False)
    b.box(cx,cy-10.8,3.3,5.8,.15,4.4,[.13,.15,.14],'plain',False)
    b.box(-3.5,5.3,2.65,6.,1.8,1.6,BOARDS)
    b.box(3.,4.8,2.5,1.4,1.8,1.5,IRON,'mineral')
    b.enclosure(-8.8,9.8,-6.9,6.9,floor,7.4)
    for p in ((-15,-4.2083,0.),(-8.,-4.2083,floor),(0.,0.,floor),(12.,0.,floor),(16.,0.,0.)):b.point(*p)

def sawmill(b):
    floor=1.70
    for rect in ((-27.,13.,-19.4,19.4),(-31.,-27.,-19.4,-5.),(-31.,-27.,5.,19.4)):
        b.slab(*rect,floor,STONE,'masonry',3.7)
    b.slab(-13.,12.,-17.5,17.5,floor,BOARDS,'boards')
    for x in (-12.5,11.5):
        for y in (-17.,-5.5,6.,17.):b.box(x,y,7.4,1.0,1.0,12.,WOOD)
    for y in (-17.,17.):
        b.box(0.,y,3.4,24.,.7,3.4,BOARDS)
        b.beam((-12.5,y,12.7),(11.5,y,12.7),.4,WOOD)
    b.wall('x',11.8,-17.,17.,floor,13.1,[.45,.47,.35],windows=[(-10.,3.2,4.3,3.2),(0.,3.2,4.3,3.2),(10.,3.2,4.3,3.2)])
    b.roof(-16.,15.1,-19.8,19.88,13.2,8.4,MOSS,gable=BOARDS)
    # Open side work bay and lower lean-to, with a continuous supported floor.
    for y in (-15.,0.,15.):b.box(-29.,y,5.2,1.,1.,7.,WOOD)
    for y0,y1 in ((-18.,18.),):
        for a,c in (((-32.,y0,8.2),(-12.,y0,14.2)),((-32.,y1,8.2),(-12.,y1,14.2))):b.beam(a,c,.38,WOOD)
        b.triangle((-32.,y0,8.2),(-32.,y1,8.2),(-12.,y1,14.2),MOSS,'shingles')
        b.triangle((-32.,y0,8.2),(-12.,y1,14.2),(-12.,y0,14.2),MOSS,'shingles')
    for y in (-15.,-7.5,0.,7.5,15.):b.beam((-32.,y,8.15),(-12.,y,14.15),.25,WOOD)
    # Open cupola under the measured 30-unit cap.
    b.box(0.,0.,22.,5.7,5.7,.55,WOOD)
    for x in (-2.3,2.3):
        for y in (-2.3,2.3):b.box(x,y,24.7,.45,.45,5.1,WOOD)
    b.cone(0.,0.,27.0,4.2,3.,.1,MOSS,'shingles',4,False)
    b.box(-23.,11.,2.5,10.,2.5,1.4,BOARDS)
    b.stairs('x',0.,8.,-37.,-26.8,-.1,floor,False)
    b.enclosure(-12.,11.,-16.5,16.5,floor,13.1)
    for p in ((-37.,0.,-.1),(-29.,0.,floor),(-18.,0.,floor),(0.,0.,floor),(8.,10.,floor)):b.point(*p)

def greenhouse(b):
    # The source is a broken open timber frame, not a glazed closed room.
    for x in (-5.8,9.7):
        for y in (-10.7,6.0):
            b.box(x,y,.8,2.5,2.5,3.6,WOOD)
            b.box(x,y,6.2,1.15,1.15,11.4,WOOD)
    for y in (-10.7,6.):
        b.beam((-7.8,y,9.5),(11.7,y,9.5),.65,WOOD)
        b.beam((-7.8,y,9.5),(2.,y,15.1),.48,WOOD)
        b.beam((2.,y,15.1),(11.7,y,9.5),.48,WOOD)
        for x in (-5.8,9.7):b.beam((x,y,7.),(x+(2.5 if x<0 else -2.5),y,9.5),.3,WOOD)
    for x in (-5.8,9.7):
        b.beam((x,-12.3,9.3),(x,8.2,9.3),.55,WOOD)
        b.box(x,-2.5,4.2,.55,8.0,.5,WOOD)
    b.beam((2.,-13.4,15.1),(2.,8.7,15.1),.45,WOOD)
    for y in (-11.,-6.,-1.,4.,8.):
        b.beam((-7.6,y,9.6),(2.,y,15.),.23,WOOD)
        b.beam((2.,y,15.),(11.5,y,9.6),.23,WOOD)
    for side in (-1,1):
        for i in range(9):
            if (i+side)%4==0:continue
            x=2.+side*(1.+i*.95);z=15.1-abs(x-2.)*.55
            b.box(x,-2.3+(i%3-1)*1.5,z,.8,12.-i%3*2.,.25,[.39,.42,.29],'boards',False)
    for p in ((2.,-16.,0.),(2.,-5.,0.),(2.,2.,0.),(2.,11.,0.)):b.point(*p)

def prison_longhouse(b):
    floor=1.84
    b.slab(-18.4,18.3,-8.9,8.9,floor,BOARDS,'boards',.45)
    for x in (-17.,-8.5,0.,8.5,17.):
        for y in (-8.,8.):b.box(x,y,.45,1.0,1.0,3.,WOOD)
    for x in (-18.4,18.3):b.wall('x',x,-8.9,8.9,floor,9.5,BOARDS)
    for y in (-8.9,8.9):b.wall('y',y,-18.4,18.3,floor,9.5,[.48,.47,.36],doors=[(-4.5,3.5,4.3)],windows=[(9.,2.,4.3,2.5)])
    b.frame(-18.5,18.4,-9.,9.,floor,9.45,7.5)
    b.roof(-20.8,20.1,-10.54,10.73,9.45,5.13,[.42,.37,.29])
    for y in (-8.9,8.9):b.stairs('y',-4.5,4.0,y+(-5.5 if y<0 else 5.5),y,0.,floor,False)
    b.enclosure(-18.,17.9,-8.5,8.5,floor,9.4)
    for p in ((-4.5,-15.,0.),(-4.5,-7.,floor),(0.,0.,floor),(-4.5,7.,floor),(-4.5,15.,0.)):b.point(*p)
