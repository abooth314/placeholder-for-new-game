"""Fit selected numeric WMO attachments into rigid native building frames.

No mesh/texture input. Geometry is an editable family approximation; selected
client sets do not prove current queue visibility or ordinary floor access.
"""
import json,math,re
from pathlib import Path
from author_fit import values
HERE=Path(__file__).resolve().parent
survey=json.loads((HERE/'survey.json').read_text())
placements={r['id'].split('-')[-1]:r for r in survey['placements']}

def family(path):
    p=path.lower()
    for key,value in [('shelf','shelf'),('bed_','bed'),('rug','rug'),('bookstack','books'),
        ('barrel','barrel'),('keg','barrel'),('crate','crate'),('tablelamp','lantern'),
        ('bottle','bottle'),('candle','candle'),('chair','chair'),('bench','bench'),
        ('table_','table'),('paper','paper'),('mug','mug'),('fruitbowl','bowl'),
        ('apple','apple'),('sack','sack'),('coalpile','coal'),('cauldron','cauldron')]:
        if key in p:return value
    return None

def rotate(q,v):
    x,y,z,w=q;vx,vy,vz=v
    t=(2*(y*vz-z*vy),2*(z*vx-x*vz),2*(x*vy-y*vx))
    return [vx+w*t[0]+y*t[2]-z*t[1],vy+w*t[1]+z*t[0]-x*t[2],vz+w*t[2]+x*t[1]-y*t[0]]

buildings=[]
for line in (HERE/'buildings.hpp').read_text().splitlines():
    m=re.search(r'Building\{"([^\"]+)","([^\"]+)","([^\"]+)",from_source\(([^)]*)\),([^,]+),([^,]+),([^,]+),([^,]+),([^,}]+)(?:,([^}]+))?\}',line)
    if not m:continue
    visual,name,ref,xy,h,yaw,w,d,door,body_z=m.groups();x,y=map(float,xy.split(','))
    buildings.append(dict(visual=visual,name=name,reference=ref,source_xy=[x,y],height=eval(h,dict(pi=math.pi,**values())),
        bearing=eval(yaw,{'pi':math.pi}),width=eval(w,values()),depth=eval(d,values()),door=float(door),body_z=eval(body_z or '0',values())))
assert len(buildings)==8
results=[];lines=[]
radius={'shelf':1.9,'bed':2.0,'rug':0.,'books':.18,'barrel':.7,'crate':.65,'lantern':.15,
    'bottle':.12,'candle':.08,'chair':.7,'bench':.75,'table':1.5,'paper':0.,'mug':.09,
    'bowl':.22,'apple':.06,'sack':.45,'coal':1.,'cauldron':.8}

def distance(x,z,a,b):
    dx,dz=b[0]-a[0],b[1]-a[1];t=max(0,min(1,((x-a[0])*dx+(z-a[1])*dz)/(dx*dx+dz*dz)))
    return math.hypot(x-a[0]-t*dx,z-a[1]-t*dz)

for a in survey['selected_attachments']:
    parent=str(a['parent_placement_id']);candidates=[(i,b) for i,b in enumerate(buildings) if parent in b['reference']]
    if not candidates:continue
    fam=family(a['source_path']);row=dict(id=a['id'],parent=parent,family=fam,decision='unrecreated family')
    if not fam:results.append(row);continue
    # Compound has two buildings: pick the room whose fitted source footprint
    # contains the attachment, then retain its physical local coordinates.
    fits=[]
    for index,b in candidates:
        dx=a['source_xyz'][0]-b['source_xy'][0];dy=a['source_xyz'][1]-b['source_xy'][1]
        nx,ny=math.cos(b['bearing']),math.sin(b['bearing'])
        x,z=.72*(-ny*dx+nx*dy),.72*(nx*dx+ny*dy);y=a['source_xyz'][2]*.72-b['height']
        fits.append((max(abs(x)/(b['width']*.5),abs(z-b['body_z'])/(b['depth']*.5)),index,b,x,y,z))
    _,index,b,x,y,z=min(fits,key=lambda t:t[0]);size=a['source_scale']*.72;r=radius[fam]*size
    row.update(building=b['name'],building_index=index,native_local_xyz=[x,y,z],scale=size)
    reason='authored: selected numeric attachment; upright approximate family; rigid native room frame'
    ceiling=3.85 if b['visual'] in ('cottage','house_e') else 7.2
    if abs(x)+r>b['width']*.5-.35 or abs(z-b['body_z'])+r>b['depth']*.5-.35 or y<-.35 or y>ceiling:
        reason='omitted: outside fitted native room envelope or floor'
    elif r and min(distance(x,z,(b['door'],b['depth']*.5+b['body_z']),(b['door'],b['body_z'])),math.hypot(x,z))<r+.9 and y<2.5:
        reason='omitted: native entry and pickup aisle'
    elif index==5 and ((abs(x-values()['house_stair_x'])<r+1.65 and -6<z<8.5) or (abs(x)<r+1.9 and -10<z<-3)) and y<8.4:
        reason='omitted: native gallery stair clearance'
    elif math.hypot(x+(3.3 if b['visual'] in ('cottage','house_e') else 5.8),z-b['body_z']+b['depth']*.5-(.9 if b['visual'] in ('cottage','house_e') else 1.7))<r+1.8 and y<2.5:
        reason='omitted: native structural hearth clearance'
    row['decision']=reason
    if reason.startswith('authored'):
        # Common recipe forward is -source local X. Apply the attachment
        # quaternion and its parent WMO rotation, then resolve in the room.
        v=rotate(a['local_rotation_xyzw'],[-1.,0.,0.]);angle=math.radians(placements[parent]['source_yaw_deg'])
        fx=-math.cos(angle)*v[0]+math.sin(angle)*v[1];fy=-math.sin(angle)*v[0]-math.cos(angle)*v[1]
        nx,ny=math.cos(b['bearing']),math.sin(b['bearing'])
        yaw=math.atan2(-ny*fx+nx*fy,nx*fx+ny*fy)
        # Thin floor dressings rest on the native floor; raised source props
        # keep their measured height rather than floating duplicates.
        y=max(.025,y)
        row['native_local_xyz'][1]=y;row['local_yaw']=yaw
        name=a['source_path'].split('/')[-1].split('.')[0].replace('_',' ')
        row['name']=name
    results.append(row)
# A copied tabletop pose is not a supported native prop if its source carrier
# was omitted or our approximate family has a different height. Do not leave
# floating dishes/fruit/paper behind. Keep their source records and omission.
for r in results:
    if r['family']!='shelf' or not r['decision'].startswith('authored'):continue
    b=buildings[r['building_index']];x,y,z=r['native_local_xyz'];angle=r['local_yaw'];scale=r['scale']
    # The measured shelf is a wall plank with brackets. Some source shelves
    # attach to partitions absent from the simplified native room shell.
    backs=[(x+side*.43*scale*math.sin(angle),z+side*.43*scale*math.cos(angle)) for side in [-1,1]]
    contact=min(min(abs(abs(xx)-b['width']*.5),abs(abs(zz-b['body_z'])-b['depth']*.5)) for xx,zz in backs)
    if contact>.42:r['decision']='omitted: source wall shelf partition not recreated in native room'
    elif y<4.4 and y>1.9 and abs(z-b['body_z'])>b['depth']*.5-.9:
        if any(abs(x-c)<1.8664*scale+1. for c in [-5.2,4.8]):r['decision']='omitted: source wall shelf conflicts with native window aperture'
supports={'table':(.9688,1.1669,[1.065]),'shelf':(1.8664,.413,[.1277]),
          'crate':(.437,.448,[.8224]),'barrel':(.66,.64,[1.2864]),'bed':(1.8,1.444,[.96])}
for r in results:
    if not r['decision'].startswith('authored') or r['family'] not in ('apple','bowl','mug','bottle','candle','paper','books'):continue
    x,y,z=r['native_local_xyz']
    if y<.28:continue
    supported=False
    for c in results:
        if c.get('building_index')!=r['building_index'] or not c['decision'].startswith('authored') or c['family'] not in supports:continue
        cx,cy,cz=c['native_local_xyz'];a=c['local_yaw'];scale=c['scale'];w,d,levels=supports[c['family']]
        dx,dz=x-cx,z-cz;xx=dx*math.cos(a)-dz*math.sin(a);zz=dx*math.sin(a)+dz*math.cos(a)
        if abs(xx)<w*scale+.07 and abs(zz)<d*scale+.07 and min(abs(y-(cy+t*scale)) for t in levels)<.22:
            supported=True;break
    if not supported:r['decision']='omitted: source dressing carrier not reproduced at matching native support height'
for r in results:
    if not r['decision'].startswith('authored'):continue
    x,y,z=r['native_local_xyz']
    lines.append(f'{{{r["building_index"]},"{r["family"]}","{r["name"]}","{r["id"]}",{{{x:.5f},{y:.5f},{z:.5f}}},{r["local_yaw"]:.8f},{r["scale"]:.6f}}},')
(HERE/'furnishings.inc').write_text('// Selected build-70783 numeric attachments; generated by author_furnishings.py.\n'+'\n'.join(lines)+'\n')
receipt=dict(schema=1,build='12.1.5.70783',fitted_count=len(lines),candidates=len(results),
    qualification='Source set selection and numeric pose fit; upright primitive families and native floor/aisle omissions. Not live visibility or exact source mesh parity.',records=results)
(HERE/'furnishings.json').write_text(json.dumps(receipt,indent=2)+'\n')
decisions={r['id']:r['decision'] for r in results}
for a in survey['selected_attachments']:
    if a['id'] in decisions:a['status']=decisions[a['id']]
(HERE/'survey.json').write_text(json.dumps(survey,indent=2)+'\n')
print(len(lines),'room furnishings fitted from',len(results),'selected attachments')

# Ship's two cannon rows independently locate its centerline near source X1431.
# Its main/hold supports differ slightly from the client thresholds; only normal
# height is settled, while measured horizontal positions remain in the ship.
ship_rows=[];ship_lines=[]
for a in survey['selected_attachments']:
    if a['parent_placement_id']!=6034101:continue
    path=a['source_path'].lower();fam='cannon' if 'cannon' in path else 'torch' if 'torch' in path else family(path)
    if fam not in ('cannon','torch','crate','barrel'):continue
    X,Y,Z=a['source_xyz'];x,z=-.72*(X-1430.9),.72*(Y-999.35);y=Z*.72-7.43169*.72
    row=dict(id=a['id'],family=fam,source_local_native=[x,y,z],decision='omitted: outside fitted ship support or access envelope')
    if abs(x)<7.7 and -35<z<35 and -5.5<y<3.:
        if (-7.8<z<7 and abs(x)<3.2) or (z<-14 and abs(x)<2.4):
            row['decision']='omitted: native ship hatch/cabin stair aisle'
        else:
            if -5.5<y<-4.3:y=-4.725
            elif -.3<y<.3:y=.025
            q=rotate(a['local_rotation_xyzw'],[-1.,0.,0.]);fx,fy=-q[0],-q[1]
            yaw=math.atan2(-fx,fy);size=a['source_scale']*.72
            row.update(native_local_xyz=[x,y,z],local_yaw=yaw,scale=size,decision='authored: selected ship attachment; source XY in rigid hull frame, native floor settlement, approximate family')
            name=a['source_path'].split('/')[-1].split('.')[0].replace('_',' ')
            ship_lines.append(f'{{8,"{fam}","{name}","{a["id"]}",{{{x:.5f},{y:.5f},{z:.5f}}},{yaw:.8f},{size:.6f}}},')
    ship_rows.append(row);a['status']=row['decision']
(HERE/'ship_furnishings.inc').write_text('// Selected 70783 ship attachments; native support settlement.\n'+'\n'.join(ship_lines)+'\n')
(HERE/'ship_furnishings.json').write_text(json.dumps(dict(schema=1,build='12.1.5.70783',fitted_count=len(ship_lines),records=ship_rows),indent=2)+'\n')
(HERE/'survey.json').write_text(json.dumps(survey,indent=2)+'\n')
print(len(ship_lines),'ship furnishings fitted from',len(ship_rows),'candidate attachments')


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
