"""Retain coarse numerical background controls beyond the original core crop.

Optional authoring only. No original mesh/texture is installed in the runtime.
"""
from pathlib import Path
import argparse,csv,gzip,hashlib,json,math,struct

ROOT=Path(__file__).resolve().parents[2]

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    folder=a.archive/'evidence/client/build-12.1.5.70783'
    raw=gzip.decompress((folder/'heights.f32.gz').read_bytes())
    chunks=list(csv.DictReader((folder/'chunks.csv').open(encoding='utf-8')))
    index={(int(c['tile_col'])*16+int(c['chunk_col']),int(c['tile_row'])*16+int(c['chunk_row'])):i for i,c in enumerate(chunks)}
    absent=0
    def sample(east,north):
        nonlocal absent
        col=(1600/3*32+east)/(100/3);row=(1600/3*32-north)/(100/3)
        key=math.floor(col),math.floor(row);i=index.get(key)
        if i is None:absent+=1;return -160.
        h=struct.unpack_from('<145f',raw,i*580);cf=(col-key[0])*8;rf=(row-key[1])*8
        ci=min(7,int(cf));ri=min(7,int(rf));u=cf-ci;v=rf-ri;k=ri*17+ci
        tl,tr,bl,br,mid=h[k],h[k+1],h[k+17],h[k+18],h[k+9]
        if v<=u and v<=1-u:z=tl*(1-u-v)+tr*(u-v)+mid*2*v
        elif u<=v and u<=1-v:z=tl*(1-v-u)+bl*(v-u)+mid*2*u
        elif u>=v and u>=1-v:z=tr*(u-v)+br*(u+v-1)+mid*2*(1-u)
        else:z=bl*(v-u)+br*(v+u-1)+mid*2*(1-v)
        return z
    east=list(range(-1200,5001,40));north=list(range(-1800,3001,40))
    heights=[round(sample(e,n),3) for n in north for e in east]
    hashes={name:hashlib.sha256((folder/name).read_bytes()).hexdigest() for name in ('chunks.csv','heights.f32.gz')}
    data={'schema':1,'source_id':'src.client-retail-70783','build':'12.1.5.70783','map_id':628,
        'copyright_sensitive':True,'distribution_review_required':True,'east_source_range':[-1200,5000],
        'north_source_range':[-1800,3000],'spacing_source_units':40,'width':len(east),'depth':len(north),
        'height_stations_source_units':heights,'inputs_sha256':hashes,'absent_chunk_controls':absent,
        'qualification':'Coarse authored background, not source triangles. Missing WDT chunks use submerged -160 source units; retained source heights are not upper-clamped. Original fine core controls remain authoritative away from the outer blend.'}
    output=ROOT/'src/modes/saltwake/background-survey.json';output.write_text(json.dumps(data,separators=(',',':'))+'\n',encoding='utf-8')
    lines=['// Numeric background controls; no imported client mesh. See background-survey.json.','#pragma once','#include <array>',
        'namespace curved::saltwake::background {',f'inline constexpr unsigned width={len(east)},depth={len(north)};',
        f'inline constexpr std::array<float,{len(heights)}> heights{{']
    lines += [','.join(f'{x:.3f}f' for x in heights[i:i+16])+',' for i in range(0,len(heights),16)]
    lines += ['};','}'];(output.with_suffix('.hpp')).write_text('\n'.join(lines)+'\n',encoding='utf-8')
    record={'id':'fidelity.20261118b.background','kind':'fidelity-control','title':'Complete retained terrain background versus former native crop',
        'build':'12.1.5.70783','edition_tags':['retail'],'source_ids':['src.client-retail-70783'],
        'copyright_sensitive':True,'distribution_review_required':True,'source_chunk_count':len(chunks),
        'source_north_range':[min(float(c['x_north']) for c in chunks),max(float(c['x_north']) for c in chunks)],
        'source_west_range':[min(float(c['y_west']) for c in chunks),max(float(c['y_west']) for c in chunks)],
        'old_native_source_crop':{'east':[-200,2600],'north':[-200,2000]},'new_background_controls':len(heights),
        'new_background_source_crop':{'east':[-1200,5000],'north':[-1800,3000]},'inputs_sha256':hashes,
        'summary':'The previous crop cut positive-height distant terrain at its rectangular edge. Retain the full available background at coarser numerical sampling and preserve the original fine core. UI map footprint and gameplay admission are separate from visible terrain extent.',
        'confidence':'high: retained pinned height samples and chunk extents; coarser native silhouette and missing-chunk filler remain qualified'}
    destination=a.archive/'data/detail-background-20261118b.json';destination.write_text(json.dumps({'schema_version':1,'records':[record]},indent=2)+'\n',encoding='utf-8')
    print(json.dumps({'controls':len(heights),'absent':absent,'min':min(heights),'max':max(heights)}))

if __name__=='__main__':main()
