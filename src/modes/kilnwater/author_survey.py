"""Compile numeric map-1280 evidence into editable native authoring controls.

This is an offline authoring tool, never a build/runtime dependency. It reads
measurements, not original meshes, pixels, audio, or materials. Geometry recipes
are authored separately in author_recipes.py. All generated inputs are retained
under this mode, with source hashes and explicit approximations.
"""
from __future__ import annotations

import argparse
import csv
import gzip
import hashlib
import json
import math
import struct
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCALE = .55
GRID = 533
LOW = -532.
STEP = 2.
MAJOR = [9860326, 9860327, 9861235, 9861236, 9861238, 9861239,
         9865495, 9871686, 10268968, 10268969, 10268970, 10268971,
         10268972, 10293403, 10293404, 10293407, 9856985]


def fit(value: float) -> float:
    v = value * SCALE
    return v if abs(v) <= 350 else math.copysign(350 + 180 * math.tanh((abs(v) - 350) / 180), v)


def unfit(value: float) -> float:
    v = abs(value)
    return value / SCALE if v <= 350 else math.copysign((350 + 180 * math.atanh(min(.99999, (v - 350) / 180))) / SCALE, value)


def native(x, y, z=0):
    return [round(fit(y - 1000), 5), round(fit(x - 2250), 5), round(z * SCALE, 5)]


def wmo_family(name):
    if name=='prisonlonghouse':return 'prison_longhouse'
    if 'opengrave' in name: return 'open_grave'
    if 'footbridge' in name or 'keepbridge' in name: return 'footbridge'
    if 'dock' in name: return 'dock'
    if 'chapel' in name: return 'chapel'
    if 'human_farm' in name or name in ('farm',): return 'abandoned_house' if 'abandoned' in name else 'small_house'
    if 'humantwostory' in name: return 'abandoned_two_storey' if 'abandoned' in name else 'two_storey'
    if name == 'westfall_inn': return 'south_inn'
    if 'inn' in name: return 'abandoned_inn'
    if 'townhall' in name: return 'abandoned_hall' if 'abandoned' in name else 'town_hall'
    if 'guardtower' in name and not 'ruin' in name: return 'guard_tower'
    if 'prison' in name: return 'prison_tower' if 'tower' in name else 'prison_hall'
    if 'silo' in name: return 'grain_silo'
    if 'barn' in name: return 'abandoned_barn' if 'abandoned' in name else 'barn'
    if 'stable' in name: return 'stable'
    if 'greenhouse' in name: return 'greenhouse'
    if 'blacksmith' in name: return 'forge'
    if 'lumbermill' in name: return 'sawmill'
    if 'goldmine' in name: return 'mine'
    if 'cave' in name or 'mound' in name or 'crypt' in name or 'mushroom' in name: return 'cave'
    if 'wallposttunnel' in name: return 'wall_tunnel'
    if 'stairs' in name: return 'wall_stairs'
    if 'wallpost' in name or 'greatwall_tower' in name: return 'wall_tower'
    if 'gate' in name: return 'ruin_gate' if 'ruin' in name else 'wall_gate'
    if 'wall' in name: return 'broken_wall' if 'ruin' in name or 'destroy' in name else 'curtain_wall'
    if 'ruin' in name or 'burnt' in name or 'wreck' in name: return 'burnt_house' if 'farmhouse' in name else 'ruin'
    if 'ship' in name: return 'ship'
    if 'shrine' in name: return 'shrine'
    if 'hut' in name or 'hovel' in name: return 'hut'
    return 'manor'


def prop_family(name):
    n = name.lower()
    if 'housesmoke' in n:return None
    if 'churchpew' in n:return 'church_pew'
    if 'chandelier' in n:return 'chandelier'
    if 'candelabr' in n:return 'candelabra'
    if 'rug' in n and 'rugrack' not in n:return 'rug'
    if 'painting' in n:return 'painting'
    if 'clothbolt' in n or 'clothspool' in n or 'clothyarn' in n:return 'cloth_roll'
    if 'stein' in n or 'goblet' in n:return 'vessel'
    if 'collision' in n or 'invis' in n or 'fish' in n or 'bird' in n or 'snake' in n: return None
    if 'dalaran' in n and ('shield' in n or 'dome' in n): return 'dome'
    if 'tablet' in n: return 'ruin_prop'
    if 'track' in n: return 'boardwalk'
    if 'web' in n: return 'cobweb'
    if 'streetlamp' in n: return 'lamp'
    if 'fallen' in n or 'treelog' in n: return 'dead_wood'
    if 'treehuts' in n: return 'shelter'
    if 'coraltree' in n: return 'coral'
    if 'tree' in n and 'stump' not in n and 'dead' not in n and 'burn' not in n:
        if 'silverpine' in n or 'elwynnpine' in n: return 'silver_pine'
        if 'alterac' in n: return 'autumn_pine_' + str(int(n[-2:]) % 4 if n[-2:].isdigit() else 0)
        if 'canopy' in n: return 'canopy_tree'
        return 'broad_tree'
    if 'stump' in n: return 'stump'
    if 'cargonetboxes' in n: return 'cargo_bundle'
    if 'cargonet' in n: return 'cargo_net'
    if n in ('deadmule','deadcow'): return 'carcass'
    if 'deadminecargobox' in n: return 'crate'
    if 'cannonball' in n: return 'boulder'
    if 'deadwindtotem' in n or 'taxiflag' in n: return 'sign'
    if 'flowerswreath' in n: return 'herb'
    if 'deadtre' in n or 'burnedbeam' in n or 'log' in n or 'firewood' in n or 'lumber' in n: return 'dead_wood'
    if 'outhouse' in n: return 'outhouse'
    if 'shack' in n or 'waterhut' in n or 'tent' in n: return 'shelter'
    if 'boardwalk' in n or 'smalldock' in n: return 'boardwalk'
    if 'coffin' in n or 'hearse' in n: return 'coffin'
    if 'trough' in n or 'troph' in n: return 'trough'
    if 'bone' in n or 'skull' in n or 'skeleton' in n: return 'bone'
    if 'shovel' in n or n in ('pick','cleaver01'): return 'tools'
    if 'ruin' in n or 'arch' in n or 'gate' in n or 'trellis' in n: return 'ruin_prop'
    if 'shrub' in n or 'bush' in n: return 'shrub_' + str(sum(map(ord,n)) % 4)
    if 'plant' in n or 'flower' in n or 'grass' in n or 'wheat' in n or 'pumpkin' in n: return 'herb'
    if 'fencepost' in n or 'fencetop' in n or 'fenceend' in n: return 'fence_post'
    if 'fence' in n: return 'fence'
    if 'rock' in n or 'boulder' in n: return 'boulder'
    if 'grave' in n or 'tomb' in n: return 'gravestone'
    if 'hanginglantern' in n: return 'hanging_lamp'
    if 'lamp' in n or 'lantern' in n: return 'lamp'
    if 'torch' in n or 'campfire' in n or 'firepit' in n or 'brazier' in n: return 'fire'
    if 'well' in n: return 'well'
    if 'windmill' in n: return 'windpump'
    if 'scarecrow' in n: return 'scarecrow'
    if 'silo' in n: return 'ruined_silo'
    if 'wagon' in n or 'cart' in n: return 'wagon'
    if 'hay' in n: return 'hay'
    if 'boat' in n: return 'rowboat'
    if 'brokenbarrel' in n: return 'broken_barrel'
    if 'beerkeg' in n: return 'keg'
    if 'barrel' in n or 'keg' in n: return 'barrel'
    if 'crate' in n or 'box' in n or 'chest' in n: return 'crate'
    if 'bench' in n: return 'bench'
    if 'chair' in n or 'stool' in n: return 'chair'
    if 'table' in n or 'desk' in n or 'altar' in n: return 'table'
    if 'bedcanopy' in n: return 'bed'
    if 'bed' in n or 'sleepmat' in n: return 'bed_plain'
    if 'weaponrack' in n: return 'weapon_rack'
    if 'wardrobe' in n: return 'wardrobe'
    if 'bookshelf' in n: return 'bookcase'
    if 'rugrack' in n: return 'rug_rack'
    if 'shelf' in n or 'rack' in n or 'cabinet' in n or 'bookcase' in n or 'wardrobe' in n: return 'shelf'
    if 'sign' in n: return 'sign'
    if 'sack' in n or 'basket' in n or 'bag' in n: return 'sack'
    if 'book' in n or 'scroll' in n: return 'book'
    if any(w in n for w in ('bottle','mug','plate','bowl','pot','jar','jug','bucket')): return 'vessel'
    return 'small_goods'


def write_json(path, obj):
    stable_write(path,json.dumps(obj, indent=2, ensure_ascii=False) + '\n')


def stable_write(path,text):
    if not path.exists() or path.read_text(encoding='utf-8')!=text:path.write_text(text,encoding='utf-8')


def run(root):
    from author_landcover import import_survey
    import_survey(root)
    inputs = ['evidence/client/battleground-70783-chunks.csv',
              'evidence/client/battleground-70783-heights.f32.gz',
              'evidence/client/battleground-70783-liquid-cells.csv',
              'evidence/client/battleground-70783-placements.csv',
              'evidence/client/battleground-70783-wmo.json',
              'evidence/client/m2-geometry.json.gz',
              'evidence/client/active-wmo-props.json', 'data/anchors.json', 'data/structures.json',
              'data/landcover-vectors.json','data/detail-models.json']
    def read(name): return json.loads((root / name).read_text(encoding='utf-8'))
    rows = list(csv.DictReader((root / inputs[0]).open(encoding='utf-8')))
    raw = gzip.decompress((root / inputs[1]).read_bytes())
    grid = {}
    for i, row in enumerate(rows):
        col = int(row['tile_col']) * 16 + int(row['chunk_col'])
        r = int(row['tile_row']) * 16 + int(row['chunk_row'])
        grid[col, r] = struct.unpack_from('<145f', raw, i * 580)

    def terrain(x, y):
        x, y = min(3733.32, max(533.35,x)), min(2666.65,max(-533.32,y))
        cf, rf = (17066.6666666667-y)/ (100/3), (17066.6666666667-x)/(100/3)
        c, r = math.floor(cf), math.floor(rf)
        u, v = 8*(cf-c), 8*(rf-r)
        ci, ri = math.floor(u), math.floor(v)
        u, v = u-ci, v-ri
        h = grid[c,r]; ix = ri*17+ci
        tl,tr,bl,br,mid = h[ix],h[ix+1],h[ix+17],h[ix+18],h[ix+9]
        if v<=u and v<=1-u: return tl*(1-u-v)+tr*(u-v)+mid*2*v
        if u<=v and u<=1-v: return tl*(1-v-u)+bl*(v-u)+mid*2*u
        if u>=v and u>=1-v: return tr*(u-v)+br*(u+v-1)+mid*2*(1-u)
        return bl*(v-u)+br*(v+u-1)+mid*2*(1-v)

    liquid = {}
    for r in csv.DictReader((root / inputs[2]).open(encoding='utf-8')):
        liquid[int(r['cell_col']),int(r['cell_row'])] = (int(r['liquid_type']),float(r['maximum_surface_z']))
    heights, levels, regions = [], [], []
    for row in range(GRID):
        x = 2250 + unfit(LOW + row*STEP)
        for col in range(GRID):
            y = 1000 + unfit(LOW + col*STEP)
            z = terrain(x,y)
            typ,level = liquid.get((math.floor((17066.6666666667-y)/(25/6)),math.floor((17066.6666666667-x)/(25/6))),(0,0.))
            heights.append(round(z*SCALE*100))
            levels.append(round(level*SCALE*100))
            regions.append((1 if typ == 2 else 2) if typ else 0)
    def array(name, typ, values):
        return f'inline constexpr std::array<{typ}, {len(values)}> {name}{{{{\n' + '\n'.join('  '+','.join(map(str,values[i:i+24]))+',' for i in range(0,len(values),24)) + '\n}};\n'
    stable_write(HERE/'survey_terrain.inc','// Generated numeric controls. See survey/receipt.json.\n' +
        array('survey_heights_cm','std::int16_t',heights) + array('survey_water_cm','std::int16_t',levels) +
        array('survey_regions','std::uint8_t',regions))

    models = {r['file_data_id']:r for r in read(inputs[4])['structures']}
    m2 = {r['file_data_id']:r for r in json.loads(gzip.decompress((root/inputs[5]).read_bytes()))}
    pp = list(csv.DictReader((root/inputs[3]).open(encoding='utf-8')))
    structures = []
    for p in pp:
        if p['kind'] != 'wmo': continue
        fid,pid=int(p['file_data_id']),int(p['placement_id'])
        m=models[fid]; x,y,z=(float(p[k]) for k in ('x_north','y_west','z_up'))
        bounds = m['bounds_local']
        center = [(bounds[i][0]+bounds[i][1])/2 for i in range(2)]
        recipe=wmo_family(m['title'])
        structures.append({'id':f'kilnwater:structure-{pid}', 'reference_ids':[f'structure.bg-{pid}',f'model.battleground-70783-{fid}'],
            'source_ids':['src.mirror-retail'], 'copyright_sensitive':True,'distribution_review_required':True,
            'placement_id':pid,'model_id':fid,'source_name':m['title'],'recipe':'kilnwater:'+recipe,
            'source_xyz':[x,y,z],'source_rotation_deg':float(p['rotation_adt_y_deg']),
            'source_tilt_deg':[float(p['rotation_adt_x_deg']),float(p['rotation_adt_z_deg'])],
            'source_bounds':bounds,'source_local_center_xy':center,'source_size':m['size_xyz_local'],
            'native_fermi':native(x,y,z),'selected_set':int(p['doodad_set'] or 0),
            'source_groups':[{k:g[k] for k in ('name','indoor','bounds_local')} for g in m['groups']],
            'source_portals':[a['points_local'] for a in m['portals']],
            'quality':'individual settlement recipe' if pid in MAJOR else 'procedural family; silhouette approximation',
            'source_access':'authored geometry; live traversal unverified',
            'runtime_consumers':['battlefield.cpp','landform.cpp','content/architecture.json'],
            'removal':'Remove this survey placement and its runtime row; remove unused family recipe after consumer audit.'})
    survey=HERE/'survey'; survey.mkdir(exist_ok=True)
    write_json(survey/'structures.json',structures)
    write_json(survey/'anchors.json',{'source_build':'8.1.5.29683','status':'BFA client safe locations; dated dock change independently supported',
        'anchors':[dict(r,native_fermi=native(*r['xyz'])) for r in read('data/anchors.json')['records']]})
    # Keep exact bounding-box measurements as authoring inputs, without any source vertices.
    prop_models=[]
    used=Counter()
    for p in pp:
        if p['kind']=='m2': used[int(p['file_data_id'])]+=1
    for fid in used:
        m=m2[fid]; name=Path(m['source_path']).stem
        prop_models.append({'model_id':fid,'source_name':name,'family':prop_family(name),
            'bounds':m.get('lod0_used_vertex_bounds_local',m['bind_pose_vertex_bounds_local']), 'count':used[fid]})
    write_json(survey/'prop-models.json',prop_models)
    byid={p['model_id']:p for p in prop_models}
    props=[]
    for p in pp:
        if p['kind']!='m2': continue
        m=byid[int(p['file_data_id'])]; family=m['family']
        if not family: continue
        x,y,z=(float(p[k]) for k in ('x_north','y_west','z_up'))
        props.append({'id':f"placement.{p['placement_id']}",'model_id':m['model_id'],'family':family,
            'xyz':[x,y,z],'scale':float(p['scale']),'rotation':float(p['rotation_adt_y_deg']),
            'ground_z':float(p['ground_z']) if p['ground_z'] else z})
    write_json(survey/'props.json',props)
    bystructure={s['placement_id']:s for s in structures}
    attached=[]
    emitter_exclusions=[]
    from author_pose import quaternion_matrix
    for a in read(inputs[6]):
        if a['parent_placement_id'] not in MAJOR: continue
        name=Path(a['source_path']).stem; family=prop_family(name)
        if not family:
            if 'housesmoke' in name.lower():emitter_exclusions.append({'id':a['id'],'reference_ids':[a['id'],'model.m2-'+str(a['file_data_id'])],
                'parent_placement_id':a['parent_placement_id'],'reason':'Original particle emitter has no static source geometry; do not substitute an unrelated native crate. A native smoke recipe would be separate work.'})
            continue
        if family=='candelabra' and quaternion_matrix(a['local_rotation_xyzw'])[2][2]<.2:family='candelabra_tipped'
        m=m2[a['file_data_id']]
        attached.append({k:a[k] for k in ('id','parent_placement_id','file_data_id','local_xyz','local_rotation_xyzw','local_scale')} |
                        {'family':family,'source_name':name,
                         'bounds':m.get('lod0_used_vertex_bounds_local',m['bind_pose_vertex_bounds_local'])})
    write_json(survey/'furnishings.json',attached)
    write_json(survey/'emitter-exclusions.json',emitter_exclusions)
    detail=read('data/detail-models.json')
    write_json(survey/'detail-controls.json',{'schema':1,'copyright_sensitive':True,'distribution_review_required':True,
        'source_reference':'data/detail-models.json','source_sha256':hashlib.sha256((root/'data/detail-models.json').read_bytes()).hexdigest(),
        'note':'Numeric envelope/panel references for editable roof/fixture recipes. No original source mesh vertices, textures or sound samples.',
        'records':[{'id':'detail-control.'+str(r['model_file_data_id']),'reference_ids':[r['id']],
            'model_id':r['model_file_data_id'],'source_ids':r['source_ids'],'roof_bounds_local_xyz':r['roof_bounds_local_xyz'],
            'window_material_panels':r['window_material_panels'],'outer_terrace_vertex_height_modes':r.get('outer_terrace_vertex_height_modes',[])} for r in detail['records']]})
    write_json(survey/'receipt.json',{'schema':1,'map':1280,'internal_name':'TrollRaid2','geometry_build':'12.1.5.70783',
        'rules_baseline':'post-June-2017 Brawl, queue789, 40v40, 150 kills, thirty minutes',
        'transform':{'origin_source_XY':[2250,1000],'metres_per_source_unit':SCALE,'curvature_m':256,
                     'native_axes':'Fermi X = fitted source west; Fermi Y = fitted source north; normal height = .55 Z',
                     'outer_fit':'linear to +/-350 native m, then 350+180*tanh((abs(linear)-350)/180), signed, on each horizontal axis',
                     'adaptations':['Source chart spacing is not native metric distance. Recipes use local physical tangent dimensions.',
                                    'Backdrop compresses outside the central 1272.7-source-unit square; settlements remain in the linear fit.',
                                    'Measured terrain is resampled to 2m native chart controls; native foundation/apron planes override small footprints.',
                                    'Source model visibility partitions/apertures are evidence, not proof of server movement.']},
        'height_controls':{'grid':GRID,'low':LOW,'step':STEP,'quantization_m':.01,'source_interpolation':'four original MCNK center triangles'},
        'counts':{'structures':len(structures),'terrain_placed_recreated_props':len(props),'major_active_furnishings':len(attached),
                  'all_source_M2':sum(used.values()),'omitted_nonstatic_or_helpers':sum(used.values())-len(props)},
        'input_sha256':{n:hashlib.sha256((root/n).read_bytes()).hexdigest() for n in inputs},
        'copyright_sensitive':True,'distribution_review_required':True,'runtime_requires_research_drive':False})
    print(json.dumps({'structures':len(structures),'props':len(props),'attached':len(attached),'families':sorted(set(s['recipe'] for s in structures))}))


if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('archive',type=Path);args=ap.parse_args();run(args.archive)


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
