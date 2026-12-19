"""Compile numeric authoring evidence; never import client meshes or textures.

Optional authoring-time input is the separate Battle for Gilneas archive. The
checked-in generated tables are sufficient to build/run without that drive.
"""
import argparse
import collections
import csv
import gzip
import hashlib
import json
import math
import sqlite3
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCALE = .72
STEP = 25 / 6
X0, Y0 = 1120., 1100.
XMIN, XMAX, YMIN, YMAX = 737.5, 1712.5, 650., 1562.5


def native(x, y, z=0):
    return [(Y0-y)*SCALE, (x-X0)*SCALE, z*SCALE]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def category(path):
    p=path.lower()
    for key, value in [('pinetree','pine'),('oaktree','oak'),('pinetrunk','stump'),
        ('bush_green','bush'),('cattails','reeds'),('marshgrass','grass'),
        ('vines','vines'),('rose','bush'),('grassclump','grass'),
        ('townlamp','lamp'),('stonelamp','lamp'),('townfence','fence'),
        ('_fence_','fence'),('town gate','gate'),('towngate','gate'),
        ('stonewall','wall'),('stonemiddle','wall'),('citywall_brick','wall'),
        ('gatewall','gatewall'),('footbridge','footbridge'),
        ('waterwheel','waterwheel'),('windmill','windpump'),('well.m2','well'),
        ('gravestone','grave'),('gravedirt','mound'),('wagon','wagon'),
        ('minecar','minecart'),('traintrack','track'),('coalpile','coal'),
        ('rock','rock'),('rubble','rubble'),('barrel','barrel'),('crate','crate'),
        ('floatingboards','flotsam'),('floatingtree','flotsam'),('floatingcoffin','flotsam'),
        ('barricade','barricade'),('guardcheck','shed'),('shed','shed'),('stable','shed'),
        ('rowboat','rowboat'),('bottle','bottle'),('candle','candle'),('lantern','lantern'),
        ('chair','chair'),('bench','bench'),('table','table'),('cage','cage'),
        ('gibbet','gibbet'),('sign','sign'),('paper','paper'),('wheel','wheel'),
        ('trough','trough'),('keg','barrel'),('cauldron','cauldron'),('waterfall','waterfall'),
        ('rainbow','rainbow')]:
        if key in p: return value
    return None


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--archive',type=Path,default=Path(r'D:\Battleground Research\Battle for Gilneas'))
    args=parser.parse_args();root=args.archive;client=root/'evidence/client'
    chunks=list(csv.DictReader(open(client/'retail-70783-chunks.csv',newline='')))
    raw=gzip.decompress((client/'retail-70783-heights.f32.gz').read_bytes())
    values=struct.unpack('<'+str(len(raw)//4)+'f',raw)
    grid={}
    center_grid={}
    for i,r in enumerate(chunks):
        xx,yy=round(float(r['x_north'])/STEP),round(float(r['y_west'])/STEP)
        for row in range(9):
            for col in range(9):
                grid[xx-row,yy-col]=values[i*145+row*17+col]
        for row in range(8):
            for col in range(8):center_grid[xx-row-1,yy-col-1]=values[i*145+row*17+9+col]

    def height(x,y):
        ix,iy=math.floor(x/STEP),math.floor(y/STEP);tx=x/STEP-ix;ty=y/STEP-iy
        a=grid[ix,iy]*(1-tx)+grid[ix+1,iy]*tx
        b=grid[ix,iy+1]*(1-tx)+grid[ix+1,iy+1]*tx
        return a*(1-ty)+b*ty

    plan=json.load(open(HERE/'reconstruction.json'))
    lines=['// Measured station elevations on curated source road traces.','constexpr Road roads[]={']
    for road in plan['roads_source']:
        for a,b in zip(road,road[1:]):
            pa,pb=native(*a),native(*b)
            lines.append('{'+f'{{{pa[0]:.6f},{pa[1]:.6f}}},{{{pb[0]:.6f},{pb[1]:.6f}}},{height(*a)*SCALE:.6f},{height(*b)*SCALE:.6f}'+'},')
    lines+=['};','constexpr Site perimeter[]={']
    lines+=['{'+f'{native(*p)[0]:.6f},{native(*p)[1]:.6f}'+'},' for p in plan['perimeter_source']]
    lines+=['};']
    (HERE/'routes.inc').write_text('\n'.join(lines)+'\n')

    # The five archived portals establish this loop. Room outlines and flat
    # native floors are authored adaptations, rather than imported WMO faces.
    angle=math.radians(314.5)
    def mine_point(x,y):
        return native(1284.29069-math.cos(angle)*x+math.sin(angle)*y,
                      872.08366-math.sin(angle)*x-math.cos(angle)*y)
    local=[(-15,6.9),(-55,-6),(-86.16,-22),(-128,-42),(-132.23,4.53),(-115,78),(-166.4,51.9),(-195,57),(-164.18,11.66),(-128,-42)]
    cave=['// Source model 313786 portal-aligned loop; native flat-floor adaptation.', 'inline constexpr Site mine_stations[]={']
    cave += ['{'+f'{mine_point(*p)[0]:.6f},{mine_point(*p)[1]:.6f}'+'},' for p in local]
    cave += ['};','inline constexpr Site mine_rooms[]={']
    cave += ['{'+f'{mine_point(*p)[0]:.6f},{mine_point(*p)[1]:.6f}'+'},' for p in [(-115,78),(-195,57),(-128,-42)]]
    cave += ['};']
    (HERE/'mine_layout.inc').write_text('\n'.join(cave)+'\n')

    # Curated section stations measured from the archived WMO nine-view and
    # numeric local bounds. They describe a silhouette, never client triangles.
    wall=plan['wall_source'];angle=math.radians(wall['rotation_y_degrees'])
    def wall_point(x,y):
        return native(wall['origin'][0]-math.cos(angle)*x+math.sin(angle)*y,
                      wall['origin'][1]-math.sin(angle)*x-math.cos(angle)*y)
    lines=['// WMO 457667: authored curtain crest stations, local XY/Z measurements.',
           'constexpr WallStation wall_stations[]={']
    for x,y,z in wall['curtain_stations_local']:
        e,n,_=wall_point(x,y)
        lines.append('{'+f'{{{e:.6f},{n:.6f}}},{(wall["origin"][2]+z)*SCALE:.6f}'+'},')
    lines+=['};','constexpr WallStation wall_towers[]={']
    for x,y,z in wall['tower_stations_local']:
        e,n,_=wall_point(x,y)
        lines.append('{'+f'{{{e:.6f},{n:.6f}}},{(wall["origin"][2]+z)*SCALE:.6f}'+'},')
    lines+=['};']
    (HERE/'wall_layout.inc').write_text('\n'.join(lines)+'\n')

    water={}
    for r in csv.DictReader(open(client/'retail-70783-liquid.csv',newline='')):
        # File mask bits are the layer's own width, rather than a full 8x8.
        chunk=next((c for c in chunks if all(c[k]==r[k] for k in ['tile_col','tile_row','chunk_col','chunk_row'])),None)
        if not chunk: continue
        xx,yy=round(float(chunk['x_north'])/STEP),round(float(chunk['y_west'])/STEP)
        w,h=int(r['width']),int(r['height']);mask=int(r['mask_hex'],16)
        co,ro=int(r['col_offset']),int(r['row_offset'])
        level=(float(r['min_surface_z'])+float(r['max_surface_z']))*.5
        for row in range(h):
            for col in range(w):
                if mask & (1 << (row*w+col)):
                    water[xx-ro-row-1,yy-co-col-1]=(int(r['liquid_type']),level)

    def blocks(data):
        offset=0
        while offset<len(data):
            tag,size=struct.unpack_from('<4sI',data,offset);offset+=8
            yield tag[::-1].decode('ascii'),data[offset:offset+size]
            offset+=size
    water_corners={};formats=collections.Counter();raw_inputs=[];liquid_extrema=[]
    boundary=json.load(open(client/'retail-70783-boundaries.json'))
    for tile in boundary['tile_slots']:
        raw_path=client/'raw/12.1.5.70783'/f"{tile['adt_file_ids'][0]}.bin"
        raw_inputs.append({'path':raw_path.relative_to(root).as_posix(),'sha256':sha(raw_path)})
        mh2o=dict(blocks(raw_path.read_bytes())).get('MH2O')
        if mh2o is None:continue
        instances=[];offsets=set()
        for index in range(256):
            off,count,attributes=struct.unpack_from('<III',mh2o,index*12)
            offsets.update(v for v in [off,attributes] if v)
            for layer in range(count):
                row=list(struct.unpack_from('<HHff4BII',mh2o,off+layer*24))
                if row[1]<=41:row[4:8]=[0,0,8,8]
                offsets.update(v for v in row[8:10] if v)
                instances.append((index,row))
        offsets=sorted(offsets)+[len(mh2o)]
        for index,(kind,obj,low,high,co,ro,w,h,bitmap,vertex) in instances:
            count=(w+1)*(h+1);heights=[(low+high)*.5]*count
            if vertex:
                size=next(v for v in offsets if v>vertex)-vertex
                stride=size/count;formats[str(stride)]+=1
                if kind==5:
                    assert stride in (5,8,9),('unknown freshwater vertex format',stride)
                    heights=list(struct.unpack_from('<'+str(count)+'f',mh2o,vertex))
                    assert all(math.isfinite(v) for v in heights)
            mask=int.from_bytes(mh2o[bitmap:bitmap+(w*h+7)//8],'little') if bitmap else (1<<(w*h))-1
            xx=round((17066.666666666668-tile['tile_row']*533.3333333333334-(index//16)*33.333333333333336)/STEP)
            yy=round((17066.666666666668-tile['tile_col']*533.3333333333334-(index%16)*33.333333333333336)/STEP)
            for r in range(h):
                for c in range(w):
                    if not mask&(1<<(r*w+c)):continue
                    key=(xx-ro-r-1,yy-co-c-1)
                    corners=[heights[(r+1)*(w+1)+c],heights[(r+1)*(w+1)+c+1],heights[r*(w+1)+c],heights[r*(w+1)+c+1]]
                    water_corners[key]=corners
                    if kind==5 and (min(corners)<low-.02 or max(corners)>high+.02):
                        liquid_extrema.append({'file':raw_path.name,'chunk':index,'cell':[r,c],'header':[low,high],'actual_corners':corners})

    # Grid runs eastward (source Y decreases) and northward (source X grows).
    cols=round((YMAX-YMIN)/STEP)+1;rows=round((XMAX-XMIN)/STEP)+1
    terrain=[];centers=[];liquids=[];regions=[];corners=[]
    for row in range(rows):
        x=XMIN+row*STEP
        ht=[];hc=[];wl=[];wr=[];wc=[]
        for col in range(cols):
            y=YMAX-col*STEP
            ht.append(round(height(x,y)*SCALE*20))
            cell=(math.floor(x/STEP+.5),math.floor(y/STEP-.5))
            hc.append(round(center_grid.get(cell,height(x+STEP*.5,y-STEP*.5))*SCALE*20))
            kind,level=water.get(cell,(0,0))
            wl.append(round(level*SCALE*100));wr.append(1 if kind==2 else 2 if kind else 0)
            wc.append([round(v*SCALE*100) for v in water_corners.get(cell,[level]*4)])
        terrain.append(ht);centers.append(hc);liquids.append(wl);regions.append(wr);corners.append(wc)
    inc=['// Generated numeric terrain/water controls. See survey.json; no client mesh.','namespace survey {',
         f'inline constexpr int columns={cols}, rows={rows};',
         f'inline constexpr double west={(Y0-YMAX)*SCALE:.9f}, south={(XMIN-X0)*SCALE:.9f}, spacing={STEP*SCALE:.9f};']
    for typ,name,data in [('std::int16_t','heights',terrain),('std::int16_t','height_centers',centers),('std::uint8_t','water_regions',regions)]:
        inc += [f'inline constexpr {typ} {name}[rows][columns]={{']
        inc += ['{'+','.join(map(str,r))+'},' for r in data];inc+=['};']
    inc+=['inline constexpr std::int16_t water_corners[rows][columns][4]={']
    inc+=['{'+','.join('{'+','.join(map(str,v))+'}' for v in row)+'},' for row in corners];inc+=['};']
    inc+=['} // namespace survey']
    (HERE/'survey.inc').write_text('\n'.join(inc)+'\n')

    records=[];native_placements=[];omitted=[]
    for r in csv.DictReader(open(client/'retail-70783-placements.csv',newline='')):
        x,y,z=map(float,[r['x_north'],r['y_west'],r['z_up']]);p=native(x,y,z)
        ref='placement.70783-'+r['placement_id']
        cat=category(r['source_path'])
        cat={195676:'ripples',304366:'lamp_short',464017:'fence_short',464014:'fence_rail',464015:'fence_long',305385:'mailbox',304345:'stable_short',304422:'stable_long'}.get(int(r['file_data_id']),cat)
        status='authored' if r['kind']=='m2' and cat else 'major-assembly' if r['kind']=='wmo' else 'unrecreated-effect-or-helper'
        if 'collision' in r['source_path'].lower():status='external-collision-evidence';cat=None
        record={'id':ref,'kind':r['kind'],'source_path':r['source_path'],'file_data_id':int(r['file_data_id']),
                'source_xyz':[x,y,z],'native_enh':p,'source_scale':float(r['scale']),
                'source_yaw_deg':float(r['rotation_adt_y_deg']),'recipe_family':cat,'status':status,
                'copyright_sensitive':True,'distribution_review_required':True}
        records.append(record)
        if status=='authored' and XMIN<=x<=XMAX and YMIN<=y<=YMAX:
            # Source Y-local -> native east, source -X-local -> native north.
            angle=math.radians(float(r['rotation_adt_y_deg']))
            name=r['source_path'].split('/')[-1].split('.')[0].replace('_',' ')
            size=float(r['scale'])*SCALE
            normalization=1.8 if cat=='pine' else 2. if cat=='waterwheel' else 4.4 if cat=='waterfall' else 4. if cat=='ripples' else 25/6 if cat=='rainbow' else 1.
            if cat=='coal':size*=.4 if 'small' in r['source_path'] else .65 if 'medium' in r['source_path'] else 1.
            size*=normalization
            pose=list(p)
            if cat=='rainbow':
                offset=-51.289925*float(r['scale']);angle_source=math.radians(float(r['rotation_adt_y_deg']))
                pose=native(x+math.sin(angle_source)*offset,y-math.cos(angle_source)*offset,z+1.30548*float(r['scale']))
            record['native_recipe_origin']=pose;record['native_recipe_scale']=size;record['recipe_normalization']=normalization
            native_placements.append(f'{{"{cat}","{name}","{ref}",{{{pose[0]:.5f},{pose[1]:.5f}}},{pose[2]:.5f},{angle:.8f},{size:.6f}}},')
        else:omitted.append({'id':ref,'reason':status if status!='authored' else 'outside-render-extent'})
    (HERE/'reference_placements.inc').write_text('// Generated from build 70783 numeric placement records.\n'+ '\n'.join(native_placements)+'\n')
    source_files=['retail-70783-chunks.csv','retail-70783-heights.f32.gz','retail-70783-liquid.csv','retail-70783-placements.csv']
    fixture_measurements=json.load(open(root/'data/fixtures.json'))
    fixture_measurements += [r for r in json.load(open(root/'data/fixtures-fidelity-20261118.json')) if r['file_data_id'] not in {f['file_data_id'] for f in fixture_measurements}]
    model_measurements=[r for r in json.load(open(root/'data/models.json')) if r['build']=='12.1.5.70783']
    with sqlite3.connect((root/'data/spatial.sqlite').as_uri()+'?mode=ro',uri=True) as db:
        attachments=[]
        for id,parent,model,index,file,path,x,y,z,payload in db.execute(
            'SELECT id,parent_placement_id,model_file_data_id,doodad_index,file_data_id,source_path,x,y,z,payload FROM attachments WHERE build=? ORDER BY id',('12.1.5.70783',)):
            detail=json.loads(payload)
            attachments.append(dict(id=id,parent_placement_id=parent,model_file_data_id=model,doodad_index=index,
                file_data_id=file,source_path=path,source_xyz=[x,y,z],native_enh=native(x,y,z),
                local_xyz=detail['local_xyz'],local_rotation_xyzw=detail['local_rotation_xyzw'],source_scale=detail['scale'],
                selection=detail['selection'],status='reference-only; native interior furnishings are pattern recreations, not attachment-exact',
                copyright_sensitive=True,distribution_review_required=True))
    receipt={'schema':1,'id':'survey.gilneas-70783','build':'12.1.5.70783','map':761,
        'transform':json.load(open(HERE/'reconstruction.json'))['transform'],
        'source_files':[{'path':'evidence/client/'+n,'sha256':sha(client/n)} for n in source_files]+raw_inputs+
            [{'path':n,'sha256':sha(root/n)} for n in ['data/spatial.sqlite','evidence/models/12.1.5.70783/457667.npz']],
        'geometry_pins':[{'path':str(p.relative_to(root)),'sha256':sha(p)} for p in client.glob('retail-*-chunks.csv')],
        'grid':{'columns':cols,'rows':rows,'native_spacing_m':STEP*SCALE,'height_quantization_m':.05,
                'height_interpolation':'continuous four-triangle fans using every outer and cell-center ADT sample in the selected extent',
                'water':'MH2O active cell masks and all four per-cell height vertices; bilinear native water-surface field, 0.01m quantization',
                'source_liquid_block_bytes_per_vertex':dict(formats),
                'liquid_vertex_bounds_note':'Actual active-cell vertices are retained even when outside the chunk header min/max; see liquid_vertex_header_differences'},
        'liquid_vertex_header_differences':liquid_extrema,
        'fixture_measurements':fixture_measurements,
        'model_measurements':[{k:r[k] for k in ['id','file_data_id','bounds_local','size_xyz_local','bounds_excluding_antiportal_local','size_excluding_antiportal_local','portal_count','group_count'] if k in r} for r in model_measurements],
        'native_placement_count':len(native_placements),'family_counts':dict(collections.Counter(r['recipe_family'] for r in records if r['status']=='authored')),
        'placements':records,'non_direct_placements':omitted,'selected_attachments':attachments,
        'copyright_sensitive':True,'distribution_review_required':True}
    (HERE/'survey.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps(dict(build=receipt['build'],grid=receipt['grid'],native_placement_count=len(native_placements),source_placements=len(records),selected_attachments=len(attachments)),indent=2))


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
