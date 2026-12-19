"""Fit a local, higher-resolution numerical terrain control grid near Docks.

Only the optional authoring command reads the pinned research archive.  The
runtime receives editable numeric heights, not client triangles or textures.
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
MODE = ROOT / 'src/modes/saltwake'
TABLE = 'saltwake/docks-relief/heights'
SCALE = .22
EAST = list(range(300, 701, 8))
NORTH = list(range(600, 1041, 8))


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Isle of Conquest'))
    archive = parser.parse_args().archive / 'evidence/client/build-12.1.5.70783'
    chunks_path, heights_path = archive / 'chunks.csv', archive / 'heights.f32.gz'
    raw = gzip.decompress(heights_path.read_bytes())
    with chunks_path.open(encoding='utf-8', newline='') as stream:
        chunks = list(csv.DictReader(stream))
    lookup = {(int(c['tile_col']) * 16 + int(c['chunk_col']),
               int(c['tile_row']) * 16 + int(c['chunk_row'])): i for i, c in enumerate(chunks)}

    def sample(east: float, north: float) -> float:
        col = (1600 / 3 * 32 + east) / (100 / 3)
        row = (1600 / 3 * 32 - north) / (100 / 3)
        key = math.floor(col), math.floor(row)
        if key not in lookup:
            raise ValueError(f'Missing source terrain chunk at {key}')
        h = struct.unpack_from('<145f', raw, lookup[key] * 580)
        cf, rf = (col - key[0]) * 8, (row - key[1]) * 8
        ci, ri = min(7, int(cf)), min(7, int(rf))
        u, v, k = cf - ci, rf - ri, ri * 17 + ci
        tl, tr, bl, br, mid = h[k], h[k + 1], h[k + 17], h[k + 18], h[k + 9]
        if v <= u and v <= 1 - u:
            value = tl * (1 - u - v) + tr * (u - v) + mid * 2 * v
        elif u <= v and u <= 1 - v:
            value = tl * (1 - v - u) + bl * (v - u) + mid * 2 * u
        elif u >= v and u >= 1 - v:
            value = tr * (u - v) + br * (u + v - 1) + mid * 2 * (1 - u)
        else:
            value = bl * (v - u) + br * (v + u - 1) + mid * 2 * (1 - v)
        return round(max(-180., min(350., value)) * SCALE, 4)

    values = [sample(e, n) for n in NORTH for e in EAST]
    name = TABLE.encode('utf-8')
    payload = struct.pack('<%sf' % len(values), *values)
    attachment = b'CWL1' + struct.pack('<IH', 1, len(name)) + name
    attachment += struct.pack('<BBII', 5, 0, len(values), len(payload)) + payload
    (MODE / 'content/landscape/docks-relief.lnd').write_bytes(attachment)
    metadata = {
        'schema': 1, 'source_id': 'src.client-retail-70783', 'source_build': '12.1.5.70783',
        'copyright_sensitive': True, 'distribution_review_required': True,
        'source_east_range': [EAST[0], EAST[-1]], 'source_north_range': [NORTH[0], NORTH[-1]],
        'spacing_source_units': 8, 'spacing_native_m': 8 * SCALE,
        'native_east_min': (EAST[0] - 800) * SCALE, 'native_north_min': (NORTH[0] - 800) * SCALE,
        'width': len(EAST), 'depth': len(NORTH), 'height_units': 'native metres',
        'height_stations_m': values,
        'construction': 'Bilinear numerical height controls. Blend into native terrain away from roads, '
                        'objective and vehicle pads; no source mesh, textures, or game art.',
        'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in (chunks_path, heights_path)},
    }
    (MODE / 'docks-relief-survey.json').write_text(json.dumps(metadata, separators=(',', ':')) + '\n', encoding='utf-8')
    descriptor = {'schema': 1, 'attachment_bytes': len(attachment),
                  'attachment_sha256': hashlib.sha256(attachment).hexdigest(), 'tables': [
        {'id': TABLE, 'element': 'float', 'rows': len(values), 'scalar': 5,
         'payload_bytes': len(payload), 'payload_sha256': hashlib.sha256(payload).hexdigest()}]}
    (MODE / 'content/landscape/docks-relief.json').write_text(json.dumps(descriptor, indent=2) + '\n', encoding='utf-8')
    header = f'''// Numeric source-fitted Docks relief controls. See docks-relief-survey.json.
#pragma once
#include "world/landscape_data.hpp"
namespace curved::saltwake::docks_relief {{
inline constexpr unsigned width={len(EAST)}, depth={len(NORTH)};
inline constexpr double east_min={(EAST[0]-800)*SCALE}, north_min={(NORTH[0]-800)*SCALE}, step={8*SCALE};
inline const LandscapeTable<float,{len(values)}> heights{{"{TABLE}"}};
}} // namespace curved::saltwake::docks_relief
'''
    (MODE / 'docks-relief.hpp').write_text(header, encoding='utf-8')
    print(json.dumps({'stations': len(values), 'native_east': [metadata['native_east_min'], (EAST[-1]-800)*SCALE],
                      'native_north': [metadata['native_north_min'], (NORTH[-1]-800)*SCALE],
                      'spacing_m': 8*SCALE, 'height_min': min(values), 'height_max': max(values)}))


if __name__ == '__main__':
    main()
