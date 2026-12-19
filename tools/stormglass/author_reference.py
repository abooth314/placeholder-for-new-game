"""Compile numeric Eye survey controls and poses for editable native recipes.

Only terrain heights, anchors, scalar bounds and placement numbers are emitted.
No source model vertices, triangles, UVs, textures or audio are runtime inputs.
The research archive is read-only. Run explicitly; never during CMake/gameplay.
"""
from __future__ import annotations
import argparse
import csv
import gzip
import hashlib
import json
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MODE = ROOT / 'src/modes/stormglass'
PIN = '12.1.5.70783-map566'
SCALE = .65
ORIGIN = (2174.782227, 1569.054688, 1159.508506)
STEP = 25 / 6


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding='utf-8') != data:
        path.write_text(data, encoding='utf-8', newline='\n')


def native(x, y, z):
    return (-(y - ORIGIN[1]) * SCALE, (x - ORIGIN[0]) * SCALE, (z - ORIGIN[2]) * SCALE)


def family(fdid, name):
    if fdid==200621:return 'troll_urn'
    if fdid==200634:return 'tiki_mask'
    if 'bowl' in name:return 'bowl'
    if fdid in range(193227, 193235): return f'rock_{fdid - 193227 + 1}'
    if fdid in [193191,193192]: return f'floater_{fdid - 193190}'
    if fdid in range(193193,193198): return f'overhang_{fdid - 193192}'
    if fdid == 193198: return 'rock_spire'
    if fdid in range(192336,192341): return f'reaver_{fdid - 192334}'
    if fdid == 192328: return 'cannon_base'
    if 'cracksmoke' in name or 'blacksmith_smoke' in name: return 'rift_smoke'
    if 'lightning' in name: return 'rift_arc'
    if 'particles' in name: return 'rift_particles'
    if 'collisionwall' in name: return None
    for term, recipe in [('crate','crate'),('barrel','barrel'),('planter','planter'),('bench','bench'),
                         ('dirtmound','grave_mound'),('woodcross','grave_cross'),('tombstone','grave_stone'),
                         ('dr_tomb','grave_tomb'),('bottle','bottle'),('bookshelf','bookshelf'),('book','book'),
                         ('wagon','wrecked_wagon'),('ballista','wrecked_ballista'),('roadpillar','road_pillar'),
                         ('ancientwall','broken_wall'),('post_ruin','ruin_post'),('lantern','lantern'),
                         ('skull','skulls'),('bush','void_shrub'),('weathervane','weathervane'),('flagpole','flagpole'),
                         ('rune','rune_stone'),('sack','sacks')]:
        if term in name: return recipe
    if any(t in name for t in ['sword','spear','shield','axe','arrow','helm','staff']): return 'discarded_arms'
    return 'pottery'


class Survey:
    def __init__(self, folder):
        rows = list(csv.DictReader((folder/'chunks.csv').open(encoding='utf-8-sig')))
        payload = gzip.decompress((folder/'heights.f32.gz').read_bytes())
        self.grid = {(int(r['tile_col'])*16+int(r['chunk_col']), int(r['tile_row'])*16+int(r['chunk_row'])):
                     struct.unpack_from('<145f', payload, i*580) for i,r in enumerate(rows)}

    def at(self,x,y):
        cf,rf=(1600/3*32-y)/(100/3),(1600/3*32-x)/(100/3)
        c,r=math.floor(cf),math.floor(rf)
        h=self.grid[c,r]
        u,v=(cf-c)*8,(rf-r)*8;ci,ri=min(7,math.floor(u)),min(7,math.floor(v));u-=ci;v-=ri
        i=ri*17+ci;tl,tr,bl,br,mid=h[i],h[i+1],h[i+17],h[i+18],h[i+9]
        if v<=u and v<=1-u:return tl*(1-u-v)+tr*(u-v)+mid*2*v
        if u<=v and u<=1-v:return tl*(1-v-u)+bl*(v-u)+mid*2*u
        if u>=v and u>=1-v:return tr*(u-v)+br*(u+v-1)+mid*2*(1-u)
        return bl*(v-u)+br*(v+u-1)+mid*2*(1-v)


def placement_tilt(row):
    # Non-colliding floating scenery and lightning preserve source tilt. Five-degree
    # bins bound recipe count and leave at most 2.5 degrees per source angle.
    if (int(row['file_data_id']) not in range(193191,193198) and int(row['file_data_id']) not in range(193214,193220)) or row['placement_id'] in {'995848','995856'}:
        return (0,0)
    return tuple(round(float(row[k])/5)*5 for k in ['rotation_adt_x_deg','rotation_adt_z_deg'])


def placement_family(row):
    recipe=family(int(row['file_data_id']),row['source_path'].rsplit('/',1)[-1].lower())
    if recipe=='overhang_1' and row['placement_id'] in {'995848','995856'}:
        return 'overhang_launch'
    tilt=placement_tilt(row)
    if tilt!=(0,0):
        token=lambda v:('m' if v<0 else 'p')+str(abs(v))
        return recipe+'_tilt_'+token(tilt[0])+'_'+token(tilt[1])
    return recipe


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive',type=Path,required=True)
    args=parser.parse_args();archive=args.archive;folder=archive/'evidence/client'/PIN
    survey=Survey(folder)
    # Exact source cell fans in the useful map rectangle. Outside/low skirts
    # are clipped by the explicit rim policy; all samples above it are retained.
    x0,y0=1600.,1950.;cols,rows=192,276
    h=lambda x,y: max(-16000,min(32760,round(native(x,y,survey.at(x,y))[2]*100)))
    outer=[h(x0+r*STEP,y0-c*STEP) for r in range(rows+1) for c in range(cols+1)]
    inner=[h(x0+(r+.5)*STEP,y0-(c+.5)*STEP) for r in range(rows) for c in range(cols)]
    e0,n0,_=native(x0,y0,ORIGIN[2])
    lines=['// Numeric survey controls. Generated by tools/stormglass/author_reference.py.\n',
           '// Source 12.1.5.70783 normal 566; heights quantized to .01 native m.\n',
           f'constexpr int survey_cols = {cols}, survey_rows = {rows};\n',
           f'constexpr double survey_east = {e0:.9f}, survey_north = {n0:.9f}, survey_step = {STEP*SCALE:.12f};\n']
    for name,values in [('survey_outer',outer),('survey_inner',inner)]:
        lines.append(f'constexpr std::int16_t {name}[] = {{\n')
        for i in range(0,len(values),24):lines.append('    '+','.join(map(str,values[i:i+24]))+',\n')
        lines.append('};\n')
    write(MODE/'terrain_survey.inc',''.join(lines))

    models={}
    for line in (archive/'data/records.jsonl').open(encoding='utf-8-sig'):
        r=json.loads(line)
        if r.get('kind')=='m2-model' and r.get('build')=='12.1.5.70783': models[r['file_data_id']]=r
    placements=list(csv.DictReader((folder/'placements.csv').open(encoding='utf-8-sig')))
    multipliers={}
    for r in placements:
        if r['kind']!='m2':continue
        recipe=placement_family(r)
        if recipe:multipliers[recipe]=max(multipliers.get(recipe,1.),float(r['scale'])/4.)
    profile_source={};effect_source={'rift_arc':(193214,(0,0))};multipliers.setdefault('rift_arc',1.)
    compiled=[];excluded=[];ledger=[]
    for r in placements:
        if r['kind']!='m2':continue
        fdid=int(r['file_data_id']);name=r['source_path'].rsplit('/',1)[-1].lower();recipe=placement_family(r)
        record=dict(id='placement.'+r['placement_id'],reference_ids=[f'placement.{PIN}-{r["placement_id"]}',f'm2-model.12.1.5.70783-{fdid}'],
                    source_xyz=[float(r[k]) for k in ['x_north','y_west','z_up']],source_scale=float(r['scale']),
                    source_adt_angles=[float(r[k]) for k in ['rotation_adt_x_deg','rotation_adt_y_deg','rotation_adt_z_deg']],
                    visual='stormglass:'+recipe if recipe else None)
        record['native_origin']=list(native(*record['source_xyz']))
        if recipe is None:
            record['reason']='Normal-map collision helper kept as evidence; native solids own collision.';excluded.append(record);continue
        model=models.get(fdid);bounds=model.get('bounds_local') if model else None
        if recipe.startswith('rift_'):effect_source.setdefault(recipe,(fdid,placement_tilt(r)))
        if bounds and not recipe.startswith('rift_'):
            profile_source.setdefault(recipe,(fdid,bounds,placement_tilt(r)))
        visual_xyz=record['source_xyz'][:]
        if bounds and not recipe.startswith('rift_'):
            # Translate the scalar envelope center through the full source
            # pose, then give the procedural recipe a centered local frame.
            xx,yy,zz=[(a+b)*.5*record['source_scale'] for a,b in bounds]
            ax,ay,az=[math.radians(v) for v in record['source_adt_angles']]
            yy,zz=math.cos(az)*yy-math.sin(az)*zz,math.sin(az)*yy+math.cos(az)*zz
            xx,zz=math.cos(ax)*xx+math.sin(ax)*zz,-math.sin(ax)*xx+math.cos(ax)*zz
            xx,yy=math.cos(ay)*xx-math.sin(ay)*yy,math.sin(ay)*xx+math.cos(ay)*yy
            visual_xyz=[visual_xyz[0]-xx,visual_xyz[1]-yy,visual_xyz[2]+zz]
        record['native_visual_origin']=list(native(*visual_xyz))
        record['native_tilt_degrees']=list(placement_tilt(r))
        record['native_recipe_multiplier']=multipliers[recipe]
        e,n,height=record['native_visual_origin'];angle=-math.radians(float(r['rotation_adt_y_deg']))
        # Store the source bearing; C++ derives a local native tangent heading.
        compiled.append(f'    {{{int(r["placement_id"])}U, "{recipe}", {e:.7f}, {n:.7f}, {height:.7f}, {angle:.9f}, {float(r["scale"])/multipliers[recipe]:.9f}}},\n')
        record['native_source_bearing']=angle;ledger.append(record)
    write(MODE/'reference_placements.inc','// Source numeric origins/scales; procedural recipe replacements.\n'+''.join(compiled))
    profile_lines=[]
    for recipe,(fdid,bounds,tilt) in sorted(profile_source.items()):
        # Identity recipes inherit a representative scalar envelope. Individual
        # rock and wreck families use their own model's bounds, never faces.
        center=[(a+b)*.5 for a,b in bounds];size=[b-a for a,b in bounds]
        factor=multipliers[recipe]
        sx,sy,sz=size[1]*SCALE*factor,size[2]*SCALE*factor,size[0]*SCALE*factor
        profile_lines.append(f'    {{"{recipe}", {fdid}U, {{0,0,0}}, {{{sx:.6f}f,{sy:.6f}f,{sz:.6f}f}}, {factor:.9f}, {math.radians(tilt[0]):.9f}, {math.radians(tilt[1]):.9f}}},\n')
    for recipe,(fdid,tilt) in sorted(effect_source.items()):
        profile_lines.append(f'    {{"{recipe}", {fdid}U, {{0,0,0}}, {{1,1,1}}, {multipliers[recipe]:.9f}, {math.radians(tilt[0]):.9f}, {math.radians(tilt[1]):.9f}}},\n')
    write(MODE/'prop_profiles.inc','// Measured scalar bounds only. No original mesh data.\n'+''.join(profile_lines))

    anchors=json.loads((archive/'data/anchors.json').read_text(encoding='utf-8-sig'))['records']
    selected=[]
    for a in anchors:
        if a.get('map_id')==566 and a.get('id') in ['safe.1103','safe.1104','safe.1105','safe.1106','safe.1107','safe.1108',
             'anchor.flag-netherstorm','anchor.flag-fel-reaver','anchor.flag-blood-elf','anchor.flag-draenei-ruins','anchor.flag-mage-tower']:
            selected.append(dict(id=a['id'],source_xyz=a['xyz'],native=list(native(*a['xyz'])),
                                 native_terrain=native(*a['xyz'][:2],survey.at(*a['xyz'][:2]))[2],source_ids=a.get('source_ids',[])))
    structures=json.loads((archive/'data/structures.json').read_text(encoding='utf-8-sig'))['records']
    structures=[r for r in structures if r.get('map_id')==566 and r.get('build')=='12.1.5.70783' and r['kind']=='structure']
    wmoposes=[r for r in placements if r['kind']=='wmo']
    routes=json.loads((archive/'data/routes.json').read_text(encoding='utf-8-sig'))['records']
    routes=[r for r in routes if r.get('map_id')==566 and r.get('build')=='12.1.5.70783']
    route_lines=[]
    for r in routes:
        label=r['id'].split('map566-')[1].replace('-','_');points=[]
        for x,y in r['research_polyline_xy']:
            e,n,ht=native(x,y,survey.at(x,y));points.append(f'Site{{{e:.7f},{n:.7f},{ht:.7f}}}')
        route_lines.append(f'constexpr std::array {label}{{'+','.join(points)+'};\n')
    write(MODE/'route_survey.inc','// Archive inspection transects; native navigation validates actual travel.\n'+''.join(route_lines))
    roads=json.loads((archive/'data/fidelity-roads.json').read_text(encoding='utf-8'))['records']
    road_lines=['// Editable painted-road centerlines; source edition and uncertainty in reference_layout.json.\n']
    road_names=[]
    for i,r in enumerate(roads):
        name=f'painted_road_{i}'
        points=[native(x,y,survey.at(x,y)) for x,y in r['source_xy']]
        road_lines.append(f'constexpr std::array {name}{{'+','.join(f'Site{{{e:.7f},{n:.7f},{h:.7f}}}' for e,n,h in points)+'};\n')
        road_names.append((name,r['native_half_width_m']))
    road_lines.append('struct PaintedRoad { std::span<const Site> points; double half_width; };\n')
    road_lines.append('const std::array painted_roads{'+','.join(f'PaintedRoad{{{name},{width:.3f}}}' for name,width in road_names)+'};\n')
    write(MODE/'road_survey.inc',''.join(road_lines))
    standards=json.loads((archive/'data/fidelity-standards.json').read_text(encoding='utf-8'))['records']
    standard_lines=['// Community-reported 2023 standard locations; source qualification retained in reference_layout.json.\n',
                    'struct StandardPlan { Site site; double bearing; unsigned source_guid; };\n',
                    'constexpr std::array<std::array<StandardPlan,3>,4> standard_plans{{\n']
    for key in ['mage-tower','draenei-ruins','fel-reaver','blood-elf']:
        standard_lines.append('    {{')
        for r in sorted((r for r in standards if r['site_key']==key),key=lambda r:r['id']):
            e,n,h=native(*r['source_xyh']);guid=r['id'].split('.')[-1]
            standard_lines.append(f'StandardPlan{{Site{{{e:.7f},{n:.7f},{h:.7f}}},{-r["orientation"]:.9f},{guid}U}},')
        standard_lines.append('}},\n')
    standard_lines.append('}};\n')
    write(MODE/'ownership_survey.inc',''.join(standard_lines))
    report=dict(schema=1,source_pin=PIN,copyright_sensitive=True,distribution_review_required=True,
                transform=dict(source_axes='X north, Y west, Z up',origin_source=list(ORIGIN),metres_per_source_unit=SCALE,
                               equations=['east=-(Y-1569.054688)*0.65','north=(X-2174.782227)*0.65','height=(Z-1159.508506)*0.65'],
                               native_geometry='Fermi chart on H3, L=256 m; ds_ground^2=de^2+cosh(e/256)^2 dn^2',
                               qualification='Uniform chart and normal-height fit; native tangent recipes are physically isotropic. Chart lengths are not native route distances.'),
                terrain=dict(cols=cols,rows=rows,step_source=STEP,step_native=STEP*SCALE,outer_samples=len(outer),inner_samples=len(inner),
                             quantization_m=.01,maximum_above_rim_quantization_error_m=.005,
                             rim_source_z=1120.,rim_qualification='Authored presentation cut of low terrain skirts; no measured server boundary.',
                             source_sha256={name:hashlib.sha256((folder/name).read_bytes()).hexdigest() for name in ['chunks.csv','heights.f32.gz','placements.csv','wmo.json']}),
                anchors=selected,structures=[dict(id=r['id'],source_bounds=r['ordinary_material_bounds_xyz'],source_dimensions=r['ordinary_material_size_xyz'],
                                                 native_dimensions=[v*SCALE for v in r['ordinary_material_size_xyz']]) for r in structures],
                wmo_poses=wmoposes,route_ids=[r['id'] for r in routes],profiles=[dict(id=k,source_fdid=v[0],source_bounds=v[1]) for k,v in sorted(profile_source.items())],
                painted_roads=roads,
                ownership_standards=standards,
                entrance_orientation=[{k:r[k] for k in ['id','file_data_id','source_ids','inferred_entrance_outward_local_axis',
                    'reference_outward_bearing_degrees','native_recipe_forward_offset_degrees','correct_native_chart_bearing_degrees',
                    'prior_native_chart_bearing_degrees','correction_degrees']} for r in
                    json.loads((archive/'data/fidelity-apertures.json').read_text(encoding='utf-8'))['records']],
                placements=ledger,excluded_placements=excluded,
                adaptation_notes=['M2 recipes use scalar envelopes and original yaw. Non-colliding floating rocks and lightning preserve source pitch/roll in five-degree recipe bins (at most 2.5 degrees per angle); other scenery tilt and irregular topology remain approximate.',
                                  'Floating-particle FDID193185 and the six lightning-card models FDID193214 through193219 have distinct bounded procedural effect roles. All23 lightning placements retain binned pitch/roll. Original model-specific animation, emission and alpha timing remain unverified.',
                                  'Generic small props share family recipes; source-specific envelopes are exact only for the individually mapped rock and wreck families.',
                                  'Placements 995848 and 995856 retain the overhang_launch authoring records. The separate visual proxies are suppressed by Battlefield because supported spawn rocks replace their caps and bodies.',
                                  'Original WMO/M2 vertices, texture payloads, animation and recordings are not packaged.'])
    write(MODE/'reference_layout.json',json.dumps(report,indent=2)+'\n')
    print(f'Wrote {len(outer)+len(inner)} numeric height controls, {len(ledger)} visible/effect poses, {len(excluded)} qualified helpers and {len(profile_source)} procedural envelope families.')
    print(f'Retained {len(selected)} separate objective/graveyard anchors and {len(wmoposes)} WMO poses in reference_layout.json.')


if __name__=='__main__':main()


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
