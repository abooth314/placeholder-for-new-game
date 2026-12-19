#!/usr/bin/env python3
"""Compare the packed 8 m Valley survey against the retained triangle sampler."""
import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import random
import struct

HERE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location('valley_export_source_height', HERE / 'export-source-height.py')
EXPORT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(EXPORT)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Alterac Valley'))
    p.add_argument('--survey', type=Path, default=Path('out/valley-source-fidelity-20261120/survey'))
    p.add_argument('--output', type=Path, default=Path('out/valley-source-fidelity-20261120/survey/interpolation-error.json'))
    args = p.parse_args()
    archive = args.archive.resolve(strict=True)
    output = args.output.resolve()
    if output == archive or archive in output.parents:
        raise ValueError('output must not be in the reference archive')
    grid, chunks, heights = EXPORT.load(archive)
    height_path = args.survey / 'height-f32le.bin'
    state_path = args.survey / 'state-u8.bin'
    meta_path = args.survey / 'metadata.json'
    meta = json.loads(meta_path.read_text(encoding='utf-8'))
    hb, sb = height_path.read_bytes(), state_path.read_bytes()
    if (sha256(height_path) != meta['output_files']['height-f32le.bin'] or
        sha256(state_path) != meta['output_files']['state-u8.bin'] or
        sha256(chunks) != meta['source_files']['chunks.csv'] or
        sha256(heights) != meta['source_files']['heights.f32.gz']):
        raise ValueError('survey or source hashes do not match the export receipt')
    cols, rows, step = meta['columns_east'], meta['rows_north'], meta['step']
    east0, north0 = meta['coordinate_origin']['east'], meta['coordinate_origin']['north']
    if (cols, rows, step, east0, north0) != (101, 326, 8, -150, -1600):
        raise ValueError('unexpected survey grid')
    if len(hb) != cols * rows * 4 or len(sb) != cols * rows:
        raise ValueError('invalid survey array lengths')
    samples = struct.unpack('<' + str(cols * rows) + 'f', hb)
    rng = random.Random(20261120)
    errors = []
    counts = {'attempted': 2000, 'source_holes': 0, 'source_missing': 0,
              'grid_corner_missing': 0, 'grid_corner_hole': 0, 'compared': 0}
    # Deterministic stratification: 2,000 uniformly indexed distinct grid cells.
    # Interior fractions are strictly between 0 and 1, so all points are off-grid.
    selected = rng.sample(range((cols - 1) * (rows - 1)), counts['attempted'])
    for i in selected:
        x, y = i % (cols - 1), i // (cols - 1)
        u, v = rng.uniform(.001, .999), rng.uniform(.001, .999)
        east, north = east0 + step * (x + u), north0 + step * (y + v)
        exact, state = EXPORT.sample(grid, north, east)
        if state == 0:
            counts['source_missing'] += 1
            continue
        if state == 2:
            counts['source_holes'] += 1
            continue
        ids = (y * cols + x, y * cols + x + 1, (y + 1) * cols + x, (y + 1) * cols + x + 1)
        if any(sb[j] == 0 for j in ids):
            counts['grid_corner_missing'] += 1
            continue
        # The evaluator treats observed hole samples as height, but classify
        # these separately to keep this ground-only error statistic conservative.
        if any(sb[j] == 2 for j in ids):
            counts['grid_corner_hole'] += 1
            continue
        a, b, c, d = (samples[j] for j in ids)
        coarse = (a * (1-u) + b*u) * (1-v) + (c * (1-u) + d*u) * v
        errors.append(abs(coarse - exact))
    counts['compared'] = len(errors)
    if not errors:
        raise ValueError('no valid comparison samples')
    ordered = sorted(errors)
    rank = .95 * (len(ordered) - 1)
    lo = math.floor(rank)
    p95 = ordered[lo] + (ordered[math.ceil(rank)] - ordered[lo]) * (rank - lo)
    receipt = {
        'schema': 1,
        'description': '8-unit bilinear grid versus retained source triangle heights; source units',
        'sampling': {'seed': 20261120, 'method': 'distinct uniformly sampled grid cells with uniform strictly interior offsets',
                     'bounds_east_north': [[east0, north0], [east0 + step*(cols-1), north0 + step*(rows-1)]],
                     'hole_policy': 'Exclude source hole points and cells with any observed hole corner; 8-unit observations do not identify every hole.'},
        'counts': counts,
        'errors': {'mean_absolute': sum(errors) / len(errors),
                   'rms': math.sqrt(sum(x*x for x in errors) / len(errors)),
                   'p95_linear_rank': p95, 'maximum': max(errors),
                   'over_1': sum(x > 1 for x in errors), 'over_5': sum(x > 5 for x in errors),
                   'over_10': sum(x > 10 for x in errors)},
        'sha256': {'height_f32le': sha256(height_path), 'state_u8': sha256(state_path),
                   'chunks_csv': sha256(chunks), 'heights_f32_gz': sha256(heights)},
        'limits': 'Pointwise height comparison only; not route lengths, collision, full hole coverage or visual fidelity.'
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'counts': counts, 'errors': receipt['errors']}, indent=2))


if __name__ == '__main__':
    main()
