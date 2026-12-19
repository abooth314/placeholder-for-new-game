"""Validate provisional source-road points against retained archive heightfields.

The baked road is a visual trace, not movement or bridge-deck evidence.
"""
import argparse
import csv
import gzip
import json
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = Path('D:/Battleground Research/Alterac Valley')
CHUNK = 100 / 3
ORIGIN = 32 * 1600 / 3


def load_terrain(path):
    with (path / 'chunks.csv').open(encoding='utf-8', newline='') as f:
        chunks = {(int(c['tile_row'])*16 + int(c['chunk_row']),
                   int(c['tile_col'])*16 + int(c['chunk_col'])): (i, c)
                  for i, c in enumerate(csv.DictReader(f))}
    with gzip.open(path / 'heights.f32.gz', 'rb') as f:
        heights = f.read()
    return chunks, heights


def sample(x, y, chunks, heights):
    cf, rf = (ORIGIN-y)/CHUNK, (ORIGIN-x)/CHUNK
    col, row = math.floor(cf), math.floor(rf)
    item = chunks.get((row, col))
    if item is None:
        return {'x': x, 'y': y, 'missing': True}
    index, chunk = item
    h = struct.unpack_from('<145f', heights, index * 580)
    cc, rr = 8*(cf-col), 8*(rf-row)
    ci, ri = math.floor(cc), math.floor(rr)
    u, v = cc-ci, rr-ri
    i = ri*17+ci
    tl, tr, bl, br, mid = h[i], h[i+1], h[i+17], h[i+18], h[i+9]
    if v <= u and v <= 1-u:
        z = tl*(1-u-v)+tr*(u-v)+mid*2*v
    elif u <= v and u <= 1-v:
        z = tl*(1-v-u)+bl*(v-u)+mid*2*u
    elif u >= v and u >= 1-v:
        z = tr*(u-v)+br*(u+v-1)+mid*2*(1-u)
    else:
        z = bl*(v-u)+br*(v+u-1)+mid*2*(1-v)
    hole = bool(int(chunk['hole_mask_8x8'], 16) & (1 << (ri*8+ci)))
    return {'x':round(x,3),'y':round(y,3),'heightfield_z':round(z,3),'hole':hole}


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--output', type=Path, default=ROOT/'out/valley-source-fidelity-20261120/road')
    ap.add_argument('--archive', type=Path, default=ARCHIVE)
    ap.add_argument('--candidate', type=Path,
                    default=ROOT/'out/valley-source-fidelity-20261120/road/rejected-candidate.json')
    args=ap.parse_args()
    data=json.loads(args.candidate.read_text(encoding='utf-8'))
    chunks, heights=load_terrain(args.archive/'evidence/client/build-2.5.6.69546-map30')
    points=data['waypoints']; samples=[]; segments=[]
    for i,(a,b) in enumerate(zip(points,points[1:])):
        ax,ay=a['source_x_north'],a['source_y_west']; bx,by=b['source_x_north'],b['source_y_west']
        dist=math.hypot(bx-ax,by-ay); n=max(1,math.ceil(dist/5))
        row=[sample(ax+(bx-ax)*j/n,ay+(by-ay)*j/n,chunks,heights) for j in range(n+1)]
        grades=[]
        for one,two in zip(row,row[1:]):
            if not one.get('missing') and not two.get('missing') and not one['hole'] and not two['hole']:
                grades.append(abs(two['heightfield_z']-one['heightfield_z'])/(dist/n))
        segments.append({'index':i,'planar_length':round(dist,2),'missing':sum(s.get('missing',False) for s in row),'holes':sum(s.get('hole',False) for s in row),'max_sample_grade':round(max(grades,default=0),3),'grade_over_30_percent':max(grades,default=0)>.3})
        samples.append(row[0])
    samples.append(sample(points[-1]['source_x_north'],points[-1]['source_y_west'],chunks,heights))
    report={'scope':'2.5.6.69546 map30; terrain heightfield only; holes or steep sections require independent road/bridge support and trace review','waypoints':samples,'segments':segments,'total_planar_length':round(sum(s['planar_length'] for s in segments),2),'missing_samples':sum(s['missing'] for s in segments),'hole_samples':sum(s['holes'] for s in segments),'segments_above_30_percent':[s['index'] for s in segments if s['grade_over_30_percent']]}
    args.output.mkdir(parents=True,exist_ok=True)
    path=args.output/'source-road-check.json';path.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k not in ('segments','waypoints')},indent=2))
    print(path)

if __name__ == '__main__':
    main()
