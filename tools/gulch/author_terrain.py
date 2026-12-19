"""Author compact Retail relief controls from retained numeric client evidence.

The generated values parameterize the native terrain recipe. They do not import
finished mesh, texture or model data. Native floors, excavations and continuous
route/support admission remain owned by terrain and simulation.
"""
from __future__ import annotations
from array import array
import argparse
import csv
import gzip
import hashlib
import json
import math
from pathlib import Path
import sys

from source_frame import to_source,parameters

ROOT=Path(__file__).resolve().parents[2]


def write_if_changed(path,text):
    if not path.exists() or path.read_text(encoding='utf-8')!=text:
        path.parent.mkdir(parents=True,exist_ok=True);path.write_text(text,encoding='utf-8')


class SourceTerrain:
    def __init__(self,archive):
        client=archive/'evidence/client';path=client/'retail-70783-chunks.csv'
        self.rows=list(csv.DictReader(path.open(encoding='utf-8-sig')))
        self.lookup={(int(r['tile_col'])*16+int(r['chunk_col']),int(r['tile_row'])*16+int(r['chunk_row'])):i
                     for i,r in enumerate(self.rows)}
        self.height_path=client/'retail-70783-heights.f32.gz'
        with gzip.open(self.height_path,'rb') as stream:self.heights=array('f',stream.read())
        if sys.byteorder!='little':self.heights.byteswap()
        assert len(self.heights)==145*len(self.rows)
    def height(self,x,y):
        origin=1600*32/3;cw=100/3
        c=(origin-y)/cw;r=(origin-x)/cw;ci=math.floor(c);ri=math.floor(r)
        chunk=self.lookup.get((ci,ri))
        if chunk is None:raise ValueError(f'Point outside pinned terrain: {x},{y}')
        u=(c-ci)*8;v=(r-ri)*8;i=int(u);j=int(v);u-=i;v-=j
        n=chunk*145+j*17+i;h=self.heights
        tl,tr,bl,br,m=(h[n+k] for k in [0,1,17,18,9])
        if v<=u and v<=1-u:return tl*(1-u-v)+tr*(u-v)+m*2*v
        if u<=v and u<=1-v:return tl*(1-u-v)+bl*(v-u)+m*2*u
        if u>=v and u>=1-v:return tr*(u-v)+br*(u+v-1)+m*2*(1-u)
        return bl*(v-u)+br*(v+u-1)+m*2*(1-v)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference-root',type=Path,required=True)
    args=parser.parse_args();source=SourceTerrain(args.reference_root)
    west=list(range(-228,229,12));north=list(range(-354,355,12))
    rows=[[round((source.height(*to_source(w,n))-300)*.9144,4) for w in west] for n in north]
    text=['// Generated numeric Retail relief fit; tools/gulch/author_terrain.py.\n',
          '// Source build 12.1.5.70783; native routes and supports override local grades.\n',
          f'constexpr int relief_width = {len(west)};\n',
          'constexpr double relief_west_origin = -228., relief_north_origin = -354., relief_step = 12.;\n',
          'constexpr double relief[][relief_width] = {\n']
    text+=['    {'+', '.join(f'{v:.4f}' for v in row)+'},\n' for row in rows]
    text+=['};\n']
    write_if_changed(ROOT/'src/modes/gulch/relief.inc',''.join(text))
    report=dict(schema=1,build='12.1.5.70783',source_evidence_id='evidence.client-retail-70783-heights',
                source_sha256=hashlib.sha256(source.height_path.read_bytes()).hexdigest(),
                axes=parameters(),west_origin_m=-228,north_origin_m=-354,step_m=12,
                columns=len(west),rows=len(north),samples=len(west)*len(north),
                minimum_m=min(min(r) for r in rows),maximum_m=max(max(r) for r in rows),
                copyright_sensitive=True,distribution_review_required=True,
                qualification='Compact sampled terrain controls. Native walking grades, structure floors, excavation apertures and buried supports retain their independent contracts.')
    write_if_changed(ROOT/'docs/warsong-gulch/relief-fit.json',json.dumps(report,indent=2)+'\n')
    print(f'Authored {report["samples"]} Retail relief controls ({len(west)} x {len(north)}), '
          f'{report["minimum_m"]:.2f} to {report["maximum_m"]:.2f} native metres.')


if __name__=='__main__':main()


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
