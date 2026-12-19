"""Active legacy attachment families, rebuilt from editable native primitives.

The source room coordinates are fitted to the existing compact native rooms.
Portal and floor supports stay with their authored structures. No source mesh
vertices, materials, recorded audio or inactive furniture sets are imported.
"""
from pathlib import Path
import argparse,collections,json,math
ROOT=Path(__file__).resolve().parents[2]
C=ROOT/'src/modes/coppermere/content'
WOOD=[.29,.21,.13];IRON=[.20,.22,.20];STEEL=[.43,.47,.46];ROPE=[.50,.41,.27]

def part(shape,at,size,color,finish='plain',**extra):
 return dict(primitive=shape,center=at,size=size,color=color,finish=finish,**extra)
def beam(a,b,r,color=WOOD):return part('beam',a,[r,.01,.01],color,'boards',end=b,sides=6)
def fixture_recipes():
 out=[]
 parts=[part('box',[0,.10,0],[.70,.20,.55],WOOD,'boards'),beam([0,.15,0],[0,1.55,0],.055)]
 parts += [part('ellipsoid',[0,1.25,0],[.27,.36,.13],STEEL,'mineral'),
           part('cone',[0,1.51,0],[.17,.24,.11],STEEL,'mineral',sides=8),
           beam([-.30,1.42,0],[.30,1.42,0],.06),
           part('box',[0,1.03,.145],[.32,.42,.025],[.23,.30,.38],'mineral')]
 for side in [-1,1]:
  parts += [part('ellipsoid',[side*.30,1.39,0],[.13,.12,.17],STEEL,'mineral'),
            beam([side*.22,.90,0],[side*.22,.40,0],.07,STEEL)]
 out.append(dict(id='coppermere:armour_stand',parts=parts))
 parts=[beam([-.47,0,.10],[-.47,2.45,0],.075),beam([.47,0,.10],[.47,2.45,0],.075),
        beam([-.58,1.77,0],[.58,1.77,0],.075),beam([-.58,.30,0],[.58,.30,0],.055)]
 for i in range(4):
  x=(i-1.5)*.23
  parts += [beam([x,.20,.12],[x,2.12,.12],.022,STEEL),
            part('box',[x,1.15,.12],[.17,.07,.07],IRON,'mineral')]
 out.append(dict(id='coppermere:weapon_rack',parts=parts))
 parts=[beam([0,0,0],[0,1.35,0],.027,WOOD),part('box',[0,.45,0],[.29,.055,.10],IRON,'mineral'),
        part('box',[0,.98,0],[.055,.75,.025],STEEL,'mineral'),
        part('triangle',[-.028,1.35,0],[.01,.01,.01],STEEL,'mineral',end=[.028,1.35,0],tip=[0,1.52,0])]
 out.append(dict(id='coppermere:wall_weapon',parts=parts))
 out.append(dict(id='coppermere:wall_shield',parts=[part('ellipsoid',[0,.52,0],[.33,.48,.065],IRON,'mineral'),
      part('box',[0,.52,.067],[.055,.72,.018],STEEL,'mineral'),
      part('box',[0,.52,.069],[.49,.055,.019],STEEL,'mineral')]))
 parts=[part('cone',[0,.10,0],[.20,.12,.17],IRON,'mineral',sides=8),
        part('cone',[0,.55,0],[.22,.18,.07],IRON,'mineral',sides=8),
        part('ellipsoid',[0,.36,0],[.14,.22,.14],[.78,.58,.25],'plain',opacity=.35)]
 for x,z in [(-.16,-.16),(-.16,.16),(.16,-.16),(.16,.16)]:parts.append(beam([x,.19,z],[x,.59,z],.025,IRON))
 parts += [beam([0,.69,0],[0,1.22,0],.018,IRON),
           part('flame',[0,.22,0],[.08,.22,.08],[1,.56,.15],motion=6)]
 out.append(dict(id='coppermere:mine_lantern',parts=parts,lights=[dict(center=[0,.37,0],color=[1,.70,.35],radius=7.,intensity=.55,flicker=.12,emitter='lantern')]))
 parts=[beam([-.31,0,0],[-.31,1.63,0],.06),beam([.31,0,0],[.31,1.63,0],.06),beam([-.42,1.52,0],[.42,1.52,0],.08)]
 for i in range(12):
  a,b=2*math.pi*i/12,2*math.pi*(i+1)/12
  parts.append(beam([math.sin(a)*.31,1.1+math.cos(a)*.31,0],[math.sin(b)*.31,1.1+math.cos(b)*.31,0],.035,IRON))
 parts += [beam([0,.02,0],[0,1.1,0],.022,ROPE),part('box',[0,.05,0],[.58,.10,.58],WOOD,'boards')]
 out.append(dict(id='coppermere:mine_pulley',parts=parts))
 parts=[]
 for loop in range(3):
  for i in range(14):
   a,b=2*math.pi*i/14,2*math.pi*(i+1)/14;r=.27+loop*.065
   parts.append(beam([math.sin(a)*r,.03+loop*.025,math.cos(a)*r],[math.sin(b)*r,.03+loop*.025,math.cos(b)*r],.019,ROPE))
 out.append(dict(id='coppermere:rope_coil',parts=parts))
 parts=[part('box',[0,.18,0],[.65,.36,.58],WOOD,'boards')]
 for side in [-1,1]:
  parts += [beam([side*.40,0,-.36],[0,1.30,0],.018,ROPE),beam([side*.40,0,.36],[0,1.30,0],.018,ROPE)]
 for x in [-.32,-.12,.12,.32]:parts.append(beam([x,0,-.38],[x,.01,.38],.015,ROPE))
 out.append(dict(id='coppermere:cargo_sling',parts=parts))
 parts=[part('ellipsoid',[0,.10,0],[.18,.11,.31],[.64,.62,.49],'mineral'),
        part('ellipsoid',[0,.13,-.48],[.13,.13,.14],[.67,.65,.53],'mineral')]
 for side in [-1,1]:
  parts += [beam([side*.11,.09,.13],[side*.20,.06,.52],.027,[.68,.66,.52]),
            beam([side*.20,.06,.52],[side*.24,.05,.82],.025,[.68,.66,.52]),
            beam([side*.16,.10,-.13],[side*.37,.06,-.03],.021,[.68,.66,.52])]
 out.append(dict(id='coppermere:old_bones',parts=parts))
 return out

def write(path,data):path.write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
def main():
 p=argparse.ArgumentParser();p.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Arathi Basin'));p.add_argument('--receipt',type=Path,required=True);a=p.parse_args()
 source=json.loads((a.archive/'documents/fidelity-20261118/active-attachments.json').read_text())['structures']
 rows=[];skips=[]
 for e in source:
  if e['file_data_id'] not in [106732,110761]:continue
  for obj in e['active_attachments']:
   name=obj['name'].rsplit('/',1)[-1];u,v,h=obj['local_xyz'];scale=obj['scale']*.9144
   if name=='blacksmith_smoke.m2':skips.append(dict(parent=e['file_data_id'],index=obj['index'],reason='Particle smoke remains a presentation approximation; no static fixture mesh'));continue
   if 'armorstand' in name:visual='armour_stand'
   elif 'weaponrack' in name:visual='weapon_rack'
   elif any(q in name for q in ['wallshield']):visual='wall_shield'
   elif any(q in name for q in ['axe','mace','spear','wallsword','shovel','pick.']):visual='wall_weapon'
   elif 'lantern' in name:visual='mine_lantern'
   elif 'cargonet' in name:visual='cargo_sling'
   elif any(q in name for q in ['pulley','dredge','minemachine']):visual='mine_pulley'
   elif 'ropecoil' in name:visual='rope_coil'
   elif 'skeleton' in name:visual='old_bones'
   elif 'barrel' in name:visual='barrel';scale*=.65
   elif 'crate' in name or 'boxes' in name:visual='crate';scale*=.72
   elif 'wheelbarrow' in name:visual='wheelbarrow';scale*=.85
   elif 'minecar' in name:visual='mine_cart' if 'gem' in name else 'empty_mine_cart';scale*=.78
   else:raise ValueError('Unmapped active attachment '+name)
   if e['file_data_id']==106732:
    room=0;x=v*.998;z=(u-10.34508)*(12.95/19.70689)+6.47;y=.42+(h-1.75577)*.9144
    # Keep exterior cargo in the open service bay, under the authored eaves.
    if name=='deadminecargonetboxes.m2':y=2.3;scale*=.55
   else:
    group=obj['group_indices'][0]
    g=e['groups'][group];bounds=g['bounds_local']
    un=(u-bounds[0][0])/(bounds[0][1]-bounds[0][0])-.5
    vn=(v-bounds[1][0])/(bounds[1][1]-bounds[1][0])-.5
    room,width,depth={3:(1,11.0,6.0),1:(2,11.0,17.5),0:(4,7.3,10.),4:(5,22.0,19.0)}[group]
    # Placed WMO/portal audit: source +V is native +X in these
    # transported room frames. The earlier minus sign mirrored furnishings.
    x=vn*width;z=un*depth
    baseline=1.0 if group==4 else -.35 if group==1 else .3 if group==3 else -.15
    y=max(.06,(h-baseline)*.9144)
    if 'lantern' in name or 'pulley' in name:y=min(y,5.1)
    if visual in ['mine_cart','empty_mine_cart','wheelbarrow','barrel','crate','old_bones','rope_coil']:y=.06
    if visual=='wall_weapon' and y<1.2:y=.15
    # Fixtures follow room walls while the center route remains open.
    if abs(x)<1.8 and visual not in ['mine_lantern','wall_weapon','rope_coil','old_bones']:
     x=math.copysign(2.1,x or 1.)
   qx,qy,qz,qw=obj['local_rotation_xyzw'];yaw=math.atan2(2*(qw*qz+qx*qy),1-2*(qy*qy+qz*qz))
   labels={'armour_stand':'Armor display','weapon_rack':'Weapon rack','wall_shield':'Wall shield',
           'wall_weapon':'Hanging tool' if e['file_data_id']==110761 else 'Forged weapon',
           'mine_lantern':'Mine lantern','cargo_sling':'Hanging supplies','mine_pulley':'Mine working gear',
           'rope_coil':'Coiled rope','old_bones':'Old bones','barrel':'Storage barrel','crate':'Supply crate',
           'wheelbarrow':'Ore wheelbarrow','mine_cart':'Ore cart','empty_mine_cart':'Empty mine cart'}
   rows.append(dict(room=room,visual=visual,name=labels[visual],source_client_name=name,
       x=x,y=y,z=z,yaw=yaw,scale=min(4.,max(.10,scale)),parent_file_data_id=e['file_data_id'],
       attachment_index=obj['index'],source_file_data_id=obj['file_data_id'],source_local_xyz=obj['local_xyz'],
       adaptation='Source group/portal normalized to compact native room; native clear center and ceiling retained'))
 lines=['// Active source attachment sets only; fitted to the existing compact native rooms.',
        'constexpr InteriorDetail interior_details[]{']
 for r in rows:lines.append('    {"%s", "%s", %d, %.5f, %.5f, %.5f, %.6f, %.5f}, // %d attachment %d / %d'%(r['visual'],r['name'],r['room'],r['x'],r['y'],r['z'],r['yaw'],r['scale'],r['parent_file_data_id'],r['attachment_index'],r['source_file_data_id']))
 lines.append('};');(ROOT/'src/modes/coppermere/interior_placements.inc').write_text('\n'.join(lines)+'\n')
 write(C/'interior_fixtures.json',dict(schema=1,visuals=fixture_recipes()))
 write(a.receipt,dict(build='2.5.6.69546',scope='All active forge/mine attachment identities except particle smoke, fitted to current native room/floor topology; no source geometry imported',
   placements=rows,omissions=skips,counts=dict(collections.Counter(r['visual'] for r in rows))))
 print(len(rows),'active forge/mine fixture recreations;',len(skips),'qualified particle omission')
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
