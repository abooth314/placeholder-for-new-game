"""Procedural fits to portable numeric component bounds, never source topology."""
from pathlib import Path
import json
import math
import random
from author_detail import author as author_detail

HERE = Path(__file__).resolve().parent


def native(p):
    return [(195.43924-p[1])*.9144, (747.776062-p[0])*.9144, (p[2]-319.54398)*.9144]


def native_yaw(e, n, source_angle, radius=1024.):
    # Analytic chart differential projected onto the same origin-transported
    # ground frame as h3::Space::frame. Fermi subtraction is not a heading.
    u, v = e/radius, n/radius
    ce, se, cv, sv = math.cosh(u), math.sinh(u), math.cosh(v), math.sinh(v)
    b = (ce*cv, se, 0., ce*sv)
    de, dn = (se*cv, ce, 0., se*sv), (ce*sv, 0., 0., ce*cv)
    direction = [-math.cos(source_angle)*y-math.sin(source_angle)*x for x,y in zip(de,dn)]
    east = (b[1], 1+b[1]*b[1]/(1+b[0]), 0., b[1]*b[3]/(1+b[0]))
    north = (b[3], b[1]*b[3]/(1+b[0]), 0., 1+b[3]*b[3]/(1+b[0]))
    dot = lambda a,c: -a[0]*c[0]+sum(x*y for x,y in zip(a[1:],c[1:]))
    return math.atan2(dot(direction,east), dot(direction,north))


def author(api):
    """Add editable small recipes and emit source-identified primitive fits."""
    box, beam, tri, cone, recipe = [api[k] for k in ('box','beam','tri','cone','recipe')]
    stone, green, iron, wood = [api[k] for k in ('OCHRE','GREEN','IRON','WOOD')]
    rng = random.Random(183018)
    # One integral spar per measured connected component. Height and horizontal
    # envelope select seven bounded silhouettes rather than duplicating clusters.
    ratios=(.32,.48,.64,.80,.96,1.16,1.40)
    for variant, radius in enumerate(r*5. for r in ratios):
        p=[]
        base=[]; shoulder=[]
        for j in range(8):
            a=j*math.tau/8
            base.append([radius*math.sin(a),0.,radius*.82*math.cos(a)])
            shoulder.append([radius*.70*math.sin(a)+.65,7.2,radius*.58*math.cos(a)-.25])
        tip=[1.0,10.,-.4]
        for j in range(8):
            k=(j+1)%8
            ink=[(.30,.32,.39),(.57,.62,.66),(.75,.79,.81),(.40,.43,.50),(.65,.70,.73),(.25,.28,.35)][j%6]
            p += [tri(base[j],base[k],shoulder[j],ink,finish='mineral'),
                  tri(base[k],shoulder[k],shoulder[j],ink,finish='mineral'),
                  tri(shoulder[j],shoulder[k],tip,ink,finish='mineral')]
            if j in (1,3):p.append(beam(shoulder[j],tip,.025,(.86,.90,.91)))
        p.append(cone((0,0,0),min(.68,radius*.34),5.,min(.4,radius*.20),(.25,.28,.34),solid=True))
        name='crystal' if variant==0 else 'crystal_'+str(variant)
        # Replace the former arbitrary seven-spar cluster under its stable ID.
        api['RECIPES'][:]=[r for r in api['RECIPES'] if r['id']!='cinderlock:'+name]
        recipe(name,p,material='stone')
    p=[]
    for i in range(20):
        x,z=rng.uniform(-2.65,2.65),rng.uniform(-2.65,2.65)
        r=rng.uniform(.10,.32);h=rng.uniform(.08,.42)
        p.append(cone((x,.01,z),r,h,r*.2,(.66,.68,.72) if i%3 else (.29,.23,.34)))
    recipe('ore_patch',p)
    # A lower closed panel with flanking masonry piers and green relief.
    p=[box((0,6.2,.8),(12.8,12.4,1.6),stone,solid=True,finish='masonry'),
       box((0,4.,-.04),(4.35,8.0,.25),(.16,.12,.075),solid=True,finish='boards')]
    for x in (-3.65,3.65):
        p += [box((x,6.,-.35),(1.6,12.0,2.1),stone,solid=True,finish='masonry'),
              box((x,.4,-.55),(2.5,.8,2.5),stone,solid=True,finish='masonry'),
              box((x,11.7,-.6),(2.4,.7,2.4),green,solid=True,finish='masonry')]
        for y in (2.,4.,6.,8.,10.):
            p += [box((x,y,-1.43),(.78,.2,.10),green),
                  box((x-.3,y+.3,-1.43),(.20,.7,.10),green)]
    p += [box((0,9.,-.45),(5.4,.7,.8),green,finish='masonry'),
          box((0,11.15,-.3),(10.5,.65,1.1),green,finish='masonry')]
    for x in (-1.5,-.75,0,.75,1.5):
        p.append(box((x,4.,-.21),(.07,7.6,.08),iron))
    api['RECIPES'][:]=[r for r in api['RECIPES'] if r['id']!='cinderlock:troll_facade']
    recipe('troll_facade',p,material='stone')
    p=[box((0,7.1,.8),(12.8,14.2,1.6),stone,solid=True,finish='masonry')]
    for x in (-3.65,3.65):
        p += [box((x,7.3,-.35),(1.6,14.6,2.1),stone,solid=True,finish='masonry'),
              box((x,14.2,-.6),(2.4,.8,2.6),green,solid=True,finish='masonry')]
    for y in (2.,7.5,12.7):p.append(box((0,y,-.25),(10.5,.6,.9),green,finish='masonry'))
    recipe('troll_crown',p,material='stone')
    # Regular patterned tiles remain independent recipes; no texture pixels.
    p=[box((0,-.04,0),(5.55,.08,5.55),(.39,.35,.24),finish='setts'),
       box((0,-.65,0),(5.55,.5,5.55),(.39,.35,.24),solid=True,collision_only=True)]
    for x in (-2.3,2.3):p.append(box((x,.02,0),(.16,.06,4.7),green))
    for z in (-2.3,2.3):p.append(box((0,.02,z),(4.7,.06,.16),green))
    for x,z in ((-1.4,-1.4),(-.65,-1.4),(-.65,-.65),(.65,.65),(1.4,.65),(1.4,1.4)):
        p.append(box((x,.015,z),(.6,.035,.6),(.53,.46,.29)))
    recipe('ruin_tile',p,material='stone')
    # Fitted broad stair. The smooth native support owns movement; the visible
    # tread faces are a recipe and cannot introduce a separate collision policy.
    grade=.55;length=10.;p=[]
    for i in range(20):
        z=-4.75+i*.5;top=grade*(z+.25)
        p.append(box((0,(top-5.)*.5,z),(12.4,top+5.,.51),stone,finish='masonry'))
    p.append(box((0,-4.6,0),(12.4,3.0,10.),stone,solid=True,collision_only=True))
    for x in (-6.15,6.15):
        p.append(box((x,.25,0),(.5,.5,10.),green,rise_z=[grade,grade]))
    api['RECIPES'][:]=[r for r in api['RECIPES'] if r['id']!='cinderlock:ruin_stairs']
    recipe('ruin_stairs',p,material='stairs',
           surfaces=[dict(center=[0,0,0],size=[12.4,.1,10.1],rise_z=grade)],
           route_points=[[0,-2.65,-4.8],[0,2.65,4.8]])
    for variant, span in enumerate((4.,10.,18.)):
        p=[beam((-span/2,0,0),(span/2,0,0),.36,wood,finish='boards'),
           beam((-span/2,-2.5,0),(span/2,0,0),.27,wood,finish='boards'),
           box((0,0,0),(span,.55,.55),wood,solid=True,collision_only=True)]
        for x in (-span*.45,span*.45):
            p += [box((x,0,0),(.18,1.0,1.1),iron),box((x,.58,0),(.45,.18,.4),iron)]
        recipe('buried_timber_'+str(variant),p,material='wood')

    data=json.loads((HERE/'fidelity.json').read_text())
    bridge_lines=['// Numeric deck-axis fits, separate from public-recreation cart paths.',
                  'inline constexpr std::array surveyed_bridges{']
    for deck in data['bridges']:
        points=['survey::Point{'+','.join(f'{v:.9f}' for v in native(p))+'}' for p in deck['endpoints_world_xyz']]
        bridge_lines.append('  BridgeDeck{{'+','.join(points)+'},'+f'{deck["width_source"]*.9144:.9f}'+'},')
    bridge_lines.append('};')
    api['write_if_changed'](HERE/'fidelity_bridges.inc','\n'.join(bridge_lines)+'\n')
    ore_keys=sorted({(round(p[0]/6.),round(p[1]/6.)) for p in data['ore_patches']})
    ore_lines=['// Regular source material-12 cells; color only, no support policy.',
               'constexpr std::array ore_material_cells{']
    ore_lines += ['  std::array{'+str(x)+','+str(y)+'},' for x,y in ore_keys]
    ore_lines.append('};')
    api['write_if_changed'](HERE/'fidelity_ore.inc','\n'.join(ore_lines)+'\n')
    rows=[]
    def add(name, point, bearing, scale, identifier, ground=False, roof=False):
        e,n,h=native(point)
        rows.append(dict(recipe=name,point=[e,n,h],yaw=native_yaw(e,n,bearing),scale=scale,
                         source_id=identifier,ground=ground,roof=roof))
    for grate in data['grates']:
        for i,p in enumerate(grate['samples_world_xyz']):
            add('grate',p,0.,1.,grate['id']+'.cell.'+str(i),True)
    for i,p in enumerate(data['ore_patches']):
        # Each regular patch is a footprint sample, not a claimed source prop.
        point=p['world_xyz'] if isinstance(p,dict) else p
        add('ore_patch',point,0.,1.,'ore-ground.cell.'+str(i),True)
    for i,p in enumerate(data['ruin_tiles']):
        add('ruin_tile',p,0.,1.,'ruin.patterned-floor.cell.'+str(i))
    for c in data['crystals']:
        d=c['dimensions_source'];height=d[2]*.9144
        ratio=max(d[:2])/max(.01,d[2]);variant=min(range(len(ratios)),key=lambda i:abs(ratios[i]-ratio))
        point=list(c['center_world_xyz']);point[2]=c['bounds_world_xyz'][0][2]
        add('crystal' if variant==0 else 'crystal_'+str(variant),point,
            c['bearing_x_north_y_west_rad'],min(4.,height/10.),c['id'],roof=c['center_world_xyz'][2]>385.)
    for c in data['doors']:
        point=list(c['center_world_xyz']);point[2]=c['bounds_world_xyz'][0][2]
        # AABB diagonals of these vertical planes give their long horizontal
        # edge. Select the inward normal independently from the chamber center.
        dx,dy=c['dimensions_source'][:2]
        tangent=c['bearing_x_north_y_west_rad']
        # PCA triangulation can bias the axis on tall rectangles; use its sign
        # and the measured plane extents to recover the horizontal edge.
        tangent=math.atan2(math.copysign(dy,math.sin(tangent)),math.copysign(dx,math.cos(tangent)))
        normal=tangent+math.pi/2
        toward=(777.45-point[0],501.47-point[1])
        if math.cos(normal)*toward[0]+math.sin(normal)*toward[1]<0:normal+=math.pi
        # Recipe front is -Z.
        scale=c['dimensions_source'][2]*.9144/8.
        add('troll_facade',point,normal+math.pi,scale,c['id'])
    for c in data['masonry']:
        if c['connected_face_count']>100:continue # an enclosure is not a solid AABB
        point=list(c['center_world_xyz']);point[2]=c['bounds_world_xyz'][0][2]
        scale=max(c['dimensions_source'])*.9144/5.
        add('troll_rubble',point,c['bearing_x_north_y_west_rad'],max(.12,min(2.5,scale)),c['id'])
    for c in data['underfloor_brackets']:
        d=c['dimensions_source'];span=max(d[:2])*.9144
        variant=min(range(3),key=lambda i:abs((4.,10.,18.)[i]-span))
        add('buried_timber_'+str(variant),c['center_world_xyz'],
            c['bearing_x_north_y_west_rad']-math.pi/2,span/(4.,10.,18.)[variant],c['id'])
    author_detail(api,rows,native,native_yaw)
    lines=['// Numeric bounds and regular samples; independently authored primitive fits.',
           'constexpr std::array fidelity_fixtures{']
    for r in rows:
        lines.append('  FidelityFixture{"'+r['recipe']+'",{'+','.join(f'{v:.7f}' for v in r['point'])+'},'
                     +f'{r["yaw"]:.9f},{r["scale"]:.7f},"{r["source_id"]}",'
                     +str(r['ground']).lower()+','+str(r['roof']).lower()+'},')
    lines.append('};')
    lines.append('constexpr std::array broad_stair{')
    for p in data['ruin_stair']['endpoints_world_xyz']:
        lines.append('  std::array{'+','.join(f'{v:.9f}' for v in native(p))+'},')
    lines.append('};')
    api['write_if_changed'](HERE/'fidelity_placements.inc','\n'.join(lines)+'\n')
    api['write_if_changed'](HERE/'fidelity-ledger.json',json.dumps(dict(schema=1,build=data['build'],
        reconstruction='Regular footprints and component envelopes, not imported topology or server collision.',
        placements=rows),separators=(',',':'))+'\n')


# Keep generated numeric authoring controls in the actual runtime pack path.
if __name__ == '__main__':
    import pathlib as _landscape_paths
    import subprocess as _landscape_process
    import sys as _landscape_python
    _landscape_script = next(parent / 'tools' / 'pack-landscape.py'
        for parent in _landscape_paths.Path(__file__).resolve().parents
        if (parent / 'tools' / 'pack-landscape.py').is_file())
    _landscape_process.run([_landscape_python.executable, str(_landscape_script), '--migrate'],
                           cwd=_landscape_script.parent.parent, check=True)
