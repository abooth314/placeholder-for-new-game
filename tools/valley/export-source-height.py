#!/usr/bin/env python3
"""Export an editable regular numeric survey; never write to the reference archive."""
import argparse
import csv
import gzip
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys

BUILD = '2.5.6.69546'
MAP = 30
ORIGIN = 17066.666666666668
CHUNK = 100 / 3
X_MIN, X_MAX, E_MIN, E_MAX, STEP = -1600, 1000, -150, 650, 8


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def load(archive):
    source = archive / 'evidence' / 'client' / f'build-{BUILD}-map{MAP}'
    chunks_path, heights_path = source / 'chunks.csv', source / 'heights.f32.gz'
    with chunks_path.open(newline='', encoding='utf-8') as f:
        rows = list(csv.DictReader(f))
    with gzip.open(heights_path, 'rb') as f:
        payload = f.read()
    if len(payload) != len(rows) * 145 * 4:
        raise ValueError('height payload does not match the chunk inventory')
    grid = {}
    for i, row in enumerate(rows):
        key = (int(row['tile_col']) * 16 + int(row['chunk_col']),
               int(row['tile_row']) * 16 + int(row['chunk_row']))
        if key in grid:
            raise ValueError(f'duplicate chunk {key}')
        grid[key] = (struct.unpack_from('<145f', payload, i * 145 * 4),
                     int(row['hole_mask_8x8'], 16))
    return grid, chunks_path, heights_path


def sample(grid, north, east):
    # Match geometry.py exactly: source Y is west, hence west = -east.
    cf, rf = (ORIGIN + east) / CHUNK, (ORIGIN - north) / CHUNK
    col, row = math.floor(cf), math.floor(rf)
    chunk = grid.get((col, row))
    if chunk is None:
        return None, 0
    h, mask = chunk
    cc, rr = 8 * (cf - col), 8 * (rf - row)
    ci, ri = math.floor(cc), math.floor(rr)
    u, v = cc - ci, rr - ri
    i = ri * 17 + ci
    tl, tr, bl, br, mid = h[i], h[i + 1], h[i + 17], h[i + 18], h[i + 9]
    if v <= u and v <= 1 - u:
        z = tl * (1 - u - v) + tr * (u - v) + mid * 2 * v
    elif u <= v and u <= 1 - v:
        z = tl * (1 - v - u) + bl * (v - u) + mid * 2 * u
    elif u >= v and u >= 1 - v:
        z = tr * (u - v) + br * (u + v - 1) + mid * 2 * (1 - u)
    else:
        z = bl * (v - u) + br * (u + v - 1) + mid * 2 * (1 - v)
    return z, 2 if mask & (1 << (ri * 8 + ci)) else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Alterac Valley'))
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    archive = args.archive.resolve(strict=True)
    output = args.output.resolve()
    if output == archive or archive in output.parents:
        raise ValueError('output must not be in the reference archive')
    grid, chunks, heights = load(archive)
    nx, ne = (X_MAX - X_MIN) // STEP + 1, (E_MAX - E_MIN) // STEP + 1
    values, masks = bytearray(), bytearray()
    counts = {'missing': 0, 'ground': 0, 'hole': 0}
    for row in range(nx):
        for col in range(ne):
            z, state = sample(grid, X_MIN + row * STEP, E_MIN + col * STEP)
            values.extend(struct.pack('<f', z if z is not None else 0.0))
            masks.append(state)
            counts[('missing', 'ground', 'hole')[state]] += 1
    # Compare independent CLI results at representative points, including off-grid positions.
    checks = []
    for north, east in [(722.43, 10.998), (-1370.9, 219.793), (793.751, 330.197),
                        (-946.912, 195.454), (-202.695, 112.569), (0, 0), (-1600, -150), (-1448, 442), (10000, 10000)]:
        result = subprocess.run([sys.executable, str(archive / 'geometry.py'), '--point', str(north), str(-east),
                                 '--build', BUILD, '--map', str(MAP)], capture_output=True, text=True, check=False)
        if result.returncode not in (0, 1):
            raise RuntimeError(f'geometry.py failed: {result.stderr}')
        expected = json.loads(result.stdout)
        z, state = sample(grid, north, east)
        present = expected.get('terrain_present', True)
        if present != (state != 0):
            raise AssertionError(f'coverage mismatch at {(north, east)}')
        error = abs(z - expected['heightfield_z']) if present else None
        if present and (error > 1e-9 or (state == 2) != expected['terrain_hole']):
            raise AssertionError(f'height or hole mismatch at {(north, east)}')
        checks.append({'north': north, 'east': east, 'state': state, 'absolute_error': error})
    output.mkdir(parents=True, exist_ok=True)
    (output / 'height-f32le.bin').write_bytes(values)
    (output / 'state-u8.bin').write_bytes(masks)
    metadata = {
        'schema': 1, 'build': BUILD, 'map': MAP,
        'axes': 'source X north, east = -source Y west; height = source Z',
        'units': 'source nominal world units; no conversion applied',
        'coordinate_origin': {'north': X_MIN, 'east': E_MIN},
        'step': STEP, 'rows_north': nx, 'columns_east': ne,
        'storage': 'row-major north increasing; east increasing within each row',
        'height': 'little-endian float32; zero placeholder for missing samples; consult state',
        'state': {'0': 'missing chunk', '1': 'present ground', '2': 'present terrain hole'},
        'counts': counts, 'source_files': {'chunks.csv': digest(chunks), 'heights.f32.gz': digest(heights),
                                         'geometry.py': digest(archive / 'geometry.py')},
        'output_files': {'height-f32le.bin': digest(output / 'height-f32le.bin'),
                         'state-u8.bin': digest(output / 'state-u8.bin')},
        'validation': {'method': 'independent portable geometry.py CLI at listed points', 'points': checks,
                       'max_absolute_error': max((c['absolute_error'] for c in checks if c['absolute_error'] is not None), default=None)},
        'scope': 'Heightfield and hole observations only; no walkability, WMO floors, roads or runtime integration inferred.'
    }
    (output / 'metadata.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'dimensions': [nx, ne], 'counts': counts, 'validation': metadata['validation']}, indent=2))


if __name__ == '__main__':
    main()

