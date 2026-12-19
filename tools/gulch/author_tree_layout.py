"""Fit recorded Retail tree/stump origins to Gulch's existing flag-aligned chart.

Only placement numbers and source metadata are read. No client mesh, texture or
model is an authoring/runtime input. Shape heights below are footage estimates;
the source's individual scale values are retained.
"""
from __future__ import annotations
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
from source_frame import to_chart, heading, parameters

ROOT = Path(__file__).resolve().parents[2]
# Prototype recipe, estimated unscaled source height in yards.
PROFILES = {
    '8ash_tree_a01.m2': ('ancient_tree', 16.),
    '8ash_tree_a02.m2': ('ancient_tree', 18.),
    '8ash_gianttree_c01.m2': ('ancient_tree', 31.),
    '8ash_tree_b01.m2': ('violet_tree', 13.),
    '8ash_tree_b02.m2': ('violet_tree', 10.),
    '8ash_tree_b03.m2': ('violet_tree', 16.),
    'kalidartree01.m2': ('ancient_tree', 18.),
    'kalidartree04.m2': ('ancient_tree', 23.),
    '8bar_tree_a01.m2': ('gold_acacia', 12.),
    '8bar_tree_a02.m2': ('gold_acacia', 14.),
    '8bar_tree_b01.m2': ('snag', 11.),
    'barrenstree01.m2': ('gold_acacia', 13.),
    '8ne_pvp_warsongbg_treetrunk01.wmo': ('hollow_trunk', 42.55),
    '8ash_stump_a01.m2': ('stump_0', 2.8),
    '8ash_stump_b01.m2': ('stump_1', 3.8),
    '8ash_stump_b02.m2': ('stump_1', 3.8),
    '8ash_stump_c01.m2': ('stump_0', 2.4),
    'stonetreestump04.m2': ('stump_1', 3.6),
}


def bounds(recipe):
    lo = float('inf'); hi = -float('inf'); radius = .1
    for p in recipe['parts']:
        x,y,z=p['center']; size=p['size']; kind=p['primitive']
        low=high=y
        if kind in ['ellipsoid','canopy']:
            low-=size[1]; high+=size[1]
        elif kind=='box': low-=size[1]/2; high+=size[1]/2
        elif kind in ['cone','roof','flame','beacon']: high+=size[1]
        elif kind=='beam':
            low=min(y,p['end'][1])-size[0];high=max(y,p['end'][1])+size[0]
        elif kind in ['leaf','triangle']:
            low=min([y]+[p[k][1] for k in ['end','tip'] if k in p]);high=max([y]+[p[k][1] for k in ['end','tip'] if k in p])
        lo=min(lo,low);hi=max(hi,high)
        if p.get('solid'):
            width=max(size[0],size[2])*.5 if kind=='box' else max(size[0],size[2])
            radius=max(radius,math.hypot(x,z)+width)
    return hi-lo,radius


def write_if_changed(path, text):
    if not path.exists() or path.read_text(encoding='utf-8')!=text:
        path.parent.mkdir(parents=True,exist_ok=True);path.write_text(text,encoding='utf-8')


def normalize_stump_recipes():
    # Use a 4 m authoring height so the largest source instances fit the native
    # placement scale <= 4 contract. Derived instance scales compensate exactly;
    # this changes no intended world-space silhouette or physical dimensions.
    path=ROOT/'assets/gulch/scenery.json'
    original=path.read_text(encoding='utf-8');decoder=json.JSONDecoder()
    at=original.index('[',original.index('"visuals"'))+1;edits=[]
    while True:
        while original[at].isspace() or original[at]==',':at+=1
        if original[at]==']':break
        recipe,end=decoder.raw_decode(original,at)
        if recipe['id'] in ['gulch:stump_0','gulch:stump_1']:
            height,_=bounds(recipe)
            if abs(height-4.)>1e-6:
                for part in recipe['parts']:
                    for field in ['center','end','tip','size']:
                        if field in part:
                            part[field]=[round(v*4./height,9) for v in part[field]]
                indent=original[original.rfind('\n',0,at)+1:at]
                text=json.dumps(recipe,indent=2).replace('\n','\n'+indent)
                edits.append((at,end,text))
        at=end
    updated=original
    for begin,end,text in reversed(edits):updated=updated[:begin]+text+updated[end:]
    assert path.read_text(encoding='utf-8')==original,'Recipe changed during normalization'
    write_if_changed(path,updated)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference-root',required=True,type=Path)
    args=parser.parse_args(); archive=args.reference_root
    csv_path=archive/'evidence/client/retail-70783-placements.csv'
    source_bytes=csv_path.read_bytes()
    media=json.loads((archive/'data/media.json').read_text(encoding='utf-8-sig'))['records']
    evidence=next(r for r in media if r['path']=='evidence/client/retail-70783-placements.csv')
    digest=hashlib.sha256(source_bytes).hexdigest()
    assert digest==evidence['sha256'],'Pinned placement checksum differs'
    normalize_stump_recipes()
    recipes={}
    for file in ['scenery.json','remaster.json','trees.json','landmarks.json']:
        recipes.update((r['id'].split(':')[1],r) for r in json.loads((ROOT/'assets/gulch'/file).read_text())['visuals'])
    dimensions={name:bounds(recipes[name]) for name,_ in PROFILES.values()}
    rows=[];outside=[]
    with csv_path.open(newline='',encoding='utf-8-sig') as handle:
        for source in csv.DictReader(handle):
            filename=source['source_path'].lower().rsplit('/',1)[-1]
            if filename not in PROFILES:continue
            visual,height_yards=PROFILES[filename]
            west,north=to_chart(float(source['x_north']),float(source['y_west']))
            source_scale=float(source['scale']);height,radius=dimensions[visual]
            scale=height_yards*.9144*source_scale/height
            yaw=heading(float(source['rotation_adt_y_deg']),west)
            hollow=visual=='hollow_trunk'
            ground_delta=(float(source['z_up'])-float(source['ground_z']))*.9144 if hollow else 0.
            record=dict(placement_id=int(source['placement_id']),file_data_id=int(source['file_data_id']),
                        source_path=source['source_path'],source_xyz=[float(source[k]) for k in ['x_north','y_west','z_up']],
                        source_scale=source_scale,visual='gulch:'+visual,west=round(west,6),north=round(north,6),
                        yaw=round(yaw,8),scale=round(scale,7),trunk_radius_m=round(radius*scale,6),
                        estimated_height_m=round(height_yards*.9144*source_scale,4),stump='stump' in filename,
                        hollow=hollow,source_ground_delta_m=round(ground_delta,6))
            if abs(west)>228. or abs(north)>354.:
                record['reason']='Outside the retained prototype terrain rectangle';outside.append(record)
            else: rows.append(record)
    rows.sort(key=lambda r:r['placement_id']);outside.sort(key=lambda r:r['placement_id'])
    lines=['// Generated numeric placement fit; tools/gulch/author_tree_layout.py.\n',
           '// Retail 12.1.5.70783 source origins/scales; procedural shape estimates.\n']
    for r in rows:
        lines.append(f'    {{{r["placement_id"]}U, "{r["visual"].split(":")[1]}", {r["west"]:.6f}, {r["north"]:.6f}, '
                     f'{r["yaw"]:.8f}, {r["scale"]:.7f}, {r["trunk_radius_m"]:.6f}, {str(r["stump"]).lower()}, '
                     f'{r["source_ground_delta_m"]:.6f}}},\n')
    write_if_changed(ROOT/'src/modes/gulch/tree_placements.inc',''.join(lines))
    report=dict(schema=1,source_evidence_id=evidence['id'],source_sha256=digest,source_build='12.1.5.70783',
                reference_product='World of Warcraft / Warsong Gulch (Blizzard Entertainment)',copyright_sensitive=True,
                transform=parameters(),
                qualification='Numbers fit the existing native flag-aligned chart. Family heights and shapes are footage estimates; original Retail M2 faces are unavailable. Runtime native terrain owns footing, and route/structure clearance can omit a placement without moving its source origin.',
                profiles={k:dict(visual='gulch:'+v,estimated_unscaled_height_yards=h) for k,(v,h) in PROFILES.items()},
                records=rows,outside_prototype=outside)
    write_if_changed(ROOT/'docs/warsong-gulch/tree-layout.json',json.dumps(report,indent=2)+'\n')
    print(f'Authored {len(rows)} numeric tree/stump origins; {len(outside)} outside the prototype rectangle.')


if __name__=='__main__': main()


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
