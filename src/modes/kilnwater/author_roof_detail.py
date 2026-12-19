"""Editable roof profiles and pointed trim from measured numeric envelopes.

These are independent primitive compositions, not source mesh tessellation.
Research basis: measurement.detail-profile-108024 / 108031 / 106695.
"""
import math
from recipe_kit import WOOD, BOARDS, STONE

HOUSE_PROFILE=((-8.55,4.45),(-3.,6.65),(3.7,9.40),(8.,11.05),(12.7,12.18),(18.,10.95),(23.6,9.20))

def house_pitch(x):
    for (a,u),(b,v) in zip(HOUSE_PROFILE,HOUSE_PROFILE[1:]):
        if x<=b:return u+(v-u)*max(0,(x-a)/(b-a))
    return HOUSE_PROFILE[-1][1]

def house_roof(b,color):
    # The source's principal ridge follows local Y. The western low wing
    # continues its rising pitch; two perpendicular equal gables were wrong.
    def sheet(xs,limits,rows):
        grid=[]
        for x in xs:
            lo,hi=limits(x);points=[]
            for j in range(rows+1):
                t=j/rows;y=lo+(hi-lo)*t
                z=house_pitch(x)+.46*abs(2*t-1)**3+.08*math.sin(j*2.1+x*.43)
                points.append((x,y,z))
            grid.append(points)
        for i in range(len(xs)-1):
            for j in range(rows):
                a,c,d,e=grid[i][j],grid[i+1][j],grid[i+1][j+1],grid[i][j+1]
                shade=[v*(.90+.07*math.sin(i*2.3+j*.71)) for v in color]
                b.triangle(a,c,d,shade,'weave');b.triangle(a,d,e,shade,'weave')
        edges=[grid[0],grid[-1],[r[0] for r in grid],[r[-1] for r in grid]]
        for edge in edges:
            for a,c in zip(edge,edge[1:]):
                lower_a=(a[0],a[1],a[2]-.72);lower_c=(c[0],c[1],c[2]-.72)
                b.triangle(a,lower_a,lower_c,color,'weave');b.triangle(a,lower_c,c,color,'weave')
                b.beam(a,c,.19,color,'weave')
        # Overlapping collision-only strips close the shell while preserving
        # the sloping visible recipe and the verified standing/stair volume.
        lo,hi=xs[0],xs[-1];count=math.ceil((hi-lo)/.85)
        for i in range(count):
            x=lo+(hi-lo)*(i+.5)/count;ya,yc=limits(x)
            b.box(x,(ya+yc)/2,house_pitch(x)-.18,(hi-lo)/count+.06,yc-ya,.94,
                  color,'weave',True,collision_only=True)
    sheet([-8.55,-5.,-1.,3.7],lambda x:(-10.5,5.7),6)
    sheet([3.7,8.,12.7,18.,23.6],lambda x:(-11.0-2.3*max(0,1-abs(x-12.7)/9.0),21.3-.08*abs(x-12.7)),10)
    # Main north/south gables belong above the upper timber tier. They do not
    # cover the lower western room or change its real opening/stair controls.
    for y in (-9.73,18.45):
        for (x,z),(xx,zz) in zip(HOUSE_PROFILE[2:],HOUSE_PROFILE[3:]):
            a=(x,y,8.64);c=(xx,y,8.64);d=(xx,y,zz-.65);e=(x,y,z-.65)
            b.triangle(a,c,d,BOARDS);b.triangle(a,d,e,BOARDS)
            b.beam(e,d,.15,WOOD)
        b.beam((6.,y,8.7),(12.7,y,11.5),.13,WOOD)
        b.beam((12.7,y,11.5),(20.,y,8.7),.13,WOOD)

def pointed_trim(b,axis,fixed,center,width,bottom,height,color=STONE,pane=False):
    """Pointed frame over an existing pane, or a non-solid gable panel.

    Existing glass/roof collision remains authoritative. Texture-bearing source
    panels are not claimed to be open server line-of-sight apertures.
    """
    top=bottom+height;spring=top-height*.25;half=width*.5
    def p(a,z):return (fixed,a,z) if axis=='x' else (a,fixed,z)
    if pane:
        if axis=='x':b.box(fixed,center,(bottom+top)/2,.08,width,height,[.22,.30,.28],'plain',False)
        else:b.box(center,fixed,(bottom+top)/2,width,.08,height,[.22,.30,.28],'plain',False)
    outline=[p(center-half,bottom),p(center-half,spring),p(center-half*.67,top-height*.10),p(center,top),
             p(center+half*.67,top-height*.10),p(center+half,spring),p(center+half,bottom)]
    for a,c in zip(outline,outline[1:]):b.beam(a,c,.10,color,'masonry')
    for sign in (-1,1):
        b.triangle(p(center+sign*half,top),p(center+sign*half,spring),p(center,top),color,'masonry')
    b.beam(p(center,bottom+.04),p(center,top-.12),.05,WOOD)
    b.beam(p(center-half,bottom+height*.40),p(center+half,bottom+height*.40),.05,WOOD)

def inn_roof(b,color,wall):
    # The broad crossing ridge is distinct from the two long lower roof runs.
    # Three rear gabled projections replace the invented five front dormers.
    b.roof(-37.5,21.3,-13.4,5.8,12.3,5.75,color)
    start=len(b.row['parts'])
    b.roof(-19.2,19.9,3.8,18.5,12.3,5.75,color)
    for p in b.row['parts'][start:]:
        if p['primitive']=='roof':p['collision_only']=True
    centers=(-10.5,-.55,9.4)
    crossing=.60*3.15/3.05
    xs=sorted([-19.2,19.9]+[x+d for x in centers for d in (-3.15,-crossing,0.,crossing,3.15)])
    def rear_z(y):return 12.3+5.75*(1-abs(y-11.15)/7.35)
    for x0,x1 in zip(xs,xs[1:]):
        a=(x0,3.8,rear_z(3.8));c=(x1,3.8,rear_z(3.8));d=(x1,11.15,18.05);e=(x0,11.15,18.05)
        b.triangle(a,c,d,color,'shingles');b.triangle(a,d,e,color,'shingles')
        bay=next((x for x in centers if abs((x0+x1)/2-x)<3.15),None)
        # Preserve the main skin up to its actual intersection with each
        # dormer pitch. A rectangular cut left daylight beside the cheeks.
        def end_y(x):
            if bay is None:return 18.5
            pitch=18.65-3.05*abs(x-bay)/3.15
            return min(18.5,max(11.15,11.15+(18.05-pitch)*7.35/5.75))
        y0,y1=end_y(x0),end_y(x1)
        a=(x0,11.15,18.05);c=(x1,11.15,18.05);d=(x1,y1,rear_z(y1));e=(x0,y0,rear_z(y0))
        if y1>11.15001:b.triangle(a,c,d,color,'shingles')
        if y0>11.15001:b.triangle(a,d,e,color,'shingles')
    # The source 19.6793 high band is at the WEST end, not the crossing
    # ridge. An authored upturned cap restores that localized silhouette.
    for ya in (-13.4,5.8):
        a=(-36.75,ya,12.3);c=(-32.,ya,12.3)
        d=(-32.,-4.12,18.05);e=(-36.75,-4.12,19.68)
        b.triangle(a,c,d,color,'shingles');b.triangle(a,d,e,color,'shingles')
        b.beam(e,d,.18,color,'shingles')
    b.triangle((-36.75,-13.4,12.3),(-36.75,5.8,12.3),(-36.75,-4.12,19.68),BOARDS)
    b.roof(-9.5,8.5,-13.4,3.8,16.05,2.35,color,axis='y',gable=BOARDS)
    for x in centers:
        # Inset gable/pane beneath a real overhang. Closing the eave end or
        # leaving the main skin through this bay hid the measured window.
        b.box(x,15.05,14.15,6.3,.24,2.9,wall,'mineral')
        b.triangle((x-3.15,15.05,15.6),(x+3.15,15.05,15.6),(x,15.05,18.65),BOARDS)
        # A shallow apron closes the main-roof cut in front of the pane;
        # keeping the original high plane here would mask its lower half.
        a=(x-3.15,15.05,12.7);c=(x+3.15,15.05,12.7)
        d=(x+3.15,18.5,12.3);e=(x-3.15,18.5,12.3)
        b.triangle(a,c,d,color,'shingles');b.triangle(a,d,e,color,'shingles')
        for side in (-1,1):
            xx=x+side*3.15
            b.triangle((xx,3.8,15.6),(xx,18.25,15.6),(x,18.25,18.65),color,'shingles')
            b.triangle((xx,3.8,15.6),(x,18.25,18.65),(x,3.8,18.65),color,'shingles')
            b.box(xx,13.5,14.15,.20,3.1,2.9,wall,'mineral')
        b.beam((x,3.8,18.65),(x,18.25,18.65),.18,color,'shingles')
        pane=[(x-1.98,15.20,13.53),(x+1.98,15.20,13.53),(x+1.98,15.20,16.4),
              (x,15.20,17.56),(x-1.98,15.20,16.4)]
        for i in range(1,len(pane)-1):b.triangle(pane[0],pane[i],pane[i+1],[.23,.31,.29],'plain')
        b.box(x,15.05,15.545,3.96,.13,4.03,[.23,.31,.29],'plain',True,collision_only=True)
        pointed_trim(b,'y',15.23,x,3.96,13.53,4.03,WOOD)
    # Central front gable and heavy framing around its chimney bay.
    for x0,x1,z0,z1 in ((-9.5,0.,16.05,18.4),(0.,8.5,18.4,16.05)):
        b.triangle((x0,-10.95,12.4),(x1,-10.95,12.4),(x1,-10.95,z1),BOARDS)
        b.triangle((x0,-10.95,12.4),(x1,-10.95,z1),(x0,-10.95,z0),BOARDS)
        b.beam((x0,-11.02,z0),(x1,-11.02,z1),.22,WOOD)
    for x in (-8.7,8.1):
        b.beam((x,-11.02,7.5),(x,-11.02,15.6),.24,WOOD)
        pointed_trim(b,'y',-11.04,x,5.1,7.8,4.45,WOOD)
