"""Fit additional procedural blue Quarry stones to retained placement controls."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MODE = ROOT / 'src/modes/saltwake'
IDS = (307230, 307232, 307233, 307234, 307262)
TABLE = 'saltwake/quarry-scatter/placements'
UNIT = .18


def write_json(path: Path, data: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')


def visual(model: dict) -> dict:
    xb, yb, zb = model['static_vertex_bounds_local']
    x0, x1 = -yb[1] * UNIT, -yb[0] * UNIT
    z0, z1 = xb[0] * UNIT, xb[1] * UNIT
    y0, y1 = zb[0] * UNIT, zb[1] * UNIT
    center = [(x0+x1)*.5, (y0+y1)*.5, (z0+z1)*.5]
    radius = [(x1-x0)*.5, (y1-y0)*.5, (z1-z0)*.5]
    # The original source geometry and material remain in the archive. These
    # independently authored facets use only its bounding envelope.
    parts = [{'primitive': 'ellipsoid', 'center': center, 'size': radius,
              'color': [.045, .16, .38], 'sides': 7, 'latitude_bands': 4,
              'finish': 'mineral', 'solid': False}]
    for side in (-1., 1.):
        a = [center[0] + side*radius[0]*.68, center[1] + radius[1]*.12, center[2]-radius[2]*.42]
        b = [center[0] + side*radius[0]*.19, center[1] + radius[1]*.82, center[2]-radius[2]*.08]
        c = [center[0] + side*radius[0]*.06, center[1] + radius[1]*.18, center[2]+radius[2]*.66]
        parts.append({'primitive': 'triangle', 'center': a, 'end': b, 'tip': c,
                      'color': [.08, .30, .64], 'finish': 'mineral', 'solid': False})
    return {'id': f'saltwake:quarry_source_rock_{model["file_data_id"]}', 'parts': parts}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Isle of Conquest'))
    args = parser.parse_args()
    client = args.archive / 'evidence/client/build-12.1.5.70783'
    positions, model_file = client / 'placements.csv', client / 'scenery-models.json'
    models = {r['file_data_id']: r for r in json.loads(model_file.read_text(encoding='utf-8'))['records']}
    selected = json.loads((MODE / 'scenery-survey.json').read_text(encoding='utf-8'))['records']
    selected_ids = {p['id'].rsplit('.', 1)[-1] for p in selected}
    occupied = [(p['north'], p['west']) for p in selected if p['family'] == 'rock']
    # Previously restored individual stones must not be duplicated.
    occupied += [(337.94206, -1138.85872), (307.48112, -1193.53841)]
    rows = []
    with positions.open(encoding='utf-8', newline='') as stream:
        for p in csv.DictReader(stream):
            if p['kind'] != 'm2' or int(p['file_data_id']) not in IDS or p['placement_id'] in selected_ids:
                continue
            if abs(float(p['rotation_adt_x_deg'])) > 5 or abs(float(p['rotation_adt_z_deg'])) > 5:
                continue
            if not p['ground_z'] or abs(float(p['ground_z']) - float(p['z_up'])) > 3:
                continue
            n, w, s = float(p['x_north']), float(p['y_west']), float(p['scale'])
            height = models[int(p['file_data_id'])]['static_vertex_size_xyz_local'][2] * s * .22
            if not .12 <= height <= 2.8 or any((n-a)**2 + (w-b)**2 < 25. for a,b in occupied):
                continue
            occupied.append((n,w))
            rows.append({'id':'placement.retail.'+p['placement_id'], 'asset':'quarry_source_rock_'+p['file_data_id'],
                         'north':n, 'west':w, 'up':float(p['z_up']), 'yaw_deg':float(p['rotation_adt_y_deg']),
                         'pitch_deg':float(p['rotation_adt_x_deg']), 'roll_deg':float(p['rotation_adt_z_deg']),
                         'source_scale':s, 'native_scale':s*.22/UNIT, 'file_data_id':int(p['file_data_id'])})
    assert len(rows) == 39 and len({r['id'] for r in rows}) == len(rows)
    write_json(MODE/'quarry-scatter-survey.json', {'schema':1,'source_id':'src.client-retail-70783',
        'copyright_sensitive':True,'distribution_review_required':True,
        'selection':'Additional previously omitted source blue-rock anchors, 5 source units from selected rocks; '
                    'source height near ground, pitch/roll <=5 degrees, height .12–2.8 native m.',
        'source_texture_reference':'evidence/textures/thumbnails/308260.png',
        'input_sha256':{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in (positions,model_file)},
        'models':[{'file_data_id':mid,'bounds_source':models[mid]['static_vertex_bounds_local']} for mid in IDS],
        'records':rows})
    write_json(MODE/'content/quarry-scatter.json', {'schema':1,'visuals':[visual(models[mid]) for mid in IDS]})
    values = [[r['id'],r['asset'],r['north'],r['west'],r['up'],r['yaw_deg'],r['native_scale']] for r in rows]
    payload=json.dumps(values,separators=(',',':'),ensure_ascii=True,allow_nan=False).encode()
    key=TABLE.encode()
    data=b'CWL1'+struct.pack('<I',1)+struct.pack('<H',len(key))+key
    data+=struct.pack('<BBII',0,0,len(values),len(payload))+payload
    (MODE/'content/landscape/quarry-scatter.lnd').write_bytes(data)
    write_json(MODE/'content/landscape/quarry-scatter.json',{'schema':1,'attachment_bytes':len(data),
        'tables':[{'id':TABLE,'rows':len(rows),'scalar':0,'payload_sha256':hashlib.sha256(payload).hexdigest()}]})
    (MODE/'quarry-scatter.hpp').write_text(
        '// Source placement controls, independently authored blue rock recipes.\n#pragma once\n'
        '#include "world/landscape_data.hpp"\nnamespace curved::saltwake::quarry {\n'
        'struct Scatter { const char *id,*asset; double north,west,up,yaw,scale; };\n'
        f'inline const LandscapeTable<Scatter,{len(rows)}> rocks{{"{TABLE}"}};\n'
        '}\n',encoding='utf-8')
    print(json.dumps({'quarry_rocks':len(rows),'procedural_models':len(IDS),'table':TABLE}))


if __name__ == '__main__':
    main()
