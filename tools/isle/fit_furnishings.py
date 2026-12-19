"""Fit selected, independently authored furnishings to pinned attachment controls.

Copies numerical bounds/poses and source IDs only. Original model vertices stay
in the optional reference archive. Family recipes are written in native C++.
"""
from pathlib import Path
import argparse,collections,gzip,hashlib,json,math,struct

ROOT=Path(__file__).resolve().parents[2]
def chunks(raw,start=0):
    while start+8<=len(raw):
        name,n=struct.unpack_from('<4sI',raw,start);yield name,raw[start+8:start+8+n];start+=8+n

def floor_faces(raw):
    vertices=[];faces=[]
    for tag,body in chunks(raw):
        if tag!=b'PGOM':continue
        for name,data in chunks(body,68):
            if name==b'TVOM':vertices=list(struct.iter_unpack('<3f',data))
            if name==b'IVOM':faces=list(struct.iter_unpack('<3H',data))
    result=[]
    for ids in faces:
        a,b,c=[vertices[i] for i in ids];u=[b[k]-a[k] for k in range(3)];v=[c[k]-a[k] for k in range(3)]
        n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];length=math.sqrt(sum(x*x for x in n))
        if length>1e-8 and n[2]/length>.90:result.append((a,b,c))
    return result

def floor_below(triangles,point):
    x,y,z=point;found=[]
    for a,b,c in triangles:
        den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
        if abs(den)<1e-8:continue
        u=((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/den
        v=((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/den
        if min(u,v,1-u-v)<-1e-6:continue
        h=u*a[2]+v*b[2]+(1-u-v)*c[2]
        if z-3.<h<z+.35:found.append(h)
    return max(found) if found else None
FAMILIES={
 'chair':['generalmedchair01','gnomechair01'],
 'bench':['innbench','goblinbench01'],
 'table':['inntable','inntablesmall','duskwoodtable01','orctable01','fancydesk01'],
 'maptable':['hordemaptable'], 'bunk':['bunkbed01'], 'hammock':['hammock01','hammock03'],
 'shelf':['abbeyshelf01'], 'bookcase':['duskwoodbookshelf03','bookshelfdwarvenornate01'],
 'throne':['thralls_throne'], 'rack':['generalweaponrack01'],
 'shieldrack':['rackshieldhorde01','rackshieldhorde02'],
 'banner':['stormwindlionbanner','tournament_banner_horde01','battlefieldbanneralliance_static_wall','hordebanner01','hordebanner02'],
 'rug':['stormwindrug01','stormwindrug02','orcsleepmat01'],
 'gauge':['deadminesteamgauge01','gnomegauge01'], 'panel':['goblincontrolpanel'],
 'fuel':['goblin_fuelcell'], 'barrel':['oildrum01'], 'lamp':['generallantern01','hu_lamppost_northrend'],
 'torch':['torch'], 'bed':['innbed'], 'globe':['globe01'],
 'brazier':['mediumbraziernoomni01'], 'crate':['orccrate06','stormwindcrate01']}

def save(path,value):path.write_text(json.dumps(value,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

def model_back_axis(raw):
    # Source numeric feature measurement for asymmetric chair/throne backs.
    offset=0;body=None
    while offset+8<=len(raw):
        name,n=struct.unpack_from('<4sI',raw,offset)
        if name==b'12DM':body=raw[offset+8:offset+8+n];break
        offset+=8+n
    if body is None:return -1
    count,start=struct.unpack_from('<II',body,60)
    points=[struct.unpack_from('<3f',body,start+i*48) for i in range(count)]
    lo=min(p[2] for p in points);hi=max(p[2] for p in points)
    upper=[p[0] for p in points if p[2]>lo+(hi-lo)*.8]
    center=(min(p[0] for p in points)+max(p[0] for p in points))*.5
    return 1 if sum(upper)/max(1,len(upper))>center else -1

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    client=a.archive/'evidence/client/build-12.1.5.70783'
    source_models=json.loads((client/'scenery-models.json').read_text(encoding='utf-8'))['records']
    world_models=json.loads((client/'models.json').read_text(encoding='utf-8'))['models']
    parents_by_id={m['file_data_id']:m for m in world_models};cached_faces={}
    def source_floor(parent,point,group_indices=None):
        m=parents_by_id[parent];triangles=[]
        for g in m['groups']:
            if group_indices and g['index'] not in group_indices:continue
            fid=g['file_data_id']
            if fid not in cached_faces:cached_faces[fid]=floor_faces((a.archive/f'evidence/client/raw/build-12.1.5.70783/{fid}.bin').read_bytes())
            triangles += cached_faces[fid]
        return floor_below(triangles,point)
    family={name:family for family,names in FAMILIES.items() for name in names}
    models=[];by_fid={}
    for m in source_models:
        name=Path(m['client_path']).stem.lower()
        if name not in family:continue
        bounds=m['static_vertex_bounds_local'];f=family[name]
        if not bounds:continue
        item={'file_data_id':m['file_data_id'],'name':name,'family':f,'bounds_source':bounds,
            'native_bbox_center':[ -(bounds[1][0]+bounds[1][1])*.11,(bounds[2][0]+bounds[2][1])*.11,(bounds[0][0]+bounds[0][1])*.11],
            'native_size':[(bounds[1][1]-bounds[1][0])*.22,(bounds[2][1]-bounds[2][0])*.22,(bounds[0][1]-bounds[0][0])*.22],
            'back_sign':model_back_axis((a.archive/f'evidence/client/raw/build-12.1.5.70783/{m["file_data_id"]}.bin').read_bytes()) if f in ('chair','throne') else -1,
            'asset':'furnishing_'+str(m['file_data_id']),'reference_image':m.get('views_path'),
            'source_ids':['src.client-retail-70783','src.m2-format']}
        by_fid[m['file_data_id']]=item;models.append(item)
    used=set();placements=[];omitted=[]
    parents={307597,307449,116785,107091,306811}
    with gzip.open(client/'wmo-attached-props.jsonl.gz','rt',encoding='utf-8') as stream:
        for line in stream:
            r=json.loads(line);fid=r['file_data_id'];parent=r['wmo_file_data_id']
            if parent not in parents or fid not in by_fid or not r['selected_set_candidate']:continue
            matrix=r['world_rotation_matrix_rows'];tilt=max(abs(matrix[2][0]),abs(matrix[2][1]))
            if tilt>.10:omitted.append({'id':r['id'],'reason':'source tilt needs a distinct native recipe; yaw-only placement would be false'});continue
            if parent==306811 and math.hypot(r['world_xyz'][0]-631.7,r['world_xyz'][1]+260.3)*.22>11.:
                continue # Fit the actual ship/hold, not the entire docks network.
            item={**r,'asset':by_fid[fid]['asset'],'family':by_fid[fid]['family'],
                'source_ids':['src.client-retail-70783','src.wmo-format','src.m2-format'],
                'direction_source_xy':[matrix[0][0],matrix[1][0]]}
            floor=source_floor(parent,r['local_xyz'],r.get('group_indices'))
            item['source_floor_world_z']=r['world_xyz'][2]+(floor-r['local_xyz'][2]) if floor is not None else None
            placements.append(item);used.add(fid)
    for m in world_models:
        if m['file_data_id'] not in (307812,307818):continue
        for d in m['attachments']:
            fid=d['file_data_id']
            if fid not in by_fid:continue
            q=d['local_rotation_xyzw'];theta=math.atan2(2*(q[3]*q[2]+q[0]*q[1]),1-2*(q[1]*q[1]+q[2]*q[2]))
            item={'id':f'attachment.gunship.{m["file_data_id"]}.{d["index"]}','wmo_file_data_id':m['file_data_id'],
                'attachment_index':d['index'],'file_data_id':fid,'asset':by_fid[fid]['asset'],'family':by_fid[fid]['family'],
                'local_xyz':d['local_xyz'],'local_rotation_xyzw':q,'scale':d['scale'],'local_native_yaw':math.pi-theta,
                'source_floor_local_z':source_floor(m['file_data_id'],d['local_xyz']),
                'source_ids':['src.client-retail-70783','src.wmo-format','src.m2-format']}
            placements.append(item);used.add(fid)
    models=[m for m in models if m['file_data_id'] in used]
    # Preserve dimensions for source instances above the native 4x pose limit
    # by enlarging their editable base recipe and compensating every instance.
    for m in models:
        maximum=max(p['scale'] for p in placements if p['file_data_id']==m['file_data_id'])
        m['native_authoring_basis']=max(1,math.ceil(maximum/4.))
    bases={m['file_data_id']:m['native_authoring_basis'] for m in models}
    for p in placements:p['native_instance_scale']=p['scale']/bases[p['file_data_id']]
    assert len(models)<=39, f'Native visual budget requires a narrower model selection: {len(models)}'
    hashes={name:hashlib.sha256((client/name).read_bytes()).hexdigest() for name in ('models.json','scenery-models.json','wmo-attached-props.jsonl.gz')}
    data={'schema':1,'build':'12.1.5.70783','source_id':'src.client-retail-70783','copyright_sensitive':True,'distribution_review_required':True,
        'models':models,'placements':placements,'omissions':omitted,'inputs_sha256':hashes,
        'qualification':'Selected authored attachment poses and undeformed bounds. Runtime visibility, alpha, pose and collision are not inferred. Native floor/headroom corrections are reported separately; source furniture keeps the uniform .22 scale.'}
    output=ROOT/'src/modes/saltwake/furnishing-survey.json';save(output,data)
    lines=['// Numerical source controls only. Procedural furniture is authored independently.','#pragma once','#include <array>',
        'namespace curved::saltwake::furnishing {',
        'struct Model {unsigned id;const char *asset,*family;std::array<double,3> center,size;double back,basis;};',
        f'inline constexpr std::array<Model,{len(models)}> models{{{{']
    vec=lambda v:'{'+','.join(f'{x:.9f}' for x in v)+'}'
    lines += ['{%d,"%s","%s",%s,%s,%d,%d},'%(m['file_data_id'],m['asset'],m['family'],vec(m['native_bbox_center']),vec(m['native_size']),m['back_sign'],m['native_authoring_basis']) for m in models]
    lines+=['}};','struct Placement {const char *id,*asset,*family;unsigned parent;std::array<double,3> point;std::array<double,2> direction;double scale,yaw,floor;};',
        f'inline constexpr std::array<Placement,{len(placements)}> placements{{{{']
    for p in placements:
        ship=p['wmo_file_data_id'] in (307812,307818);point=p['local_xyz'] if ship else p['world_xyz']
        floor=p.get('source_floor_local_z' if ship else 'source_floor_world_z')
        lines.append('{"%s","%s","%s",%d,%s,%s,%.9f,%.9f,%.9f},'%(p['id'],p['asset'],p['family'],p['wmo_file_data_id'],vec(point),vec(p.get('direction_source_xy',[0,0])),p['native_instance_scale'],p.get('local_native_yaw',0),floor if floor is not None else -10000))
    lines+=['}};','}'];output.with_suffix('.hpp').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    records=[{'id':'fidelity.20261118b.'+p['id'],'kind':'fidelity-control','title':p['asset']+' / '+p['id'],'build':'12.1.5.70783',
        'edition_tags':['retail'],'source_ids':p['source_ids'],'copyright_sensitive':True,'distribution_review_required':True,
        'control':p,'summary':'Selected pinned furnishing anchor. A native independent recipe uses measured bounds; retained source pose is separate from any required native floor correction.',
        'confidence':'high authored pose; visibility and collision qualified'} for p in placements]
    records += [{'id':'fidelity.20261118b.furnishing-model.'+str(m['file_data_id']),'kind':'fidelity-control','title':m['name']+' furnishing envelope',
        'build':'12.1.5.70783','edition_tags':['retail'],'source_ids':m['source_ids'],'copyright_sensitive':True,'distribution_review_required':True,
        'control':m,'confidence':'high static envelope; topology, animation and texture alpha are not cloned'} for m in models]
    save(a.archive/'data/detail-furnishings-20261118b.json',{'schema_version':1,'records':records,'inputs_sha256':hashes})
    print(json.dumps({'models':len(models),'placements':len(placements),'families':dict(collections.Counter(p['family'] for p in placements)),'omitted_tilts':len(omitted)}))

if __name__=='__main__':main()
