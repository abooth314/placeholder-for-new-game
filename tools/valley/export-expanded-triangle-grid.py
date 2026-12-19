#!/usr/bin/env python3
"""Export source-aligned four-triangle height controls and verify off-grid sampling."""
import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import random
import struct

spec = importlib.util.spec_from_file_location('valley_export', Path(__file__).with_name('export-source-height.py'))
export = importlib.util.module_from_spec(spec)
spec.loader.exec_module(export)
STEP = 25 / 6
NORTH0, EAST0 = -1750, -150
ROWS, COLS = 698, 230


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1048576), b''):
            h.update(block)
    return h.hexdigest()


def triangle(tl, tr, bl, br, mid, u, v):
    if v <= u and v <= 1 - u:
        return tl * (1-u-v) + tr * (u-v) + mid * 2*v
    if u <= v and u <= 1-v:
        return tl * (1-v-u) + bl * (v-u) + mid * 2*u
    if u >= v and u >= 1-v:
        return tr * (u-v) + br * (u+v-1) + mid * 2*(1-u)
    return bl * (v-u) + br * (u+v-1) + mid * 2*(1-v)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Alterac Valley'))
    parser.add_argument('--output', type=Path, default=Path('out/valley-source-fidelity-20261120/triangle-grid-expanded'))
    args = parser.parse_args()
    archive = args.archive.resolve(strict=True)
    output = args.output.resolve()
    if output == archive or archive in output.parents:
        raise ValueError('output must not be in the reference archive')
    grid, chunks, heights = export.load(archive)
    # Source geometry uses 8 subdivisions per 100/3 chunk; origins must land
    # on integer source-cell boundaries in both signed coordinate axes.
    alignment = {'east_source_cell': (export.ORIGIN + EAST0) / STEP,
                 'north_source_cell': (export.ORIGIN - NORTH0) / STEP}
    if any(abs(x - round(x)) > 1e-8 for x in alignment.values()):
        raise ValueError('requested grid does not align to source cells')
    corner_h, corner_s, center_h, center_s = [], bytearray(), [], bytearray()
    for y in range(ROWS):
        for x in range(COLS):
            h, s = export.sample(grid, NORTH0 + STEP*y, EAST0 + STEP*x)
            corner_h.append(h if h is not None else 0.)
            corner_s.append(s)
    for y in range(ROWS-1):
        for x in range(COLS-1):
            h, s = export.sample(grid, NORTH0 + STEP*(y+.5), EAST0 + STEP*(x+.5))
            center_h.append(h if h is not None else 0.)
            center_s.append(s)
    output.mkdir(parents=True, exist_ok=True)
    payloads = {'corners-f32le.bin': struct.pack('<%df' % len(corner_h), *corner_h),
                'corner-state-u8.bin': bytes(corner_s),
                'centers-f32le.bin': struct.pack('<%df' % len(center_h), *center_h),
                'cell-state-u8.bin': bytes(center_s)}
    for name, payload in payloads.items():
        (output / name).write_bytes(payload)
    # Compare the actual float32 payload, not the pre-serialization Python values.
    ch = struct.unpack('<%df' % len(corner_h), payloads['corners-f32le.bin'])
    mh = struct.unpack('<%df' % len(center_h), payloads['centers-f32le.bin'])
    rng = random.Random(20261120)
    errors = []
    counts = {'attempted': 2000, 'source_missing': 0, 'source_hole': 0,
              'grid_missing': 0, 'state_mismatch': 0, 'compared_ground': 0}
    selected = rng.sample(range((COLS-1)*(ROWS-1)), counts['attempted'])
    for cell in selected:
        x, y = cell % (COLS-1), cell // (COLS-1)
        u, w = rng.uniform(.001,.999), rng.uniform(.001,.999)
        east, north = EAST0 + STEP*(x+u), NORTH0 + STEP*(y+w)
        exact, state = export.sample(grid, north, east)
        if center_s[cell] != state:
            counts['state_mismatch'] += 1
        if state == 0:
            counts['source_missing'] += 1
            continue
        if state == 2:
            counts['source_hole'] += 1
            continue
        # v increases southward in the source interpolation.
        tl, tr, bl, br = ((y+1)*COLS+x, (y+1)*COLS+x+1, y*COLS+x, y*COLS+x+1)
        if center_s[cell] == 0 or any(corner_s[j] == 0 for j in (tl,tr,bl,br)):
            counts['grid_missing'] += 1
            continue
        approx = triangle(ch[tl], ch[tr], ch[bl], ch[br], mh[cell], u, 1-w)
        errors.append(abs(approx - exact))
    counts['compared_ground'] = len(errors)
    if not errors:
        raise ValueError('no ground samples for comparison')
    values = sorted(errors)
    rank = .95 * (len(values)-1)
    lo = math.floor(rank)
    stats = {'mean_absolute': sum(errors)/len(errors), 'rms': math.sqrt(sum(e*e for e in errors)/len(errors)),
             'p95': values[lo] + (values[math.ceil(rank)]-values[lo])*(rank-lo), 'maximum': max(errors),
             'over_1': sum(e>1 for e in errors), 'over_5': sum(e>5 for e in errors),
             'over_10': sum(e>10 for e in errors)}
    anchors = []
    # Source pivots are documented landmarks, not gates or player spawn points.
    # The additional 665-east probe checks expanded coverage, not a portal claim.
    for name, north, east in [('north cave model pivot', 789.36491, 496.83724),
                              ('south cave model pivot', -1383.94661, 542.31185),
                              ('south expanded east coverage probe', -1383.94661, 665.),
                              ('north extended coverage probe', 1050., 496.83724)]:
        ex, ny = (east-EAST0)/STEP, (north-NORTH0)/STEP
        x, y = min(int(ex),COLS-2), min(int(ny),ROWS-2)
        u, v = ex-x, 1-(ny-y)
        cell_i = y*(COLS-1)+x
        source_z, source_state = export.sample(grid,north,east)
        indices = ((y+1)*COLS+x,(y+1)*COLS+x+1,y*COLS+x,y*COLS+x+1)
        available = center_s[cell_i] != 0 and all(corner_s[j] != 0 for j in indices)
        value = triangle(*(ch[j] for j in indices),mh[cell_i],u,v) if available else None
        anchors.append({'name': name, 'north': north, 'east': east, 'source_state': source_state,
                        'grid_state': center_s[cell_i], 'state_match': source_state == center_s[cell_i],
                        'absolute_error': abs(value-source_z) if source_z is not None and value is not None else None})
        if source_state != center_s[cell_i]: raise AssertionError('anchor state mismatch')
    manifest = {'schema': 1, 'build': export.BUILD, 'map': export.MAP,
                'coordinates': {'source_north_min': NORTH0, 'source_north_max': NORTH0 + STEP*(ROWS-1),
                                'source_east_min': EAST0, 'source_east_max': EAST0 + STEP*(COLS-1),
                                'step': STEP, 'east_definition': 'minus source Y west',
                                'units': 'source nominal world units; no conversion applied',
                                'order': 'row-major, increasing north then increasing east'},
                'alignment': alignment, 'corner_shape_north_east': [ROWS,COLS],
                'cell_shape_north_east': [ROWS-1,COLS-1],
                'states': {'0': 'missing chunk', '1': 'present ground', '2': 'present terrain hole'},
                'state_semantics': 'cell state is sampled at center of the aligned source cell; corner state is a boundary-point observation',
                'source_sha256': {'chunks.csv': digest(chunks), 'heights.f32.gz': digest(heights),
                                  'geometry.py': digest(archive/'geometry.py')},
                'files': {name: {'bytes': len(data), 'sha256': hashlib.sha256(data).hexdigest()} for name,data in payloads.items()},
                'coverage': {'corner_missing': corner_s.count(0), 'corner_ground': corner_s.count(1), 'corner_hole': corner_s.count(2),
                             'cell_missing': center_s.count(0), 'cell_ground': center_s.count(1), 'cell_hole': center_s.count(2)},
                'validation': {'seed': 20261120, 'method': '2000 distinct random cells, random off-grid interior, independent retained triangle lookup',
                               'counts': counts, 'absolute_error_source_units': stats, 'cave_anchor_probes': anchors},
                'limits': 'Heightfield and cell holes only; no WMO floors, legality, roads or runtime support inferred.'}
    (output/'metadata.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({'coverage': manifest['coverage'], 'validation': manifest['validation'],
                      'bytes': sum(len(v) for v in payloads.values())},indent=2))


if __name__ == '__main__':
    main()
