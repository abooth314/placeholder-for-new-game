"""Author procedural offshore icebergs at retained source placement controls.

Only numeric placement transforms and model envelopes are read from the optional
reference archive. Faces below are generated independently, not copied from a
source mesh, and the build/runtime never reads the archive.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MODE = ROOT / 'src/modes/saltwake'
MODEL_IDS = tuple(range(194597, 194603))
UNIT = .18  # Per-recipe normalization; the placement restores the .22 scale.
TABLE = 'saltwake/coast-icebergs/placements'


def write_json(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')


def iceberg(model: dict) -> dict:
    model_id = model['file_data_id']
    xb, yb, zb = model['static_vertex_bounds_local']
    x0, x1 = -yb[1] * UNIT, -yb[0] * UNIT
    z0, z1 = xb[0] * UNIT, xb[1] * UNIT
    bottom, top = zb[0] * UNIT, zb[1] * UNIT
    cx, cz = (x0 + x1) * .5, (z0 + z1) * .5
    rx, rz = (x1 - x0) * .5, (z1 - z0) * .5
    count = 9
    rim, shoulder = [], []
    for i in range(count):
        angle = 2 * math.pi * i / count
        asym = 1. + .11 * math.sin(i * 2.37 + model_id * .003)
        xx, zz = math.cos(angle), math.sin(angle)
        rim.append([cx + rx * xx * asym, 0., cz + rz * zz * asym])
        shoulder.append([cx + rx * (.58 * xx + .10), top * (.48 + .08 * math.sin(angle * 2 + model_id)),
                         cz + rz * (.57 * zz - .08)])
    peak = [cx + rx * .16, top, cz - rz * .12]
    keel = [cx - rx * .07, bottom, cz + rz * .06]
    parts = []

    def face(a: list[float], b: list[float], c: list[float], color: list[float]) -> None:
        points = [[round(v, 5) for v in p] for p in (a, b, c)]
        assert all(-48 <= v <= 48 for p in points for v in p)
        parts.append({'primitive': 'triangle', 'center': points[0], 'end': points[1], 'tip': points[2],
                      'color': color, 'finish': 'mineral', 'solid': False})

    for i in range(count):
        j = (i + 1) % count
        shade = .035 * math.sin(i * 1.73 + model_id * .01)
        side = [round(.65 + shade, 3), round(.79 + shade, 3), round(.84 + shade, 3)]
        ridge = [round(.80 + shade, 3), round(.88 + shade, 3), round(.90 + shade, 3)]
        face(keel, rim[j], rim[i], [.42, .63, .70])
        face(rim[i], rim[j], shoulder[j], side)
        face(rim[i], shoulder[j], shoulder[i], side)
        face(shoulder[i], shoulder[j], peak, ridge)
    return {'id': f'saltwake:coast_iceberg_{model_id}', 'parts': parts}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Isle of Conquest'))
    args = parser.parse_args()
    client = args.archive / 'evidence/client/build-12.1.5.70783'
    placement_file, model_file = client / 'placements.csv', client / 'scenery-models.json'
    models = {r['file_data_id']: r for r in json.loads(model_file.read_text(encoding='utf-8'))['records']}
    assert all(mid in models for mid in MODEL_IDS)
    rows = []
    with placement_file.open(encoding='utf-8', newline='') as source:
        for p in csv.DictReader(source):
            if p['kind'] != 'm2' or int(p['file_data_id']) not in MODEL_IDS:
                continue
            # All 39 retained placements have zero pitch/roll; no source tilt
            # is silently discarded by the yaw-only native instance.
            assert abs(float(p['rotation_adt_x_deg'])) < 1e-8 and abs(float(p['rotation_adt_z_deg'])) < 1e-8
            assert float(p['ground_z']) <= 1., p['placement_id']
            rows.append({'id': 'placement.retail.' + p['placement_id'],
                         'asset': 'coast_iceberg_' + p['file_data_id'],
                         'north': float(p['x_north']), 'west': float(p['y_west']),
                         'up': float(p['z_up']), 'yaw_deg': float(p['rotation_adt_y_deg']),
                         'source_scale': float(p['scale']),
                         'native_scale': float(p['scale']) * .22 / UNIT,
                         'file_data_id': int(p['file_data_id'])})
    rows.sort(key=lambda x: int(x['id'].rsplit('.', 1)[1]))
    assert len(rows) == 39 and len({r['id'] for r in rows}) == len(rows)
    write_json(MODE / 'coast-icebergs-survey.json', {
        'schema': 1, 'source_id': 'src.client-retail-70783', 'source_build': '12.1.5.70783',
        'copyright_sensitive': True, 'distribution_review_required': True,
        'scope': '39 offshore iceberg placement transforms and six model bounding envelopes; '
                 'independent procedural shapes, no source mesh or texture',
        'input_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in (placement_file, model_file)},
        'models': [{'file_data_id': mid, 'bounds_source': models[mid]['static_vertex_bounds_local'],
                    'source_collision_triangles': models[mid]['collision_triangle_count']} for mid in MODEL_IDS],
        'records': rows})
    write_json(MODE / 'content/coast-icebergs.json', {'schema': 1, 'visuals': [iceberg(models[mid]) for mid in MODEL_IDS]})
    values = [[r['id'], r['asset'], r['north'], r['west'], r['up'], r['yaw_deg'], r['native_scale']] for r in rows]
    payload = json.dumps(values, separators=(',', ':'), ensure_ascii=True, allow_nan=False).encode('utf-8')
    key = TABLE.encode('utf-8')
    data = b'CWL1' + struct.pack('<I', 1) + struct.pack('<H', len(key)) + key
    data += struct.pack('<BBII', 0, 0, len(values), len(payload)) + payload
    (MODE / 'content/landscape/coast-icebergs.lnd').write_bytes(data)
    write_json(MODE / 'content/landscape/coast-icebergs.json', {'schema': 1, 'attachment_bytes': len(data),
        'tables': [{'id': TABLE, 'rows': len(rows), 'scalar': 0,
                    'payload_sha256': hashlib.sha256(payload).hexdigest()}]})
    (MODE / 'coast-icebergs.hpp').write_text(
        '// Source placement controls, independent editable procedural models.\n#pragma once\n'
        '#include "world/landscape_data.hpp"\nnamespace curved::saltwake::coast {\n'
        'struct Iceberg { const char *id,*asset; double north,west,up,yaw,scale; };\n'
        f'inline const LandscapeTable<Iceberg,{len(rows)}> icebergs{{"{TABLE}"}};\n'
        '}\n', encoding='utf-8')
    print(json.dumps({'iceberg_placements': len(rows), 'procedural_models': len(MODEL_IDS), 'table': TABLE}))


if __name__ == '__main__':
    main()
