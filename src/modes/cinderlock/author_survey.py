"""Curate numeric Silvershard measurements; never import a finished mesh into the game.

The explicit --archive refresh reads the offline research pin. Generated .inc and
survey.json are portable authoring inputs; neither build nor runtime needs D:.
Only regular-grid heights, masks, positions, dimensions and path controls leave
the archive. Rock, structures and props are authored in author_scenery.py.
"""
from pathlib import Path
import argparse
from collections import deque
import hashlib
import json
import math
import numpy as np

HERE = Path(__file__).resolve().parent
ORIGIN = (747.776062, 195.43924, 319.54398)
SCALE = .9144
X0, Y0, STEP, NX, NY = 460., -24., 4., 201, 183


def native(p):
    return [(ORIGIN[1]-p[1])*SCALE, (ORIGIN[0]-p[0])*SCALE, (p[2]-ORIGIN[2])*SCALE]


def load(root, path):
    return json.loads((root/path).read_text(encoding='utf-8'))


def simplify(points, epsilon=4.):
    if len(points) < 3:
        return points
    a, b = np.array(points[0]), np.array(points[-1])
    p = np.asarray(points)
    delta = b-a
    t = np.clip((p-a)@delta / max(1e-8, delta@delta), 0, 1)
    dist = np.linalg.norm(p-a-t[:, None]*delta, axis=1)
    i = int(dist.argmax())
    if dist[i] <= epsilon:
        return [points[0], points[-1]]
    return simplify(points[:i+1], epsilon)[:-1]+simplify(points[i:], epsilon)


def contours(mask):
    edges = {}
    for i, j in zip(*np.where(mask)):
        for di, dj, a, b in [(-1,0,(i,j),(i,j+1)),(0,1,(i,j+1),(i+1,j+1)),
                              (1,0,(i+1,j+1),(i+1,j)),(0,-1,(i+1,j),(i,j))]:
            ni,nj=i+di,j+dj
            if not (0<=ni<NX and 0<=nj<NY and mask[ni,nj]):
                edges.setdefault(a,[]).append(b)
    result=[]
    while edges:
        first=next(iter(edges)); at=first; loop=[]
        while True:
            loop.append([X0+(at[0]-.5)*STEP,Y0+(at[1]-.5)*STEP])
            if at not in edges:
                break
            nxt=edges[at].pop()
            if not edges[at]: del edges[at]
            at=nxt
            if at==first:
                loop.append(loop[0]);break
        if len(loop)>8:
            # Split the closed loop opposite its first vertex before RDP.
            middle=len(loop)//2
            line=simplify(loop[:middle+1])+simplify(loop[middle:])[1:]
            if len(line)>3:result.append(line)
    return result


def refresh(root):
    groups=load(root,'evidence/client/12.1.5.70961/world-groups.json')
    paths={p['path_id']:p for p in load(root,'data/path-segments.json')['records']}
    routes=load(root,'data/routes.json')['records']
    sites=load(root,'data/sites.json')['records']
    controls=[]
    for r in routes: controls.extend(r['points_world_xyz'])
    controls.extend(s['world_xyz'] for s in sites)
    controls=np.asarray(controls)
    xx,yy=np.meshgrid(X0+np.arange(NX)*STEP,Y0+np.arange(NY)*STEP,indexing='ij')
    xy=np.stack((xx,yy),axis=-1)
    expected=np.zeros((NX,NY))
    for i in range(NX):
        ds=((xy[i,:,None,:]-controls[None,:,:2])**2).sum(axis=2)
        nearest=np.argmin(ds,axis=1)
        expected[i]=controls[nearest,2]
    floor=np.full((NX,NY),np.nan)
    error=np.full((NX,NY),1e6)
    ceiling=np.full((NX,NY),np.nan)
    chosen=np.full((NX,NY),-1,dtype=int)
    inputs=[];lower_sections=[]
    for g in groups:
        src=root/g['geometry_path'];inputs.append({'path':g['geometry_path'],'sha256':hashlib.sha256(src.read_bytes()).hexdigest()})
        if g['title']=='underground':
            mesh=np.load(src);triangles=mesh['vertices'][mesh['faces']];cx,cy=751.3774,190.9706
            for level in [20.950284,*range(35,274,22),273.370625]:
                segments=[]
                for triangle in triangles:
                    hits=[]
                    for edge in range(3):
                        a,b=triangle[edge],triangle[(edge+1)%3];dz=b[2]-a[2]
                        if abs(dz)<1e-9:continue
                        t=(level-a[2])/dz
                        if -1e-6<=t<=1.000001:hits.append(a[:2]+t*(b[:2]-a[:2]))
                    if len(hits)>=2:segments.append((hits[0]-[cx,cy],hits[1]-[cx,cy]))
                radii=[]
                for sector in range(16):
                    a=sector*math.tau/16;direction=(math.cos(a),math.sin(a));values=[]
                    for p,q in segments:
                        v=q-p;den=direction[0]*v[1]-direction[1]*v[0]
                        if abs(den)<1e-9:continue
                        radius=(p[0]*v[1]-p[1]*v[0])/den;t=(p[0]*direction[1]-p[1]*direction[0])/den
                        if radius>=0 and -1e-6<=t<=1.000001:values.append(float(radius))
                    radii.append(max(values) if values else None)
                valid=[i for i,r in enumerate(radii) if r is not None]
                if not valid:continue
                ring=[]
                for i,radius in enumerate(radii):
                    if radius is None:radius=radii[min(valid,key=lambda j:min((j-i)%16,(i-j)%16))]
                    a=i*math.tau/16;ring.append([cx+radius*math.cos(a),cy+radius*math.sin(a),float(level)])
                lower_sections.append(ring)
            continue
        if g['title']=='sky':continue
        d=np.load(src);tri=d['vertices'][d['faces']]
        normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
        normal/=np.maximum(1e-9,np.linalg.norm(normal,axis=1))[:,None]
        flags=d['face_info'][:,0]
        # Rendered floors can have DETAIL flags and no extracted collision bit.
        # They are visual geometry evidence, never proof of server admission.
        candidates=np.where((normal[:,2]>.48)|((normal[:,2]<-.05)&np.isin(d['face_info'][:,1],[1,2,3])))[0]
        for index in candidates:
            a,b,c=tri[index]
            den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
            if abs(den)<1e-9:continue
            lo=np.maximum(0,np.ceil((tri[index,:,:2].min(axis=0)-[X0,Y0])/STEP).astype(int))
            hi=np.minimum([NX-1,NY-1],np.floor((tri[index,:,:2].max(axis=0)-[X0,Y0])/STEP).astype(int))
            if (lo>hi).any():continue
            view=np.s_[lo[0]:hi[0]+1,lo[1]:hi[1]+1]
            x,y=xx[view],yy[view]
            u=((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/den
            v=((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/den
            inside=(u>=-1e-6)&(v>=-1e-6)&(u+v<=1+1e-6)
            z=u*a[2]+v*b[2]+(1-u-v)*c[2]
            if normal[index,2]>.48:
                e=abs(z-expected[view])
                use=inside&(z>275)&(z<385)&(z>expected[view]-35)&(e<error[view])
                floor[view][use]=z[use];error[view][use]=e[use];chosen[view][use]=g['group_index']
            else:
                use=inside&(z>expected[view]+9)&(z<620)&(np.isnan(ceiling[view])|(z<ceiling[view]))
                ceiling[view][use]=z[use]

    liquids=[]
    for q in load(root,'evidence/client/12.1.5.70961/wmo-liquids.json'):
        verts=np.asarray(q['vertices_world_xyz']).reshape(q['y_vertices'],q['x_vertices'],3)
        flags=np.asarray(q['tile_flags']).reshape(q['y_tiles'],q['x_tiles'])
        cells=[]
        raw_cells=0
        for j,i in zip(*np.where(flags&15!=15)):
            corners=verts[j:j+2,i:i+2].reshape(-1,3)
            raw_cells+=1
            # Liquid grids also continue behind the cavern walls. Admit an
            # inferred bottom only beneath a measured floor or rock ceiling.
            mid=corners.mean(axis=0)
            a=int(round((mid[0]-X0)/STEP));b=int(round((mid[1]-Y0)/STEP))
            enclosed=0<=a<NX and 0<=b<NY and (np.isfinite(floor[a,b]) or np.isfinite(ceiling[a,b]))
            if q['liquid_type']!=7 and not enclosed:continue
            cells.append([float(corners[:,0].min()),float(corners[:,1].min()),float(corners[:,2].mean())])
        liquids.append({'id':'liquid.'+q['group_name'],'group':q['group_name'],'type':q['liquid_type'],
                        'source_active_cells':raw_cells,'native_admitted_cells':len(cells),
                        'qualification':'Source masks extend behind dry banks and exterior rock. Native water cells require a measured floor or ceiling footprint; dry sampled banks retain their height.',
                        'tile_size':25/6,'cells_world_xyz':cells})
    wet=np.zeros((NX,NY),bool);water=np.full((NX,NY),-999.)
    for q in liquids:
        if q['type']==7:continue
        for x,y,z in q['cells_world_xyz']:
            i=int(round((x-X0)/STEP));j=int(round((y-Y0)/STEP))
            if 0<=i<NX and 0<=j<NY:
                wet[i,j]=floor[i,j]<z or np.isnan(floor[i,j]);water[i,j]=z
                if np.isnan(floor[i,j]):
                    floor[i,j]=z-10. # Inferred bed where a vertical rock/bottom is not sampled.

    mask=np.isfinite(floor)
    # Reject detached tiny roof/rock ledge islands. They are scenery, not a new floor.
    seen=np.zeros_like(mask)
    for i,j in zip(*np.where(mask)):
        if seen[i,j]:continue
        seen[i,j]=True;q=deque([(i,j)]);component=[]
        while q:
            a,b=q.popleft();component.append((a,b))
            for c,d in ((a-1,b),(a+1,b),(a,b-1),(a,b+1)):
                if 0<=c<NX and 0<=d<NY and mask[c,d] and not seen[c,d]:
                    seen[c,d]=True;q.append((c,d))
        if len(component)<22:
            for a,b in component:mask[a,b]=False;floor[a,b]=np.nan
    outlines=contours(mask)
    # A regular control field, with a deliberately steep closed rock shoulder.
    distance=np.full((NX,NY),999,dtype=int);filled=floor.copy();q=deque()
    for i,j in zip(*np.where(mask)):distance[i,j]=0;q.append((i,j))
    while q:
        i,j=q.popleft()
        for a,b in ((i-1,j),(i+1,j),(i,j-1),(i,j+1)):
            if 0<=a<NX and 0<=b<NY and distance[a,b]>distance[i,j]+1:
                distance[a,b]=distance[i,j]+1;filled[a,b]=filled[i,j];q.append((a,b))
    # Preserve broad slopes while suppressing tiny collision-mesh treads.
    smooth=filled.copy()
    for i in range(1,NX-1):
        for j in range(1,NY-1):
            if mask[i,j] and not wet[i,j]:
                block=filled[i-1:i+2,j-1:j+2]
                smooth[i,j]=.64*filled[i,j]+.36*np.median(block)

    tables=load(root,'data/emulator-sql-tables.json')['tables']
    objects=tables['gameobject']
    gates=[p for p in objects if 212939<=p['id']<=212942]
    props=load(root,'evidence/client/12.1.5.70961/world-props.json')
    # Runtime models use measured positions/bounds, never original vertices or images.
    prop_controls=[]
    for p in props:
        bounds=p.get('reference_render_bounds_world_xyz')
        dims=[bounds[1][i]-bounds[0][i] for i in range(3)] if bounds else [1,1,1]
        prop_controls.append({'id':p['id'],'source_file_id':p['file_data_id'],'family':p['title'],
                              'world_xyz':p['world_xyz'],'native':native(p['world_xyz']),
                              'native_base_height':(bounds[0][2]-ORIGIN[2])*SCALE if bounds else native(p['world_xyz'])[2],
                              'native_top_height':(bounds[1][2]-ORIGIN[2])*SCALE if bounds else native(p['world_xyz'])[2],
                              'dimensions_native':[v*SCALE for v in dims],
                              'scale':p['scale'],'rotation':p['world_rotation_matrix'],'sector':p['sector']})
    info={'schema':1,'build':'12.1.5.70961','edition':'Retail normal 10v10',
          'origin_world_xyz':ORIGIN,'metres_per_source_unit':SCALE,'native_curvature_radius':1024.,
          'transform':'east=(195.43924-Y)*0.9144; chart_v=(747.776062-X)*0.9144; source_north=-chart_v; normal_height=(Z-319.54398)*0.9144',
          'geometry_distinction':'This Fermi chart is an authoring registration, not an isometry. Native ambient and surface lengths are measured separately.',
          'floor_method':'Regular 4-source-unit upward render/collision surface ray samples at the nearest qualified route/site elevation; median tread suppression; nearest floor extension outside the closed footprint. Rock-material downward faces supply ceiling controls. Not copied mesh topology or verified server collision.',
          'grid':{'x0':X0,'y0':Y0,'step':STEP,'nx':NX,'ny':NY,'heights_source_z':np.round(smooth,4).tolist(),
                  'floor_mask':mask.astype(int).tolist(),'ceiling_source_z':np.round(np.nan_to_num(ceiling,nan=480.),4).tolist()},
          'outlines_source_xy':outlines,'underfloor_sections_source':lower_sections,
          'underfloor_method':'Horizontal source triangle-plane intersections sampled by sixteen regular radial rays at thirteen heights. Farthest positive hit is the outer envelope; missing rays at the lowest extremity use the nearest measured azimuth. Original topology is not exported. The procedural loft closes unseen internal voids and is not a player-access claim.',
          'liquids':liquids,'sites':sites,'routes':routes,
          'paths':[paths[k] for k in sorted(paths)],'gates':gates,'chairs':[p for p in objects if 212298<=p['id']<=212315],
          'dynamic_objects':objects,
          'archive_corrections':['The SQL contains 18 chairs, four pickups, four depots and four gates. The archive prose count of 26 chairs includes the pickup/depot rows; the SQL comments and template IDs distinguish them.'],
          'props':prop_controls,'inputs':inputs,
          'uncertainties':['Waypoint chains are a pinned public recreation, not observed Blizzard splines.',
                           'Floor sampling and native clearance are reconstructed admission, not current server traversal.',
                           'Unseen basin bottoms use a ten-source-unit inferred bed, marked separately from surveyed hits.',
                           'Curvature changes transverse lengths, support plane orientation and long sightlines.']}
    (HERE/'survey.json').write_text(json.dumps(info,separators=(',',':'))+'\n',encoding='utf-8')
    return info


def emit(info):
    def f(v):return f'{v:.5f}'
    def node(p):return '{'+','.join(f(v) for v in native(p))+'}'
    lines=['// Generated numeric authoring controls by author_survey.py. No source mesh topology.',
           'namespace survey {',
           'struct Wall { Point a, b; };','struct Liquid { double east, north, height, width; int kind; };',
           f'inline constexpr int nx={NX}, ny={NY};',f'inline constexpr double x0={X0}, y0={Y0}, step={STEP};']
    for name,data,typ in [('floor_z',info['grid']['heights_source_z'],'float'),
                          ('floor_mask',info['grid']['floor_mask'],'unsigned char'),
                          ('ceiling_z',info['grid']['ceiling_source_z'],'float')]:
        flat=np.array(data).reshape(-1)
        values=[str(int(v)) if typ=='unsigned char' else f'{float(v):.4f}f' for v in flat]
        lines.append(f'inline constexpr std::array<{typ}, nx*ny> {name}{{{{')
        lines+=['  '+','.join(values[i:i+18])+',' for i in range(0,len(values),18)]
        lines.append('}};')
    paths={p['path_id']:p['points_world_xyz'] for p in info['paths']}
    routes={p['id']:p for p in info['routes']}
    shared={
        'north_stem':[routes['route.north-west']['spawn_world_xyz']]+paths[6014002],
        'north_west':[paths[6014002][-1]]+paths[6014005]+paths[6014006],
        'north_east':[paths[6014002][-1]]+paths[6014003]+paths[6014004],
        'east_stem':[routes['route.east-south']['spawn_world_xyz']]+paths[6014007],
        'east_south':[paths[6014007][-1]]+paths[6014008]+paths[6014009],
        'east_north':[paths[6014007][-1]]+paths[6014010]+paths[6014011],
        'south':routes['route.south']['points_world_xyz'],
        'overhead_0':paths[6037900],'overhead_1':paths[6037901],'overhead_2':paths[6037902]}
    for name,points in shared.items():
        # Remove repeated spawn coordinates.
        points=[p for i,p in enumerate(points) if not i or math.dist(p,points[i-1])>1e-5]
        lines.append(f'inline constexpr std::array<Point,{len(points)}> {name}{{{{')
        lines.extend('  '+node(p)+',' for p in points);lines.append('}};')
    rings=info.get('underfloor_sections_source',[])
    lines.append(f'inline constexpr std::array<std::array<Point,16>,{len(rings)}> underfloor{{{{')
    for ring in rings:lines.append('  {{'+','.join(node(p) for p in ring)+'}},')
    lines.append('}};')
    walls=[]
    for outline in info['outlines_source_xy']:
        for a,b in zip(outline,outline[1:]):
            def z(p):
                i=min(NX-1,max(0,int(round((p[0]-X0)/STEP))))
                j=min(NY-1,max(0,int(round((p[1]-Y0)/STEP))))
                return info['grid']['heights_source_z'][i][j]
            walls.append(([*a,z(a)],[*b,z(b)]))
    lines.append(f'inline constexpr std::array<Wall,{len(walls)}> walls{{{{')
    lines.extend('  {'+node(a)+','+node(b)+'},' for a,b in walls);lines.append('}};')
    liquid_cells=[]
    for q in info['liquids']:
        for x,y,z in q['cells_world_xyz']:
            e,n,h=native([x,y,z]);w=q['tile_size']*SCALE;n-=w
            liquid_cells.append([e,n,h,w,q['type']])
    lines.append(f'inline constexpr std::array<Liquid,{len(liquid_cells)}> liquids{{{{')
    lines.extend('  {'+','.join(f(v) for v in p[:4])+','+str(p[4])+'},' for p in liquid_cells);lines.append('}};')
    lines.append('} // namespace survey')
    output='\n'.join(lines)+'\n';target=HERE/'survey.inc'
    if not target.exists() or target.read_text(encoding='utf-8')!=output:target.write_text(output,encoding='utf-8')
    print(json.dumps({'floor_samples':int(np.asarray(info['grid']['floor_mask']).sum()),'wall_edges':len(walls),
                      'liquid_cells':len(liquid_cells),'props':len(info['props']),
                      'grid_size':[NX,NY],'portable_bytes':(HERE/'survey.inc').stat().st_size}))


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--archive',type=Path)
    args=parser.parse_args()
    emit(refresh(args.archive) if args.archive else json.loads((HERE/'survey.json').read_text()))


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
