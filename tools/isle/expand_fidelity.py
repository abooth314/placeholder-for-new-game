"""Expand the optional research archive with independently derived controls.

Reads retained client records, never installs meshes or textures in the game.
The human-authorized removable archive owns reference media and its search index.
"""
from pathlib import Path
from datetime import datetime,timezone
import argparse,csv,collections,hashlib,json,math,struct

REPO=Path(__file__).resolve().parents[2]
def write(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(value,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
def chunks(raw,start=0):
    while start+8<=len(raw):
        tag,n=struct.unpack_from('<4sI',raw,start)
        yield tag,raw[start+8:start+8+n]
        start+=8+n
def floors(root,fid):
    data=(root/f'{fid}.bin').read_bytes();vertices=[];indices=[]
    for tag,body in chunks(data):
        if tag!=b'PGOM':continue
        for name,part in chunks(body,68):
            if name==b'TVOM':vertices=list(struct.iter_unpack('<3f',part))
            if name==b'IVOM':indices=list(struct.iter_unpack('<3H',part))
    bins=collections.defaultdict(lambda:[0.,[1e9,1e9],[-1e9,-1e9],0])
    for face in indices:
        a,b,c=[vertices[i] for i in face]
        u=[b[k]-a[k] for k in range(3)];v=[c[k]-a[k] for k in range(3)]
        normal=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]]
        length=math.sqrt(sum(x*x for x in normal))
        if length<1e-9 or normal[2]/length<.985:continue
        height=sum(p[2] for p in (a,b,c))/3
        record=bins[round(height*2)/2];record[0]+=length/2;record[3]+=1
        for p in (a,b,c):
            for k in range(2):record[1][k]=min(record[1][k],p[k]);record[2][k]=max(record[2][k],p[k])
    return [{'local_z_source':z,'area_source_sq':round(row[0],3),'bounds_xy_source':[row[1],row[2]],'triangles':row[3]}
            for z,row in sorted(bins.items(),key=lambda item:-item[1][0])[:18]]
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    archive=a.archive;client=archive/'evidence/client/build-12.1.5.70783';source='src.client-retail-70783'
    atlas=json.loads((archive/'data/atlas.json').read_text(encoding='utf-8'))['records']
    models=json.loads((client/'models.json').read_text(encoding='utf-8'))['models']
    vehicles=json.loads((client/'vehicle-models.json').read_text(encoding='utf-8'))['models']
    tables=json.loads((client/'tables.json').read_text(encoding='utf-8'))['tables']
    areas={int(r['ID']):r for r in tables['AreaTable']['rows']}
    terrain=list(csv.DictReader((client/'chunks.csv').open(encoding='utf-8')))
    records=[]
    def add(id,title,**fields):
        records.append(dict(id='fidelity.20261118.'+id,kind='fidelity-control',title=title,build='12.1.5.70783',
            edition_tags=['retail'],source_ids=[source],copyright_sensitive=True,distribution_review_required=True,**fields))
    assignment=next(x for x in tables['UiMapAssignment']['rows'] if x['ID']=='40413')
    add('projection','Map169 north-up projection and independent orientation check',table='UiMapAssignment',row=assignment,
        summary='u=(525-Ywest)/2650 increases east/right. v=(1708.3332519531-Xnorth)/1766.66658401487 increases south/down. Source X is north, Y is west; no faction-order inference is needed.',
        queue_id=30,confidence='high: pinned authored client rows; not a live queue deployment claim')
    water=next(x for x in tables['LiquidType']['rows'] if x['ID']=='1')
    add('liquid-type.1','Central liquid type1 is Water, not a blanket black oil sheet',table='LiquidType',row_id=1,
        row=water,summary='Pinned LiquidType1 is named Water and uses lake/river water textures. Industrial oil fixtures do not establish that every inland liquid cell is opaque black oil.',
        confidence='high for client liquid identity; lighting and local surface contamination remain source-view dependent')
    for area in (4752,4753):
        rows=[r for r in terrain if int(r['area_id'])==area]
        add('area.'+str(area),areas[area]['AreaName_lang']+' terrain identity',table='AreaTable',row_id=area,
            north_range_source=[min(float(r['x_north']) for r in rows),max(float(r['x_north']) for r in rows)],
            west_range_source=[min(float(r['y_west']) for r in rows),max(float(r['y_west']) for r in rows)],
            chunks=len(rows),summary='The named area is resolved independently of the native team array. Horde northern X1100..1400; Alliance southern X200..500.',confidence='high')
    expected=[]
    for site in atlas:
        p=site.get('reference_world_xyz')
        if not p or site.get('kind')!='site':continue
        u=(525-p[1])/2650;v=(1708.3332519531-p[0])/1766.66658401487
        item={'id':site['id'],'label':site['title'],'source_xyz':p,'source_ids':site['source_ids'],
            'paper_uv':[u,v],'native_fermi':[(-p[1]-800)*.22,(p[0]-800)*.22,p[2]*.22],
            'position_role':site.get('position_role','qualified historical spawn; see owning atlas record')}
        expected.append(item)
        add('site.'+site['id'].removeprefix('site.'),site['title']+' projection controls',
            summary=f'Source Xnorth={p[0]}, Ywest={p[1]}, Zup={p[2]}; paper u={u:.6f},v={v:.6f}. Preserve anchor role, not just the site label.',
            control=item,confidence='high for client WMO origins; historical/moderate for graveyards',related_ids=[site['id']])
    spawns=json.loads((archive/'evidence/client/emulation-spawns.json').read_text(encoding='utf-8'))['spawns']
    spawn_controls=[]
    for spawn in spawns:
        if not any(word in spawn['slot'] for word in ('BANNER','SEAFORIUM','TELEPORTER','DEMOLISHER','GLAIVE','CATAPULT','SIEGE_ENGINE','AGMAR','WYRM')):continue
        control={'id':spawn['id'],'slot':spawn['slot'],'entry':spawn['entry'],
            'source_xyz':[spawn['x_north'],spawn['y_west'],spawn['z_up']],
            'source_ids':[spawn['source_id']],'source_line':spawn['source_line'],'team':spawn.get('team')}
        spawn_controls.append(control)
        add('spawn.'+spawn['id'].removeprefix('emulation-spawn.'),spawn['slot']+' position and source binding',
            summary='Qualified historical placement, not current Blizzard server spawn proof. Preserve the faction and object identity with this anchor.',
            control=control,confidence='moderate/historical',related_ids=[spawn['id']])
    placements=list(csv.DictReader((client/'placements.csv').open(encoding='utf-8')))
    for placement in placements:
        if placement['file_data_id']!='308261':continue
        p=[float(placement[k]) for k in ('x_north','y_west','z_up')]
        expected.append({'id':'site.quarry-ship','label':'Quarry icebreaker WMO origin','source_xyz':p,
            'source_ids':[source],'position_role':'WMO origin; distinct from Quarry banner',
            'native_fermi':[(-p[1]-800)*.22,(p[0]-800)*.22,p[2]*.22]})
    for model in models:
        add('wmo.'+str(model['file_data_id']),model['title']+' measured procedural envelope',
            model_file_data_id=model['file_data_id'],bounds_local=model['bounds_local'],
            native_dimensions_width_depth_height=[model['size_xyz_local'][1]*.22,model['size_xyz_local'][0]*.22,model['size_xyz_local'][2]*.22],
            reference_image=model['views_path'],source_group_count=model['group_count'],source_portal_count=model['portal_count'],
            summary='Native replacement plan controls use width=-localY, depth=localX, up=localZ at uniform .22. Mesh envelopes can include empty space. For moving ships, authoring forward is independently verified; do not reuse keep-facing assumptions.',confidence='high: static bounds, not animated collision or traversable headroom')
        if model['file_data_id'] in (307812,307818,307597,307449,116785,107091,306811,310145):
            for group in model['groups']:
                add('group.'+str(group['file_data_id']),model['title']+' / '+group['name']+' horizontal controls',
                    model_file_data_id=model['file_data_id'],group_file_data_id=group['file_data_id'],bounds_local=group['bounds_local'],
                    upward_face_bins=floors(archive/'evidence/client/raw/build-12.1.5.70783',group['file_data_id']),
                    summary='Horizontal upward-face area clusters distinguish broad deck/floor planes from small beams. A bin is a measurement candidate, not an automatic floor or reachable room.',confidence='high measurement; floor interpretation requires source view')
    for model in vehicles:
        add('vehicle.'+str(model['file_data_id']),model['title']+' visual envelope',
            model_file_data_id=model['file_data_id'],source_size_xyz=model['static_mesh_size_xyz_local'],
            reference_image=model['views_path'],summary='Use the body silhouette and actual display scale independently of collision radius; bounds include undeformed animation pieces.',confidence='high: static mesh; animated/runtime scale remains qualified')
    write(archive/'data/fidelity-20261118.json',{'schema_version':1,'generated_utc':datetime.now(timezone.utc).isoformat(),'records':records})
    write(REPO/'docs/isle-of-conquest/placement-source-controls.json',{'schema':1,'source_build':'12.1.5.70783',
        'copyright_sensitive':True,'distribution_review_required':True,'ui_map_assignment':assignment,'queue_id':30,'sites':expected,'historical_spawns':spawn_controls,
        'inputs_sha256':{name:hashlib.sha256((client/name).read_bytes()).hexdigest() for name in ('tables.json','chunks.csv','placements.csv','models.json')}})
    print(json.dumps({'new_controls':len(records),'source_sites':len(expected),'output':'data/fidelity-20261118.json'}))
if __name__=='__main__':main()
