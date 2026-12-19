"""Editable native recipes for surveyed Gulch landmarks and small scenery.

The factories receive the existing recipe authoring helpers. No original mesh,
texture or raster image is read or copied into these runtime assets.
"""
import math
import random

STONE=[.28,.34,.40];EDGE=[.48,.53,.56];WOOD=[.23,.15,.10]
PURPLE=[.25,.12,.34];RED=[.45,.08,.04];IRON=[.20,.23,.24]


def gazebo(Recipe,crescent):
    r=Recipe('moon_gazebo','stone')
    r.cone([0,-.4,0],5.6,.4,5.6,STONE,'slate')
    r.box([0,.08,0],[8.2,.18,8.2],STONE,'slate',solid=True,walkable=True)
    for i in range(6):
        a=i*math.tau/6;x=4.85*math.cos(a);z=4.85*math.sin(a)
        r.cone([x,-.7,z],.78,2.0,.42,STONE,'mineral',solid=True)
        r.cone([x,1.2,z],.42,10.3,.53,[.29,.25,.29],'boards',solid=True)
        r.path([[x,0,z],[x*.90,3.,z*.90],[x*.82,7.,z*.82],[x*1.17,11.9,z*1.17]],.38,WOOD,'boards')
        r.cone([x,11.1,z],.67,.5,.76,EDGE,'mineral')
        r.path([[x*.95,9.2,z*.95],[x*.79,11.2,z*.79],[x*.44,12.2,z*.44]],.18,EDGE)
        r.ellipsoid([x*.96,8.5,z*.96],[.16,.26,.16],[.40,.73,.89])
    rings=[(0.12,15.1),(.27,14.85),(.44,13.6),(.67,11.8),(.85,11.3),(1.,12.45)]
    segments=24
    def point(ring,i):
        radius,height=rings[ring];a=i*math.tau/segments
        flare=1.+.045*math.cos(a*6)
        return [7.35*radius*math.cos(a)*flare,height,7.15*radius*math.sin(a)*flare]
    for ring in range(len(rings)-1):
        for i in range(segments):
            ink=[PURPLE[k]*(.88+.025*(i%5)) for k in range(3)]
            r.quad(point(ring,i),point(ring,i+1),point(ring+1,i+1),point(ring+1,i),ink,'shingles')
    r.path([point(5,i) for i in range(segments+1)],.19,EDGE,'mineral')
    r.path([point(4,i) for i in range(segments+1)],.095,[.31,.25,.37],'boards')
    for i in range(0,segments,4):
        rib=[point(ring,i) for ring in range(len(rings))]
        edge=rib[-1];rib.append([edge[0]*1.08,edge[1]+.60,edge[2]*1.08])
        r.path(rib,.18,EDGE,'mineral')
    r.cone([0,14.7,0],.65,.75,.35,EDGE,'mineral')
    crescent(r,[0,16.0,0],.93,[.60,.68,.68])
    r.ellipsoid([0,16.25,0],[.20,.27,.20],[.40,.77,1.])
    r.light([0,15.9,0],[.28,.62,1.],5.5,.55)
    return r


def camp_tent(Recipe,crescent,horn,moon):
    r=Recipe('moon_camp_tent' if moon else 'ember_camp_tent','wood')
    if moon:
        # A high, open-front cloth tent, rather than the former pitched box.
        rings=[(3.0,-.35),(2.45,1.3),(1.55,5.1),(.45,8.5)]
        points=8
        def p(level,i):
            radius,y=rings[level];a=i*math.tau/points
            return [radius*math.sin(a),y,radius*.94*math.cos(a)]
        for i in range(points):
            if i in [0,7]:continue
            for level in range(len(rings)-1):
                r.quad(p(level,i),p(level,i+1),p(level+1,i+1),p(level+1,i),PURPLE,'weave')
            r.path([p(level,i) for level in range(len(rings))],.075,[.40,.32,.32],'boards')
        r.cone([0,6.6,0],.10,2.4,.06,WOOD,'boards',solid=True)
        crescent(r,[0,9.25,0],.65,[.58,.63,.56])
        for x in [-1.8,1.8]:
            r.cone([x,-1.5,1.9],.09,4.25,.075,WOOD,'boards',solid=True)
        r.path([[-1.8,2.8,1.9],[0,7.7,2.05],[1.8,2.8,1.9]],.09,[.56,.46,.39],'weave')
        r.box([0,.025,.4],[2.4,.045,2.9],[.28,.19,.34],'weave')
        r.ellipsoid([-.9,.17,-.8],[.38,.14,.66],[.24,.18,.32])
    else:
        for x in [-3.,3.]:
            for z in [-2.65,2.65]:
                r.cone([x,-1.5,z],.18,5.4,.13,WOOD,'bark',solid=True)
                for y in [.2,2.9]:r.cone([x,y,z],.21,.16,.21,[.48,.36,.20],'weave')
        r.part('roof',[0,3.2,0],[7.4,2.6,7.3],RED,'weave')
        r.box([-3.1,1.45,0],[.18,3.3,5.9],[.34,.20,.13],'weave',solid=True)
        r.box([3.1,1.45,0],[.18,3.3,5.9],[.34,.20,.13],'weave',solid=True)
        r.box([0,1.45,-2.8],[6.2,3.3,.17],[.34,.20,.13],'weave',solid=True)
        for x in [-2.9,2.9]:horn(r,[x,3.7,2.9],-1 if x<0 else 1,2.2,.65,.20)
        for x in [-3.6,3.6]:
            r.beam([x*.83,3.5,2.5],[x,-.2,4.0],.035,[.49,.36,.20],'weave')
        r.box([0,.03,0],[3.3,.06,3.5],[.40,.13,.09],'weave')
        r.box([-1.8,.2,-1.9],[1.3,.4,.7],[.25,.18,.13],'boards')
    return r


def graveyard_art(Recipe,crescent,horn,moon):
    r=Recipe('moon_graveyard_art' if moon else 'ember_graveyard_art','grave')
    # Both resurrection branches cross the centre. Keep the entire five-column
    # wave corridor open, including the homeward branch behind the guard line.
    for index,(x,z) in enumerate([(-8.,-1.8),(-6.,-4.0),(6.,-4.0),(8.,-1.8)]):
        height=[2.7,3.3,4.0,3.0,2.6][index]
        if moon:
            r.box([x,height*.46,z],[1.25,height,.65],STONE,'mineral',solid=True)
            r.cone([x,height*.92,z],.70,.55,.20,EDGE,'mineral',solid=True)
            crescent(r,[x,height*.72,z+.37],.33,[.58,.68,.72])
            r.path([[x-.56,-.2,z+.39],[x-.45,.6,z+.41],[x-.7,1.2,z+.39],
                    [x-.40,1.8,z+.39],[x-.43,height-.2,z+.33]],.055,[.21,.34,.13],'foliage')
            for j in range(4):
                r.part('leaf',[x-.55,.3+j*.42,z+.42],[.16,.10,.025],[.22,.39,.16],'foliage',
                       end=[x-.84 if j%2 else x-.22,.55+j*.42,z+.43])
        else:
            r.cone([x,-.3,z],.23,height,.12,WOOD,'bark',solid=True)
            horn(r,[x,height-.4,z],-1 if x<0 else 1,1.2,.42,.20)
            r.ellipsoid([x,height*.68,z+.22],[.33,.31,.25],[.61,.56,.40])
            for side in [-1,1]:r.ellipsoid([x+side*.12,height*.72,z+.44],[.06,.08,.035],[.10,.08,.06])
            r.box([x,height*.41,z+.24],[.50,.12,.09],RED,'weave')
    if moon:
        for x in [-6.3,6.3]:
            r.cone([x,-.3,1.2],.34,1.35,.25,STONE,'mineral',solid=True)
            r.ellipsoid([x,1.15,1.2],[.19,.27,.19],[.35,.66,.86])
            r.light([x,1.3,1.2],[.23,.55,.95],3.4,.32)
    return r


def crate(Recipe):
    r=Recipe('supply_crate','wood')
    r.box([0,.45,0],[1.05,.90,.91],[.37,.24,.13],'boards',solid=True)
    for y in [.08,.81]:
        for z in [-.47,.47]:r.box([0,y,z],[1.14,.12,.08],IRON,'plain')
        for x in [-.55,.55]:r.box([x,y,0],[.08,.12,.96],IRON,'plain')
    for x in [-.43,.43]:
        for z in [-.50,.50]:r.box([x,.46,z],[.10,.86,.08],[.26,.16,.09],'boards')
    for x in [-.42,.42]:
        for y in [.13,.76]:r.ellipsoid([x,y,.52],[.035,.035,.018],[.62,.56,.39])
    r.box([0,.918,0],[.38,.025,.27],[.60,.48,.25],'weave')
    return r


def vessels(Recipe):
    r=Recipe('field_vessels','furniture')
    r.ellipsoid([0,.36,0],[.27,.36,.27],[.34,.25,.17],solid=True)
    r.cone([0,.60,0],.18,.26,.12,[.44,.31,.18],'plain')
    r.cone([0,.84,0],.15,.045,.15,[.61,.45,.27],'plain')
    r.ellipsoid([.39,.17,.12],[.16,.17,.16],[.46,.30,.19])
    r.cone([.39,.29,.12],.13,.07,.15,[.65,.48,.30],'plain')
    r.ellipsoid([-.30,.09,.27],[.22,.09,.20],[.45,.35,.20])
    return r


def bench(Recipe):
    r=Recipe('woodland_bench','furniture')
    for x in [-.77,.77]:r.box([x,.30,0],[.18,.62,.64],WOOD,'boards',solid=True)
    r.box([0,.62,0],[1.94,.16,.70],[.31,.23,.19],'boards',solid=True)
    r.box([0,1.03,-.32],[1.93,.66,.13],[.32,.23,.24],'boards',solid=True)
    for x in [-.87,.87]:r.box([x,.94,0],[.12,.12,.74],[.47,.39,.30],'boards')
    r.box([0,.725,.02],[.76,.045,.47],[.30,.16,.36],'weave')
    # The two surveyed benches flank the woodland tent's entrance. Original
    # Retail M2 dimensions are unavailable; keep their fitted poses and use a
    # narrower editable template so their centre aisle admits a native actor.
    for part in r.data['parts']:
        part['center'][0]*=.80
        part['size'][0]*=.80
    return r


def weapon_rack(Recipe):
    r=Recipe('field_weapon_rack','wood')
    for x in [-.75,.75]:r.cone([x,-.1,0],.09,2.0,.075,WOOD,'boards',solid=True)
    for y in [.42,1.55]:r.box([0,y,0],[1.72,.13,.16],WOOD,'boards',solid=True)
    for i in range(4):
        x=-.54+i*.35
        r.beam([x,.08,.17],[x+.12,1.94,.12],.035,[.40,.28,.13],'boards')
        r.part('triangle',[x+.03,1.70,.12],[.02,.02,.02],[.49,.54,.57],'plain',
               end=[x+.21,1.72,.12],tip=[x+.12,2.19,.12])
    r.ellipsoid([0,.96,.21],[.32,.43,.06],[.45,.17,.09])
    r.ellipsoid([0,.96,.29],[.11,.12,.05],IRON)
    return r


def logging_machine(Recipe):
    r=Recipe('logging_machine','wood')
    r.box([0,.27,0],[4.6,.50,3.5],WOOD,'boards',solid=True,walkable=True)
    for x in [-1.8,1.8]:
        for z in [-1.25,1.25]:r.cone([x,-1.8,z],.20,3.1,.17,WOOD,'bark',solid=True)
    r.box([0,1.12,0],[3.65,.26,1.2],[.35,.23,.13],'boards',solid=True)
    r.cone([.9,.52,-.68],.28,2.55,.24,IRON,'plain',solid=True)
    r.box([.9,2.95,-.68],[.52,.35,1.1],IRON,'plain')
    r.ellipsoid([.9,1.75,.04],[.77,.77,.08],[.45,.49,.49])
    for i in range(18):
        a=i*math.tau/18
        r.part('triangle',[.9+.69*math.cos(a),1.75+.69*math.sin(a),.13],[.02,.02,.02],[.53,.55,.50],
               end=[.9+.69*math.cos(a+.20),1.75+.69*math.sin(a+.20),.13],
               tip=[.9+.88*math.cos(a+.07),1.75+.88*math.sin(a+.07),.13])
    r.beam([-1.6,1.45,.5],[.2,1.45,.5],.31,[.38,.27,.15],'bark')
    for x in [-2.,2.]:r.cone([x,.3,-1.45],.14,4.25,.11,WOOD,'boards',solid=True)
    r.part('roof',[0,4.1,-.45],[5.2,1.35,4.1],RED,'weave')
    r.box([-1.65,.69,1.3],[.60,.42,.35],[.40,.27,.14],'boards')
    return r


def wisps(Recipe):
    r=Recipe('woodland_wisps')
    for i in range(3):
        p=[math.sin(i*2.2)*.65,.5+i*.36,math.cos(i*2.2)*.45]
        r.part('ellipsoid',p,[.075,.10,.075],[.48,.79,1.],'plain',sides=10,latitude_bands=6)
        r.part('beacon',[p[0],p[1]-.25,p[2]],[.10,.5,.04],[.31,.63,1.],opacity=.23)
    r.light([0,.85,0],[.25,.61,1.],3.3,.30,flicker=.18)
    return r


def hollow_trunk(Recipe):
    r=Recipe('hollow_trunk','wood')
    # Numeric source comparison: the retained upright WMO spans -7.555812 to
    # +34.993993 source units relative to its placement origin. Its centre cut
    # surface is +29.9371, not an open shaft to terrain. Preserve the accepted
    # native instance scale and full recipe height, while correcting that datum.
    count=32;floor=14.864214;low=-3.75;high=17.377236710386782
    # Most of the original rim is only just above the cut; the highest source
    # Z belongs to isolated broken stubs, not a continuous tall circular wall.
    heights=[15.15+.15*math.sin(i*math.tau/count*3)+.08*math.cos(i*math.tau/count*7) for i in range(count)]
    def point(i,level,inner=False):
        i%=count;a=i*math.tau/count;radius=[16.0,14.5,11.,9.4][level]
        radius+=(1.05 if level<2 else .45)*math.sin(a*3+.3)+.30*math.cos(a*5-.4)
        if inner:radius-=1.35
        y=[low,.65,7.55,heights[i]][level]
        return [radius*math.cos(a),y,radius*.97*math.sin(a)]
    for i in range(count):
        shade=.87+.11*math.sin(i*2.1)
        ink=[.27*shade,.255*shade,.19*shade]
        for level in range(3):
            r.quad(point(i,level),point(i+1,level),point(i+1,level+1),point(i,level+1),ink,'bark')
        r.quad(point(i,2,True),point(i,3,True),point(i+1,3,True),point(i+1,2,True),[.22,.19,.13],'bark')
        r.quad(point(i,3),point(i+1,3),point(i+1,3,True),point(i,3,True),[.43,.36,.23],'boards')
        if i%2==0:
            a=i*math.tau/count;x=8.6*math.cos(a);z=8.35*math.sin(a)
            r.cone([x,floor-.08,z],1.55,heights[i]-floor+.08,1.30,ink,'bark',solid=True,collision_only=True)
            foot=point(i,0);foot[1]=-2.95
            r.path([point(i,3),point(i,2),point(i,1),foot],.14,[.32,.29,.21],'bark')
        if i%8==0:
            q=point(i,1);r.part('canopy',[q[0],q[1]+.4,q[2]],[1.6,.22,1.5],[.19,.32,.13],'foliage',sides=10)
    # The lower wood is solid. A shallow circular cut sits below the uneven rim;
    # supported strips and visible wood share the exact same local plane.
    r.cone([0,low,0],13.,floor-low-.025,8.,[.22,.20,.15],'bark',solid=True,collision_only=True)
    r.cone([0,floor-.12,0],8.,.12,8.,[.40,.31,.20],'boards')
    for z in range(-7,8):
        half=math.sqrt(8.**2-(abs(z)+.5)**2)
        r.box([0,floor-.12,z],[half*2,.24,1.01],[.40,.31,.20],'boards',solid=True,walkable=True,collision_only=True)
    for radius in [2.,4.2,6.5]:
        r.path([[radius*math.cos(i*math.tau/24),floor+.012,radius*.97*math.sin(i*math.tau/24)] for i in range(25)],
               .025,[.28,.22,.14],'boards')
    for a in [.4,2.5,4.6]:
        r.path([[math.cos(a)*2.,floor+.018,math.sin(a)*2.],
                [math.cos(a+.08)*5.,floor+.018,math.sin(a+.08)*5.],
                [math.cos(a+.04)*7.6,floor+.018,math.sin(a+.04)*7.6]],.035,[.20,.16,.10],'boards')
    for x,z in [(4.,7.),(-6.,-5.)]:
        r.path([[x,16.1,z],[x+.25,16.7,z-.3],[x+.1,high-.15,z-.1]],.15,[.30,.27,.19],'bark')
    return r


def extra_recipes(Recipe,crescent,horn):
    return [gazebo(Recipe,crescent),camp_tent(Recipe,crescent,horn,True),camp_tent(Recipe,crescent,horn,False),
            graveyard_art(Recipe,crescent,horn,True),graveyard_art(Recipe,crescent,horn,False),
            crate(Recipe),vessels(Recipe),bench(Recipe),weapon_rack(Recipe),logging_machine(Recipe),
            wisps(Recipe),hollow_trunk(Recipe),path_stone(Recipe),crane_pier(Recipe)]


def path_stone(Recipe):
    # Ground-supported turn samples for a narrow, graded exterior track. These
    # use the ordinary structure navigation contract; they add no floor/solid.
    r=Recipe('path_stone','stone')
    r.ellipsoid([.54,-.035,.23],[.14,.055,.10],[.32,.35,.32],'mineral')
    r.data['route_points']=[[0,0,0]]
    return r


def crane_pier(Recipe):
    r=Recipe('crane_pier','wood')
    r.cone([0,-.4,0],1.3,20.4,1.05,WOOD,'bark',solid=True)
    for y in [1.,9.,17.]:r.cone([0,y,0],1.38,.5,1.38,IRON,'plain')
    return r
