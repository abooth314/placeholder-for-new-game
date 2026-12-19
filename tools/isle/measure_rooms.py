"""Derive numerical room bounds and vertical intersections, never runtime meshes."""
from pathlib import Path
import argparse,hashlib,json,math,struct
from fit_furnishings import chunks,floor_faces
import collections

ROOT=Path(__file__).resolve().parents[2]

def group_mesh(path):
    vertices=[];faces=[]
    for tag,body in chunks(path.read_bytes()):
        if tag!=b'PGOM':continue
        for name,data in chunks(body,68):
            if name==b'TVOM':vertices=list(struct.iter_unpack('<3f',data))
            if name==b'IVOM':faces=list(struct.iter_unpack('<3H',data))
    return vertices,faces

def crossings(vertices,faces,x,y):
    hits=[]
    for ids in faces:
        a,b,c=[vertices[i] for i in ids]
        den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
        if abs(den)<1e-8:continue
        u=((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/den
        v=((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/den
        if min(u,v,1-u-v)>=-1e-6:hits.append(round(u*a[2]+v*b[2]+(1-u-v)*c[2],6))
    return sorted(set(hits))

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    client=a.archive/'evidence/client/build-12.1.5.70783';source=client/'models.json'
    models=json.loads(source.read_text(encoding='utf-8'))['models'];model=next(m for m in models if m['file_data_id']==306811)
    placement=model['placements'][0];angle=math.radians(placement['rotation_adt_y_deg']-180);yaw=-1.6103;rows=[];inputs={}
    def convert(x,y,z):
        n=placement['x_north']+math.cos(angle)*x-math.sin(angle)*y
        w=placement['y_west']+math.sin(angle)*x+math.cos(angle)*y
        de=(-w-260.3)*.22;dn=(n-631.7)*.22
        return [de*math.cos(yaw)-dn*math.sin(yaw),z*.22,de*math.sin(yaw)+dn*math.cos(yaw)]
    def base(name,title):return {'id':'fidelity.20261118b.'+name,'kind':'fidelity-control','title':title,
        'build':'12.1.5.70783','edition_tags':['retail'],'source_ids':['src.client-retail-70783','src.wmo-format'],
        'copyright_sensitive':True,'distribution_review_required':True}
    def bounds(points):return [[round(min(p[k] for p in points),4),round(max(p[k] for p in points),4)] for k in range(3)]
    for group in model['groups'][1:]:
        path=a.archive/f'evidence/client/raw/build-12.1.5.70783/{group["file_data_id"]}.bin';v,_=group_mesh(path)
        inputs[path.relative_to(a.archive).as_posix()]=hashlib.sha256(path.read_bytes()).hexdigest()
        rows.append({**base('docks.'+group['name'],'Docks '+group['name']+' local reconstruction bounds'),
            'group_file_data_id':group['file_data_id'],'native_ship_local_bounds':bounds([convert(*p) for p in v]),
            'derivation':'Source vertices transformed by retained ADT yaw to world coordinates, then projected to the existing recentered native Docks ship frame at uniform .22 scale. Bounds only, never runtime mesh.',
            'confidence':'high static bounds; floor/headroom and accessible circulation remain separate native checks'})
    for portal in model['portals']:
        rows.append({**base('docks.portal.'+str(portal['index']),'Docks portal '+str(portal['index'])),
            'native_ship_local_bounds':bounds([convert(*p) for p in portal['points_local']]),'group_links':portal['group_links'],
            'confidence':'high authored visibility opening; current traversal and native headroom are separate'})
    path=a.archive/'evidence/client/raw/build-12.1.5.70783/318296.bin';v,f=group_mesh(path)
    inputs[path.relative_to(a.archive).as_posix()]=hashlib.sha256(path.read_bytes()).hexdigest()
    for x,y in [(0,0),(30,0),(45,0),(50,0),(55,0),(55,-10),(55,10)]:
        hits=crossings(v,f,x,y)
        rows.append({**base(f'horde-crew.crossing.{x}.{y}',f'Horde gunship vertical source intersections at ({x},{y})'),
            'group_file_data_id':318296,'source_local_xy':[x,y],'source_z_intersections':hits,'scaled_native_y_m':[round(z*.22,6) for z in hits],
            'derivation':'Barycentric vertical intersections against all source group triangles, no runtime vertex copy.',
            'confidence':'high geometric intersection; floor/roof identities cross-checked against nearby selected crew furnishings; no live server indoor-policy proof'})
    inputs['evidence/client/build-12.1.5.70783/models.json']=hashlib.sha256(source.read_bytes()).hexdigest()
    refinery=next(m for m in models if m['file_data_id']==107091);levels=collections.defaultdict(list)
    for group in refinery['groups']:
        path=a.archive/f'evidence/client/raw/build-12.1.5.70783/{group["file_data_id"]}.bin'
        inputs[path.relative_to(a.archive).as_posix()]=hashlib.sha256(path.read_bytes()).hexdigest()
        for triangle in floor_faces(path.read_bytes()):
            if max(p[2] for p in triangle)-min(p[2] for p in triangle)<.05:
                levels[round(sum(p[2] for p in triangle)/3,1)].extend(triangle)
    for level,points in sorted(levels.items()):
        if len(points)<=12:continue
        rows.append({**base('refinery.floor-layer.'+str(level),'Refinery upward floor layer near source Z'+str(level)),
            'source_local_height_bin':level,'native_height_bin_m':level*.22,'vertices_count_for_bounds':len(points),
            'native_local_bounds':bounds([[-p[1]*.22,p[2]*.22,p[0]*.22] for p in points]),
            'confidence':'measured numerical layer envelope; authored native floor rectangles are independent approximations and do not copy source triangles'})
    rows.append({**base('refinery.hut','Refinery hut group and door controls'),
        'source_group':{k:v for k,v in refinery['groups'][0].items() if k in ('file_data_id','bounds_local','indoor')},
        'source_portals':refinery['portals'],
        'confidence':'authored group/visibility portal bounds; native full-size body clearances are adapted'})
    result={'schema_version':1,'records':rows,'inputs_sha256':inputs}
    (a.archive/'data/detail-room-controls-20261118b.json').write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({'records':len(rows),'source_group_hashes':len(inputs)-1,'runtime_vertices_copied':0}))

if __name__=='__main__':main()
