"""Recover selected source tree positions omitted by coarse scenery sampling."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MODE = ROOT / 'src/modes/saltwake'
TABLE = 'saltwake/extra-trees/scenery'
FAMILIES = {194417:'tree', 193479:'pine'}


def write_json(path: Path, data: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')


def main() -> None:
    parser=argparse.ArgumentParser()
    parser.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'))
    args=parser.parse_args()
    client=args.archive/'evidence/client/build-12.1.5.70783'
    positions,model_file=client/'placements.csv',client/'scenery-models.json'
    models={r['file_data_id']:r for r in json.loads(model_file.read_text(encoding='utf-8'))['records']}
    original=json.loads((MODE/'scenery-survey.json').read_text(encoding='utf-8'))['records']
    original_ids={p['id'].rsplit('.',1)[-1] for p in original}
    occupied=[(p['north'],p['west']) for p in original if p['family'] in ('tree','pine')]
    rows=[]
    with positions.open(encoding='utf-8',newline='') as stream:
        for p in csv.DictReader(stream):
            fid=int(p['file_data_id'])
            if p['kind']!='m2' or fid not in FAMILIES or p['placement_id'] in original_ids:continue
            north,west=float(p['x_north']),float(p['y_west'])
            if not (150<north<1550 and -1370<west<-160):continue
            if not p['ground_z'] or abs(float(p['z_up'])-float(p['ground_z']))>3:continue
            if abs(float(p['rotation_adt_x_deg']))>5 or abs(float(p['rotation_adt_z_deg']))>5:continue
            if any((north-a)**2+(west-b)**2<81. for a,b in occupied):continue
            occupied.append((north,west))
            source_scale=float(p['scale'])
            target_height=models[fid]['static_vertex_size_xyz_local'][2]*source_scale*.22
            native_scale=max(.08,min(4.,target_height/7.4))
            rows.append({'id':'placement.retail.'+p['placement_id'],'family':FAMILIES[fid],
                         'north':north,'west':west,'up':float(p['z_up']),'yaw_deg':float(p['rotation_adt_y_deg']),
                         'pitch_deg':float(p['rotation_adt_x_deg']),'roll_deg':float(p['rotation_adt_z_deg']),
                         'native_scale':native_scale,'source_scale':source_scale,'file_data_id':fid})
    assert len(rows)==33 and len({r['id'] for r in rows})==len(rows)
    write_json(MODE/'extra-trees-survey.json',{'schema':1,'source_id':'src.client-retail-70783',
        'copyright_sensitive':True,'distribution_review_required':True,
        'selection':'Previously omitted mainland tree positions, >=9 source units from retained trees; '
                    'source origin near ground and pitch/roll <=5 degrees. Runtime clearances still apply.',
        'input_sha256':{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in (positions,model_file)},
        'records':rows})
    values=[[r['id'],r['family'],r['north'],r['west'],r['up'],r['yaw_deg'],r['native_scale']] for r in rows]
    payload=json.dumps(values,separators=(',',':'),ensure_ascii=True,allow_nan=False).encode()
    key=TABLE.encode();data=b'CWL1'+struct.pack('<I',1)+struct.pack('<H',len(key))+key
    data+=struct.pack('<BBII',0,0,len(values),len(payload))+payload
    (MODE/'content/landscape/extra-trees.lnd').write_bytes(data)
    write_json(MODE/'content/landscape/extra-trees.json',{'schema':1,'attachment_bytes':len(data),
        'tables':[{'id':TABLE,'rows':len(rows),'scalar':0,'payload_sha256':hashlib.sha256(payload).hexdigest()}]})
    (MODE/'extra-trees.hpp').write_text(
        '// Additional source positions; procedural tree families remain project authored.\n#pragma once\n'
        '#include "modes/saltwake/scenery-survey.hpp"\nnamespace curved::saltwake::survey {\n'
        f'inline const LandscapeTable<Scenery,{len(rows)}> extra_trees{{"{TABLE}"}};\n'+'}\n',encoding='utf-8')
    print(json.dumps({'extra_tree_controls':len(rows),'table':TABLE}))


if __name__=='__main__':main()
