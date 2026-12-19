"""Compile editable procedural families and native placements from survey inputs.

This step needs only repository files. Original textures, models, audio and the
external archive are not opened or included. Run author_recipes.py to regenerate.
"""
import json
import math
from pathlib import Path
from author_architecture import build_families
from author_props import build as build_prop, height as prop_height
from author_survey import MAJOR, native
from author_landcover import generate as generate_landcover
from author_pose import fit_fixtures,posed_bounds,quaternion_matrix

HERE=Path(__file__).resolve().parent
SURVEY=HERE/'survey'
NATIVE=.55


def read(name):return json.loads((SURVEY/name).read_text(encoding='utf-8'))
def stable_write(path,text):
    if not path.exists() or path.read_text(encoding='utf-8')!=text:path.write_text(text,encoding='utf-8')
def write(path,obj):stable_write(path,json.dumps(obj,indent=2)+'\n')


def run():
    generate_landcover()
    structures=read('structures.json')
    recipes,families=build_families(structures)
    models=read('prop-models.json');props=read('props.json');furnishings=read('furnishings.json')
    plants=sorted([m for m in models if m['family'] and ('pine' in m['family'] or m['family'].endswith('tree'))],
                  key=lambda m:(-m['count'],m['model_id']))[:20]
    variants={m['model_id']:m['family']+'_m'+str(m['model_id']) for m in plants}
    names=sorted({x['family'] for x in props if x['model_id'] not in variants} | {x['family'] for x in furnishings} |
                 {'staging_dome','sprint_cache','aid_cache'})
    recipes += [build_prop(name) for name in names]
    recipes += [build_prop(variants[m['model_id']],m) for m in plants]
    fixture_fits=fit_fixtures(recipes,models,furnishings,prop_height)
    assert len(recipes)<=128,len(recipes)
    architecture=recipes[:len(families)]
    primary={'small_house','abandoned_house','two_storey','abandoned_two_storey','south_inn','abandoned_inn',
             'town_hall','abandoned_hall','chapel','barn','abandoned_barn','stable','guard_tower','guard_tower_upper',
             'guard_tower_collision','dock','footbridge','open_grave'}
    dwellings={'small_house','abandoned_house','two_storey','abandoned_two_storey','south_inn','abandoned_inn'}
    write(HERE/'content/architecture.json',{'schema':1,'visuals':[r for r in architecture if r['id'].split(':')[1] in primary-dwellings]})
    write(HERE/'content/architecture-dwellings.json',{'schema':1,'visuals':[r for r in architecture if r['id'].split(':')[1] in dwellings]})
    write(HERE/'content/architecture-outskirts.json',{'schema':1,'visuals':[r for r in architecture if r['id'].split(':')[1] not in primary]})
    furnishing_families={'church_pew','chandelier','candelabra','candelabra_tipped','rug','painting','cloth_roll'}
    base=recipes[len(families):len(families)+len(names)]
    write(HERE/'content/scenery.json',{'schema':1,'visuals':[r for r in base if r['id'].split(':')[1] not in furnishing_families]})
    write(HERE/'content/scenery-furnishings.json',{'schema':1,'visuals':[r for r in base if r['id'].split(':')[1] in furnishing_families]})
    write(HERE/'content/scenery-trees.json',{'schema':1,'visuals':recipes[len(families)+len(names):]})
    write(SURVEY/'recipe-families.json',families)
    rows=[];runtime=[]
    structures.sort(key=lambda s:MAJOR.index(s['placement_id']) if s['placement_id'] in MAJOR else 1000+s['placement_id'])
    for s in structures:
        family=s['recipe'].split(':')[1];meta=families[family]
        x,y,z=s['source_xyz'];u,v,h=native(x,y,z)
        ratio=1. if s['model_id']==meta['reference_model_id'] else max(s['source_size'])/max(meta['source_size'])
        ratio=max(.25,min(2.,ratio))
        outer=math.sqrt((1-math.tanh(max(0,abs((y-1000)*NATIVE)-350)/180)**2)*
                        (1-math.tanh(max(0,abs((x-2250)*NATIVE)-350)/180)**2))
        outer=max(.16,outer);scale=min(4.,NATIVE/meta['unit']*ratio*outer)
        cx,cy=meta['center'];detailed=s['placement_id'] in MAJOR
        name={9860326:'Southshore Inn',9861239:'Southshore Town Hall',10268972:'Tarren Mill Chapel',
              10268971:'Tarren Mill Inn',9856985:'Eastern River Bridge',9865495:'Southshore Docks',
              10268968:'Tarren Mill Barn',9871686:'Southshore North Tower'}.get(s['placement_id'],s['source_name'].replace('_',' ').title())
        floor={'south_inn':.423,'abandoned_inn':.423,'small_house':4.1,'abandoned_house':4.1,
            'two_storey':-.5,'abandoned_two_storey':-.5,'chapel':1.94,'town_hall':.998,'abandoned_hall':.998,
            'barn':1.86,'abandoned_barn':1.86,'prison_longhouse':1.84,'forge':1.7558,'sawmill':1.70}.get(family,0.)
        width=meta['source_size'][1]*meta['unit']*scale;depth=meta['source_size'][0]*meta['unit']*scale
        rows.append(f'  {{{s["placement_id"]},"{s["recipe"]}","{name}",{{{u:.6f},{v:.6f}}},{h:.6f},'
            f'{math.radians(s["source_rotation_deg"]):.8f},{scale:.7f},{meta["unit"]:.7f},{cx:.6f},{cy:.6f},'
            f'{width:.6f},{depth:.6f},{floor:.6f},{str(detailed).lower()}}},')
        runtime.append({'id':s['id'],'recipe':s['recipe'],'scale':scale,'outer_scale':outer,
            'source_tilt_omitted_deg':s['source_tilt_deg'],'family_reference':meta['reference_structure_id'],'detailed':detailed})
    stable_write(HERE/'structure_placements.inc','// Generated editable native controls. See survey/structures.json.\n'+'\n'.join(rows)+'\n')
    bymodel={m['model_id']:m for m in models};pr=[];adaptations=[];bindings=[]
    for m in models:
        if m['family']:bindings.append({'id':'binding.prop-'+str(m['model_id']),'model_id':m['model_id'],
            'reference_ids':['model.m2-'+str(m['model_id'])],
            'recipe':'kilnwater:'+variants.get(m['model_id'],m['family']),
            'measured_crown':m['model_id'] in variants})
    for p in props:
        m=bymodel[p['model_id']];lo,hi=m['bounds'];dx,dy,dz=[hi[i]-lo[i] for i in range(3)]
        f=p['family'];target=max(.06,dz*NATIVE*p['scale']);base=prop_height(f)
        scale=max(.1,min(4.,target/base))
        if f in ('fence','boardwalk','dead_wood','rowboat'):
            scale=max(.15,min(4.,max(dx,dy)*NATIVE*p['scale']/dict(fence=3.6,boardwalk=4.,dead_wood=3.,rowboat=3.6)[f]))
        elif abs(target-base*scale)>.20:adaptations.append({'id':p['id'],'target_height':target,'height':base*scale})
        x,y,z=p['xyz'];u,v,h=native(x,y,z);offset=(z-p['ground_z'])*NATIVE
        fixed=f in ('rowboat','dome')
        flora='pine' in f or f.endswith('tree') or f.startswith('shrub') or f=='herb'
        crown=math.hypot(dx,dy)*base*scale/max(.01,dz)*.5
        recipe=variants.get(m['model_id'],f)
        # These procedural families run along local X. Several source models
        # run along local Y, independently of their retained ADT yaw.
        axis_turn=math.pi/2 if f in ('fence','boardwalk','dead_wood','rowboat') and dy>dx else 0.
        pr.append(f'  {{{p["id"].split(".")[-1]},"kilnwater:{recipe}",{{{u:.5f},{v:.5f}}},{h if fixed else offset:.5f},'
            f'{math.radians(p["rotation"])+axis_turn:.7f},{scale:.6f},{str(fixed).lower()},{str(flora).lower()},{base*scale:.5f},{crown:.5f}}},')
        if axis_turn:adaptations.append({'id':p['id'],'native_family_axis_turn_degrees':90.,'source_yaw_preserved_before_family_axis_conversion':p['rotation']})
    stable_write(HERE/'prop_placements.inc','// Numeric source placements; project-authored procedural families.\n'+'\n'.join(pr)+'\n')
    fr=[];pose_adaptations=[]
    for a in furnishings:
        x,y,z=a['local_xyz'];offset,extent,up=posed_bounds(a);h=max(.008 if a['family'] in ('rug','book') else .1,extent*NATIVE)
        f=a['family'];scale=min(3.5,max(.1,h/prop_height(f)))
        qx,qy,qz,qw=a['local_rotation_xyzw'];yaw=math.atan2(2*(qw*qz+qx*qy),1-2*(qy*qy+qz*qz))
        if f=='candelabra_tipped':
            q=quaternion_matrix(a['local_rotation_xyzw']);yaw=math.atan2(q[1][2],q[0][2])
        x+=offset[0];y+=offset[1];z+=offset[2]
        if up<.9998:pose_adaptations.append({'id':a['id'],'reference_ids':['pose.'+a['id']],
            'posed_bounds_floor_offset':offset,'posed_height':extent,'source_up_dot':up,
            'note':'Full source quaternion informs placement envelope. Procedural family remains upright with projected yaw; exact tilted silhouette is approximate.'})
        fr.append(f'  {{{a["parent_placement_id"]},{a["id"].split("-")[-1]},"kilnwater:{f}",{x:.5f},{y:.5f},{z:.5f},{yaw:.7f},{scale:.6f}}},')
    stable_write(HERE/'furnishing_placements.inc','// Active selected sets. Recipe primitives are independently authored.\n'+'\n'.join(fr)+'\n')
    write(SURVEY/'runtime-placements.json',runtime);write(SURVEY/'prop-scale-adaptations.json',adaptations)
    write(SURVEY/'prop-bindings.json',bindings)
    write(SURVEY/'fixture-fits.json',fixture_fits);write(SURVEY/'fixture-pose-adaptations.json',pose_adaptations)
    audit={'visuals':len(recipes),'architecture_families':len(families),'prop_families':len(names),
        'measured_plant_variants':len(variants),'prop_visuals':len(names)+len(variants),
        'parts':sum(len(r['parts']) for r in recipes),'maximum_parts':max(len(r['parts']) for r in recipes),
        'source_vertices_used':0,'source_pixels_used':0,'source_audio_used':0,
        'payload_scope':'No original model mesh vertices, texture pixels or audio samples. Numeric terrain heights and placement measurements are retained separately.',
        'structures':len(rows),'terrain_props':len(pr),'selected_furnishings':len(fr),
        'source_particle_emitters_excluded':len(read('emitter-exclusions.json')),
        'unused_base_recipes_omitted':sorted(({m['family'] for m in models if m['family']}|{r['family'] for r in furnishings}|{'staging_dome','sprint_cache','aid_cache'})-set(names))}
    write(SURVEY/'recipe-audit.json',audit);print(json.dumps(audit))


if __name__=='__main__':run()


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
