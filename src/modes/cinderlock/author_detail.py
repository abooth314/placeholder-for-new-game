"""Procedural detail from bounded numeric fits, independent of source topology."""
from pathlib import Path
import json
import math

HERE=Path(__file__).resolve().parent

def local_fit(origin, target, yaw, radius=1024.):
    def dot(a,b):return -a[0]*b[0]+sum(x*y for x,y in zip(a[1:],b[1:]))
    def point(v):
        e,n,h=[x/radius for x in v];ce,ch=math.cosh(e),math.cosh(h)
        return (ce*math.cosh(n)*ch,math.sinh(e)*ch,math.sinh(h),ce*math.sinh(n)*ch)
    p,q=point(origin),point(target);c=max(1.,-dot(p,q));f=radius*math.acosh(c)/math.sqrt(max(1e-20,c*c-1))
    v=[(y-x*c)*f for x,y in zip(p,q)];ch=math.cosh(origin[2]/radius)
    b=[p[0]/ch,p[1]/ch,0.,p[3]/ch];s=[1+b[0],b[1],0.,b[3]]
    east=[x+y*b[1]/(1+b[0]) for x,y in zip((0.,1.,0.,0.),s)]
    north=[x+y*b[3]/(1+b[0]) for x,y in zip((0.,0.,0.,1.),s)]
    up=(b[0]*p[2],b[1]*p[2],ch,b[3]*p[2]);e,n=dot(v,east),dot(v,north)
    return [e*math.cos(yaw)-n*math.sin(yaw),dot(v,up),e*math.sin(yaw)+n*math.cos(yaw)]

def carved_panel(api):
    """Stepped stone relief, authored here; source pixels are never sampled."""
    box,beam,tri,recipe=[api[k] for k in ('box','beam','tri','recipe')]
    stone=(.40,.335,.215);light=(.50,.43,.28);green=(.17,.28,.225);dark=(.12,.16,.12)
    p=[box((0,4.,.42),(3.25,8.,1.2),stone,solid=True,finish='masonry')]
    for side in (-1,1):
        p += [box((side*1.77,4.,.17),(.38,8.1,1.5),light,solid=True,finish='masonry'),
              tri((side*1.5,0,-.58),(side*2.2,0,.48),(side*1.5,8.,-.58),stone,finish='masonry')]
    for y in (1.2,3.65,6.1):
        p += [box((0,y,-.23),(2.9,2.15,.14),green),box((0,y+.75,-.34),(2.25,.19,.10),dark),
              box((0,y-.74,-.34),(2.25,.16,.10),light)]
        for side in (-1,1):
            x=side*.62
            p += [box((x,y+.33,-.34),(.47,.32,.10),dark),box((x,y+.34,-.41),(.23,.12,.08),green),
                  box((side*.91,y-.13,-.36),(.17,.55,.12),light),
                  beam((side*.90,y-.36,-.38),(side*.32,y-.57,-.38),.085,light),
                  box((side*.20,y-.34,-.39),(.18,.36,.13),dark)]
            # Independent stepped and diagonal incisions vary the repeated
            # motifs; they are not traced source carvings or copied pixels.
            for j in range(3):
                a=(side*(.25+j*.25),y+.68-j*.08,-.42)
                b=(side*(.48+j*.25),y+.63-j*.12,-.42)
                p.append(beam(a,b,.035,light if (j+int(y))%2 else dark))
    p += [box((0,8.05,.07),(4.35,.55,1.8),light,solid=True,finish='masonry'),
          box((0,.18,.07),(4.35,.36,1.8),stone,solid=True,finish='masonry')]
    api['RECIPES'][:]=[r for r in api['RECIPES'] if r['id']!='cinderlock:troll_facade']
    recipe('troll_facade',p,material='stone')
    # The panel already has its coping. Remove the separate old crown, which
    # duplicated the cap and left oversized blocks above the measured frieze.
    api['RECIPES'][:]=[r for r in api['RECIPES'] if r['id']!='cinderlock:troll_crown']

def author(api, rows, native, native_yaw):
    box,beam,recipe=[api[k] for k in ('box','beam','recipe')]
    data=json.loads((HERE/'detail.json').read_text())
    # One continuous support owns the upper terrace. Small independently
    # elevated tile colliders created artificial ledges between adjacent cells.
    c=data['upper_landing'];width=c['width_source']*.9144;depth=c['depth_source']*.9144
    scale=max(1.,width/29.,depth/29.);origin=native(c['world_xyz'])
    e,n,h=origin;yaw=native_yaw(e,n,c['width_bearing_rad']-math.pi/2)
    parts=[];surfaces=[]
    for rectangle in c['rectangles']:
        x,_,z=local_fit(origin,native(rectangle['world_xyz']),yaw);x/=scale;z/=scale
        w=rectangle['width_source']*.9144/scale;d=rectangle['depth_source']*.9144/scale
        parts += [box((x,-.35/scale,z),(w,.7/scale,d),(.39,.335,.23),finish='masonry'),
                  box((x,-.9/scale,z),(w,.4/scale,d),(.39,.335,.23),solid=True,collision_only=True)]
        surfaces.append(dict(center=[x,0,z],size=[w,.1,d]))
    recipe('ruin_landing',parts,material='stone',surfaces=surfaces)
    rows.append(dict(recipe='ruin_landing',point=[e,n,h],yaw=yaw,
                     scale=scale,source_id=c['source_id'],ground=False,roof=False))
    lines=['// Regular source material-0 floor samples; not original triangles.',
           'constexpr std::array troll_floor_cells{']
    lines += ['  std::array{'+f'{int(p[0]/4)}.,{int(p[1]/4)}.,{p[2]:.8f}'+'},' for p in data['troll_floor_samples']]
    lines.append('};')
    api['write_if_changed'](HERE/'detail_floor.inc','\n'.join(lines)+'\n')
    carved_panel(api)
    # Small editable meshes for spars whose broader end is at the ceiling.
    source={r['id']:r for r in api['RECIPES']}
    for variant,base in enumerate(('crystal_1','crystal_3','crystal_5')):
        parts=[]
        for original in source['cinderlock:'+base]['parts']:
            p=json.loads(json.dumps(original))
            if p['primitive']=='cone':
                p['center'][1]=10-p['center'][1]-p['size'][1]
                p['size'][0],p['size'][2]=p['size'][2],p['size'][0]
            else:
                for key in ('center','end','tip'):
                    if key in p:p[key][1]=round(10-p[key][1],4)
            parts.append(p)
        recipe('hanging_crystal_'+str(variant),parts,material='stone')
    for row in rows:
        if row['recipe'].startswith('crystal'):
            # Classification has its own numeric evidence, matched by measured
            # component center rather than assuming connected-component order.
            p=row['point']
            # Existing fit point uses the envelope's XY center and lower Z.
            profile=min(data['crystal_profiles'],key=lambda c:sum((a-b)**2 for a,b in zip(native([*c['center_world_xyz'][:2],c['bounds_world_xyz'][0][2]]),p)))
            delta=sum((a-b)**2 for a,b in zip(native([*profile['center_world_xyz'][:2],profile['bounds_world_xyz'][0][2]]),p))
            if delta<.01 and profile['hanging']:
                old=0 if row['recipe']=='crystal' else int(row['recipe'].split('_')[-1])
                row['recipe']='hanging_crystal_'+str(min(2,old//2))
                row['roof']=True
    # Source material-7 timber assemblies project out of the lower rock. The
    # old material-5 bracket fits are retained as separate internal fixtures.
    for variant,grade in enumerate((-.22,0.,.22)):
        p=[box((0,0,0),(20.,.95,1.05),(.34,.25,.14),finish='boards',rise_x=[grade,grade]),
           box((0,0,0),(20.,abs(grade)*20+.95,1.05),(.34,.25,.14),solid=True,collision_only=True),
           beam((-8.,grade*-8.-2.4,0),(7.,grade*7.,0),.32,(.25,.18,.105),finish='boards')]
        for x in (-8.,7.):
            p += [box((x,grade*x,0),(.32,1.35,1.45),(.23,.30,.24)),
                  box((x,grade*x+.70,0),(.9,.18,1.5),(.48,.39,.22))]
        recipe('rock_anchor_'+str(variant),p,material='wood')
    for c in data['outreach']:
        e,n,h=native(c['world_xyz']);grade=c['grade'];variant=min(range(3),key=lambda i:abs((-.22,0.,.22)[i]-grade))
        rows.append(dict(recipe='rock_anchor_'+str(variant),point=[e,n,h],yaw=native_yaw(e,n,c['bearing_rad']-math.pi/2),
                         scale=c['span_source']*.9144/20,source_id=c['id'],ground=False,roof=False))
    # One bounded recipe per fitted wall plane. All constituent bays have their
    # own measured width and height; procedural boxes and relief replace the
    # source surface independently, without importing triangles or UVs.
    for label in sorted({r['plane'] for r in data['wall_cells']}):
        cells=[r for r in data['wall_cells'] if r['plane']==label]
        points=[native(c['world_xyz']) for c in cells]
        origin=[sum(p[j] for p in points)/len(points) for j in range(3)]
        yaw=native_yaw(origin[0],origin[1],cells[0]['bearing_rad'])
        locals=[local_fit(origin,p,yaw) for p in points]
        scale=max(1.,max(abs(x) for p in locals for x in p)/15.5)
        parts=[]
        def panel_box(point,size,ink,**kw):
            parts.append(box([x/scale for x in point],[x/scale for x in size],ink,**kw))
        for i,(c,p) in enumerate(zip(cells,locals)):
            x,y,z=p;w=c['width_source']*.9144;h=c['height_source']*.9144
            panel_box((x,y+h/2,z+.5),(w,h,1.0),(.39,.325,.21),solid=True,finish='masonry')
            for dy in [k*1.85 for k in range(1,int(h/1.85)+1)]:
                panel_box((x,y+dy,z-.02),(w,.035,.03),(.17,.14,.095))
            band=min(h-.25,8.25)
            panel_box((x,y+band,z-.16),(w+.08,.54,.75),(.42,.35,.22),finish='masonry')
            panel_box((x,y+band,z-.56),(w-.15,.34,.10),(.14,.255,.205))
            for j in range(3):
                cx=x+(j-1)*w/3
                panel_box((cx,y+band,z-.64),(w*.19,.15,.06),(.075,.12,.09))
                panel_box((cx-w*.08,y+band-.075,z-.67),(.08,.21,.07),(.48,.40,.25))
            panel_box((x,y+h-.12,z+.25),(w+.16,.28,1.5),(.49,.415,.27),finish='masonry')
        name='ruin_wall_'+label
        assert len(parts)<=640
        recipe(name,parts,material='stone')
        rows.append(dict(recipe=name,point=origin,yaw=yaw,scale=scale,source_id='masonry-plane.'+label,ground=False,roof=False))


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
