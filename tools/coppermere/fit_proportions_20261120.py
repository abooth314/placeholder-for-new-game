"""Fit the Farm and Forge to surveyed room proportions from an unscaled input.

Run after refine_worksites_20261120.py, using a separate source directory with
the original landscape attachments. Never use an already-fitted input: this is
an explicit one-way authoring transform, not a runtime dependency.
"""
import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('landscape_pack', ROOT/'tools/pack-landscape.py')
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)

SIZES = {'coppermere:farmhouse': (.86, 1., 1.12),
         'coppermere:forge': (.90, 1., 1.35)}


def point(p, factor, offset):
    return [round(p[i]*factor[i]+offset[i], 7) for i in range(3)]


def scale_recipe(v, factor, offset=(0., 0., 0.)):
    fx, fy, fz = factor
    for part in v['parts']:
        for key in ('center', 'end', 'tip'):
            if key in part:
                part[key] = point(part[key], factor, offset)
        if part['primitive'] == 'beam':
            part['size'][0] *= math.sqrt(fx*fz)
        elif part['primitive'] == 'cone':
            part['size'] = [part['size'][0]*math.sqrt(fx*fz), part['size'][1]*fy,
                            part['size'][2]*math.sqrt(fx*fz)]
        elif part['primitive'] != 'triangle':
            part['size'] = [part['size'][0]*fx, part['size'][1]*fy, part['size'][2]*fz]
        for key, denom in (('rise_x', fx), ('rise_z', fz)):
            if key in part:
                part[key] = [x*fy/denom for x in part[key]]
    for surface in v.get('surfaces', []):
        surface['center'] = point(surface['center'], factor, offset)
        surface['size'] = [surface['size'][i]*factor[i] for i in range(3)]
        for key, denom in (('rise_x', fx), ('rise_z', fz)):
            if key in surface:
                value = surface[key]
                surface[key] = ([x*fy/denom for x in value] if isinstance(value, list)
                                else value*fy/denom)
    for interior in v.get('interiors', []):
        interior['center'] = point(interior['center'], factor, offset)
        interior['size'] = [interior['size'][i]*factor[i] for i in range(3)]
    for light in v.get('lights', []):
        light['center'] = point(light['center'], factor, offset)
    if 'route_points' in v:
        v['route_points'] = [point(p, factor, offset) for p in v['route_points']]


def rewrite(source, destination, name, edit):
    original = source/'landscape'/(name+'.lnd')
    meta = json.loads(original.with_suffix('.json').read_text(encoding='utf-8'))
    tables = pack.inspect(original)
    edit(tables)
    rows = {row['id']: row for row in meta['tables']}
    chunks = []
    for table in tables:
        assert table['scalar'] == 0
        row = rows[table['id']]
        chunk, info = pack.entry_bytes(table['id'], row.get('element', 'record'), table['values'])
        chunks.append(chunk)
        if meta.get('native_generated'):
            row['bytes'] = info['payload_bytes']
        else:
            row.update(payload_bytes=info['payload_bytes'], payload_sha256=info['payload_sha256'])
    data = b'CWL1'+struct.pack('<I', len(chunks))+b''.join(chunks)
    meta['attachment_bytes'] = len(data)
    if not meta.get('native_generated'):
        meta['attachment_sha256'] = hashlib.sha256(data).hexdigest()
        meta['coordinates'] = ('Original attachment identities and ordering retained; Forge '
                               'room-local X/Z coordinates fitted by 0.90/1.35. '
                               'Other room coordinates are unchanged.')
    output = destination/'landscape'/(name+'.lnd')
    output.write_bytes(data)
    output.with_suffix('.json').write_text(json.dumps(meta, indent=2)+'\n', encoding='utf-8')


def fit_worksites(tables):
    rows = next(t['values'] for t in tables
                if t['id'] == 'coppermere/authored/landform-hpp/worksites')
    for row in rows:
        if row[0] in SIZES:
            fx, _, fz = SIZES[row[0]]
            row[4], row[5], row[6] = (round(row[4]*fx, 5), round(row[5]*fz, 5),
                                      round(row[6]*fz, 5))


def fit_fixtures(tables):
    rows = next(t['values'] for t in tables
                if t['id'] == 'coppermere/interior_placements/interior_details')
    for row in rows:
        if row[2] == 0:
            row[3], row[5] = round(row[3]*.90, 6), round(row[5]*1.35, 6)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--destination', required=True, type=Path)
    args = parser.parse_args()
    assert args.source.resolve() != args.destination.resolve(), 'source must be an unscaled separate copy'
    for name in ('worksites', 'uppers'):
        doc = json.loads((args.source/(name+'.json')).read_text(encoding='utf-8'))
        for visual in doc['visuals']:
            if name == 'worksites' and visual['id'] in SIZES:
                scale_recipe(visual, SIZES[visual['id']])
            elif name == 'uppers' and visual['id'] == 'coppermere:forge_stack_upper':
                factor = SIZES['coppermere:forge']
                origin = (-11.3, 11.6, -.83)
                scale_recipe(visual, factor, tuple(origin[i]*(factor[i]-1) for i in range(3)))
        (args.destination/(name+'.json')).write_text(json.dumps(doc, indent=2)+'\n', encoding='utf-8')
    rewrite(args.source, args.destination, 'generated-controls', fit_worksites)
    rewrite(args.source, args.destination, 'interior_placements', fit_fixtures)


if __name__ == '__main__':
    main()
