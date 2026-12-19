"""Quantized regular terrain controls and independently authored moss recipes.

Only this optional authoring refresh reads the archive. Build/runtime use the
portable numeric recipe and generated constants; no original topology or pixels.
"""
from pathlib import Path
import argparse,hashlib,json,math,random

HERE=Path(__file__).resolve().parent
ORIGIN=(747.776062,195.43924,319.54398);S=.9144

def write(path,text):
    if not path.exists() or path.read_text()!=text:path.write_text(text)

def refresh(root):
    from PIL import Image
    import numpy as np
    path=root/'data/terrain-flora-controls.json';d=json.loads(path.read_text())
    material_ids=[0,1,2,3,11,12,14,15,18];palette=[]
    textures={0:590106,1:590108,2:590108,3:590108,11:371658,12:591182,14:591184,15:591184,18:590108}
    for material in material_ids:
        p=root/f'evidence/client/raw/12.1.5.70961/{textures[material]}.bin'
        rgb=np.array(Image.open(p).convert('RGB')).reshape(-1,3)
        color=(np.quantile(rgb,.5,axis=0)/255*1.08).clip(0,1).round(6).tolist()
        palette.append(dict(material=material,color=color,finish='Soil' if material==0 else 'Ore' if material==12 else 'Lava' if material in (14,15) else 'Rock'))
    grids=[];depths=[];paints=[];cells=[]
    for g in d['grids']:
        axis=g['axis'];cols=g['columns'];rows=g['rows']
        q=np.array([x if x is not None else np.nan for x in g['depths']]).reshape(rows,cols)
        m=np.asarray(g['materials']).reshape(rows,cols);c=np.asarray(g['cells'],dtype=np.uint8).reshape(rows-1,cols-1)
        if axis==2:
            q=q.T;m=m.T;c=c.T.copy();c=((c&1)<<1)|((c&2)>>1)|(c&12)
            a0=(ORIGIN[1]-g['b0'])*S;b0=(ORIGIN[0]-g['a0'])*S;da=db=-g['step']*S
            values=(q-ORIGIN[2])*S;kind='Height';cols,rows=rows,cols
        elif axis==1:
            a0=(ORIGIN[0]-g['a0'])*S;b0=(g['b0']-ORIGIN[2])*S;da=-g['step']*S;db=g['step']*S
            values=(ORIGIN[1]-q)*S;kind='East'
        else:
            a0=(ORIGIN[1]-g['a0'])*S;b0=(g['b0']-ORIGIN[2])*S;da=-g['step']*S;db=g['step']*S
            values=(ORIGIN[0]-q)*S;kind='North'
        lo=float(np.nanmin(values));span=float(np.nanmax(values)-lo)
        quantum=max(.002,math.ceil(span/32760*1e6)/1e6)
        data=np.rint((values-lo)/quantum);data=np.nan_to_num(data,nan=65535).astype(np.uint16)
        follow=(axis==2 and g['positive'] and g['group']!=1)
        if follow:
            selected=np.isin(m,[0,11,12])&(q>275)&(q<390)&np.isfinite(q)
            data[selected]|=32768
        ground=bool(follow and np.count_nonzero(selected)>np.count_nonzero(np.isfinite(q))*.65)
        sample_offset=len(depths);cell_offset=len(cells)
        depths.extend(data.reshape(-1).tolist());cells.extend(c.reshape(-1).tolist())
        paints.extend([material_ids.index(int(x)) if int(x) in material_ids else 0 for x in m.reshape(-1)])
        grids.append(dict(axis=kind,columns=cols,rows=rows,a0=a0,b0=b0,da=da,db=db,depth_origin=lo,quantum=quantum,
                          sample_offset=sample_offset,cell_offset=cell_offset,
                          positive_normal=bool(g['positive'] if axis==2 else not g['positive']),ground_surface=ground,
                          group=g['group'],pattern_width=4.6,pattern_height=7.8))
    floor_depths=[];floor_tiles=[]
    for tile in d['floor_tiles']:
        floor_tiles.append(dict(x0=tile['x0'],y0=tile['y0'],offset=len(floor_depths)))
        floor_depths += [65535 if z is None else round((z-250.)/.005) for z in tile['heights']]
    flora_path=root/'data/terrain-flora-measurements.json'
    flora=json.loads(flora_path.read_text());profiles=[r for r in flora['records'] if 'moss-profile.' in r['id']]
    recipe=dict(schema=1,build=d['build'],queue=d['queue'],source_ids=d['source_ids'],copyright_sensitive=True,distribution_review_required=True,
        method=d['method'],qualification=d['qualification'],source_inputs=d['inputs'],
        research_input=dict(path='data/terrain-flora-controls.json',sha256=hashlib.sha256(path.read_bytes()).hexdigest()),
        flora_research_input=dict(path='data/terrain-flora-measurements.json',sha256=hashlib.sha256(flora_path.read_bytes()).hexdigest()),
        palette=palette,grids=grids,depths=depths,paint=paints,cells=cells,floor_tiles=floor_tiles,floor_depths=floor_depths,
        moss_profiles=profiles)
    write(HERE/'terrain.json',json.dumps(recipe,separators=(',',':'))+'\n')
    print('Portable terrain',len(grids),'grids,',len(depths),'samples,',len(floor_tiles),'floor tiles')

def arrays():
    d=json.loads((HERE/'terrain.json').read_text());lines=['// Regular depth fields, independent fixed-grid topology. No source mesh/UV/image.']
    def array(name,typ,data):
        lines.append('static const std::array<'+typ+','+str(len(data))+'> '+name+'{')
        for i in range(0,len(data),40):lines.append('  '+','.join(map(str,data[i:i+40]))+',')
        lines.append('};')
    array('surface_depths','std::uint16_t',d['depths']);array('surface_paint','std::uint8_t',d['paint']);array('surface_cells','std::uint8_t',d['cells'])
    lines.append('constexpr std::array surface_palette{')
    for p in d['palette']:lines.append('  TerrainSurfacePaint{{'+','.join(f'{x:.6f}f' for x in p['color'])+'},TerrainSurfaceFinish::'+p['finish']+'},')
    lines.append('};');lines.append('constexpr std::array surface_descriptors{')
    for g in d['grids']:
        values=[g[k] for k in ('a0','b0','da','db','depth_origin','quantum')]
        lines.append('  GridDescriptor{TerrainSurfaceAxis::'+g['axis']+','+str(g['columns'])+','+str(g['rows'])+','+','.join(f'{v:.9f}' for v in values)+','+str(g['sample_offset'])+','+str(g['cell_offset'])+','+str(g['positive_normal']).lower()+','+str(g['ground_surface']).lower()+'},')
    lines.append('};');array('floor_depths','std::uint16_t',d['floor_depths'])
    lines.append('constexpr std::array floor_tiles{')
    for t in d['floor_tiles']:lines.append('  FloorTile{'+f'{t["x0"]},{t["y0"]},{t["offset"]}'+'},')
    lines.append('};')
    tx=[t['x0']//32 for t in d['floor_tiles']];ty=[t['y0']//32 for t in d['floor_tiles']];x0,x1=min(tx),max(tx);y0,y1=min(ty),max(ty)
    index={(t['x0']//32,t['y0']//32):i for i,t in enumerate(d['floor_tiles'])}
    lines.append(f'constexpr int floor_tx0={x0},floor_ty0={y0},floor_nx={x1-x0+1},floor_ny={y1-y0+1};')
    array('floor_lookup','int',[index.get((x,y),-1) for x in range(x0,x1+1) for y in range(y0,y1+1)])
    write(HERE/'terrain_grids.inc','\n'.join(lines)+'\n')

def author_flora(api):
    d=json.loads((HERE/'terrain.json').read_text());beam=api['beam'];tri=api['tri'];recipe=api['recipe']
    # The new surface fields replace the repeated visible rock skins. Retain
    # their native collision backing, and consolidate identical backing variants.
    api['RECIPES'][:]=[r for r in api['RECIPES'] if r['id'] not in {'cinderlock:wall_1','cinderlock:wall_2','cinderlock:wall_3','cinderlock:vault_1','cinderlock:moss'}]
    for r in api['RECIPES']:
        if r['id'] in {'cinderlock:wall_0','cinderlock:vault_0','cinderlock:roof_return'} or r['id'].startswith('cinderlock:underfloor_'):
            r['parts']=[dict(p,collision_only=True) for p in r['parts'] if p.get('solid')]
    for index,profile in enumerate(d['moss_profiles']):
        rng=random.Random(589897+index*13);lo,hi=profile['bounds_local'];height=hi[2]-lo[2];unit=16./height
        xmin,xmax=lo[1]*unit,hi[1]*unit;zmin,zmax=lo[0]*unit,hi[0]*unit
        p=[]
        sections=profile['regular_height_sections']
        def section(y):
            f=y/16.;a=min(len(sections)-2,int(f*(len(sections)-1)));t=f*(len(sections)-1)-a
            center=[sections[a]['center'][j]*(1-t)+sections[a+1]['center'][j]*t for j in range(2)]
            width=[sections[a]['width_xy'][j]*(1-t)+sections[a+1]['width_xy'][j]*t for j in range(2)]
            return center,width
        # Independently authored fine ribbons follow regular height/width
        # envelopes. Many narrow drooping blades form an opaque crown and
        # increasingly open ends rather than fern-like leaflets on wires.
        strands=72
        for i in range(strands):
            x=rng.uniform(-.48,.48);z=rng.uniform(-.48,.48)
            y0=16. if i==0 else rng.uniform(14.,15.96)
            tip=0. if i==0 else (rng.random()**1.6)*(11. if i>36 else 6.)
            color=tuple(c*rng.uniform(.86,1.14) for c in (.27,.40,.32))
            angle=rng.uniform(0.,math.tau);blade_width=rng.uniform(.18,.28)
            points=[]
            for j in range(5):
                t=j/4.;y=y0*(1-t)+tip*t;center,width=section(y)
                points.append(((center[1]+x*width[1])*unit,y,(center[0]+z*width[0])*unit))
            for j in range(4):
                wa=blade_width*(1.-j*.17);wb=blade_width*(1.-(j+1)*.17) if j<3 else .005
                side=(math.cos(angle),0.,math.sin(angle))
                a,b=points[j],points[j+1]
                left=tuple(a[k]-side[k]*wa for k in range(3));right=tuple(a[k]+side[k]*wa for k in range(3))
                end_left=tuple(b[k]-side[k]*wb for k in range(3));end_right=tuple(b[k]+side[k]*wb for k in range(3))
                p += [tri(left,right,end_right,color,finish='filaments'),tri(left,end_right,end_left,color,finish='filaments')]
            if i<40:
                p.append(beam(points[0],points[-1],.008,tuple(c*.78 for c in color)))
        # Four independently lofted upper drapes close the dense crown while
        # the individual ribbons retain the long, open, irregular lower ends.
        for plane in range(4):
            angle=plane*math.pi/4.;edges=[]
            for y in (16.,13.5,10.5,6.):
                center,width=section(y)
                x=center[1]*unit;z=center[0]*unit
                dx=max(.02,width[1]*unit*.43)*math.cos(angle)
                dz=max(.02,width[0]*unit*.43)*math.sin(angle)
                edges.append(((x-dx,y,z-dz),(x+dx,y,z+dz)))
            for a,b in zip(edges,edges[1:]):
                color=(.27,.40,.32)
                p += [tri(a[0],a[1],b[1],color,finish='filaments'),tri(a[0],b[1],b[0],color,finish='filaments')]
        name='moss' if index==0 else 'moss_3'
        recipe(name,p)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--archive',type=Path);args=parser.parse_args()
    if args.archive:refresh(args.archive)
    arrays()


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
