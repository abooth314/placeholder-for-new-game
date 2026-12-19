"""Procedural follow-up trim and leaf clusters; no original mesh/art inputs."""
import copy,math


def foliage_envelope(parts):
    points=[]
    for p in parts:
        if p['primitive']=='canopy':
            points += [[p['center'][k]+sign*p['size'][k] for k in range(3)] for sign in [-1,1]]
        else:
            points += [p[k] for k in ['center','end','tip'] if k in p]
    return [[min(v[k] for v in points),max(v[k] for v in points)] for k in range(3)]


def break_up_crowns(recipe):
    old=recipe.data['parts'];foliage=[p for p in old if p['primitive'] in ['canopy','leaf']]
    target=foliage_envelope(foliage);new=[]
    for index,p in enumerate(foliage):
        if p['primitive']!='canopy':new.append(copy.deepcopy(p));continue
        for i in range(3):
            q=copy.deepcopy(p);angle=index*1.71+i*math.tau/3
            q['center']=[p['center'][0]+math.cos(angle)*p['size'][0]*.53,
                         p['center'][1]+(.24 if i==0 else -.15)*p['size'][1],
                         p['center'][2]+math.sin(angle)*p['size'][2]*.53]
            q['size']=[p['size'][0]*(.39+.045*i),p['size'][1]*(.77 if i==0 else .61),p['size'][2]*(.44+.025*i)]
            q['color']=[min(1,v*(.93+.065*i)) for v in p['color']];q['sides']=10
            new.append(q)
    actual=foliage_envelope(new)
    for p in new:
        for name in ['center','end','tip']:
            if name in p:
                p[name]=[target[k][0]+(p[name][k]-actual[k][0])*(target[k][1]-target[k][0])/(actual[k][1]-actual[k][0]) for k in range(3)]
        if p['primitive']=='canopy':
            p['size']=[p['size'][k]*(target[k][1]-target[k][0])/(actual[k][1]-actual[k][0]) for k in range(3)]
    recipe.data['parts']=[p for p in old if p['primitive'] not in ['canopy','leaf']]+new
    assert all(abs(a-b)<1e-8 for x,y in zip(target,foliage_envelope(new)) for a,b in zip(x,y))
    return recipe


def shell_trim(Recipe,moon):
    r=Recipe('moon_shell_detail' if moon else 'ember_shell_detail','stone' if moon else 'wood')
    stone=[.34,.39,.43];wood=[.23,.15,.09];iron=[.25,.26,.25]
    # Rear wall panels and roof-edge soffits in the existing hall frame. These
    # visual inserts do not fill door/window openings or add walking surfaces.
    for x in [-6.,2.,10.,16.]:
        if moon:
            r.box([x,2.1,-13.70],[2.4,2.8,.07],stone,'mineral')
            r.path([[x-1.0,.75,-13.62],[x-1.0,3.2,-13.62],[x,3.7,-13.62],[x+1.0,3.2,-13.62],[x+1.0,.75,-13.62]],.07,[.49,.54,.57],'mineral')
            for i in range(3):r.box([x-.6+i*.6,1.5,-13.58],[.09,.9,.035],[.28,.33,.37],'slate')
        else:
            r.box([x,2.3,-13.49],[.28,4.3,.20],wood,'boards')
            for y in [.7,2.2,3.8]:
                r.box([x,y,-13.33],[.39,.15,.09],iron,'plain')
                for dx in [-.11,.11]:r.ellipsoid([x+dx,y,-13.26],[.035,.04,.025],[.52,.48,.36],'plain')
    for x in [-7.,1.,9.,16.]:
        for z in [-13.4,13.4]:
            r.path([[x,9.95,z],[x,9.95,z+.60],[x,10.4,z+.92]],.13,stone if moon else wood,'mineral' if moon else 'boards')
    return r


def camp_detail(Recipe,moon):
    r=Recipe('moon_camp_detail' if moon else 'ember_camp_detail','furniture')
    cloth=[.29,.17,.36] if moon else [.43,.16,.075];wood=[.26,.18,.11];metal=[.28,.29,.27]
    if moon:
        for i in range(8):
            a=i*math.tau/8
            r.path([[2.52*math.sin(a),1.2,2.37*math.cos(a)],[1.60*math.sin(a),5.0,1.50*math.cos(a)],
                    [.48*math.sin(a),8.4,.45*math.cos(a)]],.035,[.57,.45,.33],'weave')
        for x in [-1.65,1.65]:
            r.path([[x,2.8,1.9],[x*1.8,.1,3.1]],.025,[.48,.36,.22],'weave')
            r.cone([x*1.8,-.18,3.1],.055,.5,.035,wood,'boards')
        r.ellipsoid([.75,.17,-1.2],[.45,.15,.85],cloth,'weave')
        r.ellipsoid([.75,.19,-1.75],[.43,.15,.24],[.55,.43,.34],'weave')
    else:
        # Hide seams and scalloped hems retain the established tent envelope.
        for x in [-2.8,-1.4,0.,1.4,2.8]:
            r.path([[x,3.28,-3.2],[x,5.65,0.],[x,3.28,3.2]],.035,[.64,.41,.24],'weave')
        for side in [-1,1]:
            for i in range(7):
                z=-2.65+i*.82;y=.10+.12*math.sin(i*2.)
                r.part('triangle',[side*3.22,y,z],[.02,.02,.02],cloth,'weave',
                       end=[side*3.22,y,z+.7],tip=[side*3.22,y-.28,z+.4])
            for y in [.7,2.1,3.3]:
                r.cone([side*3.,y,2.65],.22,.14,.22,[.57,.42,.22],'weave')
        r.ellipsoid([1.4,.18,-1.3],[.55,.16,1.0],[.31,.15,.075],'weave')
        r.ellipsoid([1.4,.2,-2.0],[.51,.17,.28],[.58,.36,.19],'weave')
    r.box([-1.55,.28,-1.6],[.85,.55,.66],wood,'boards',solid=True)
    for z in [-1.94,-1.26]:r.box([-1.55,.30,z],[.9,.12,.07],metal,'plain')
    r.ellipsoid([-1.52,.62,-1.60],[.17,.07,.14],[.58,.42,.20],'plain')
    return r


def followup_recipes(Recipe):
    return [shell_trim(Recipe,True),shell_trim(Recipe,False),camp_detail(Recipe,True),camp_detail(Recipe,False),hoist_load(Recipe)]


def hoist_load(Recipe):
    r=Recipe('hoist_load','wood')
    # Local crane frame: below the existing hook. Native placement checks the
    # whole load footprint against the bank before enabling this addition.
    for y,z in [(1.15,6.4),(1.15,6.9),(1.15,7.4),(1.54,6.65),(1.54,7.15)]:
        r.beam([-.35,y,z],[1.75,y,z],.24,[.32,.22,.13],'bark',sides=10)
    r.box([.7,1.34,6.9],[2.1,.82,1.48],[.32,.22,.13],'boards',solid=True,collision_only=True)
    for x in [.0,1.4]:
        r.path([[x,1.1,6.12],[x,1.83,6.65],[x,1.7,7.52],[x,.91,7.30],[x,.91,6.30],[x,1.1,6.12]],
               .055,[.53,.40,.24],'weave')
        r.path([[.69,2.20,6.84],[x,1.83,6.65]],.045,[.53,.40,.24],'weave')
    return r
