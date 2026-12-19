"""Numerical fixture pose/bounds adaptation for independently authored primitives."""
import math
from collections import Counter

FIT={'bed','bed_plain','weapon_rack','wardrobe','bookcase','broken_barrel','keg','cargo_bundle','rug_rack',
     'church_pew','chandelier','candelabra','candelabra_tipped','rug','painting','cloth_roll'}

def quaternion_matrix(q):
    norm=math.sqrt(sum(v*v for v in q));x,y,z,w=[v/norm for v in q]
    return [[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],
            [2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],
            [2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]]

def posed_bounds(row):
    q=quaternion_matrix(row['local_rotation_xyzw']);lo,hi=row['bounds']
    corners=[[x,y,z] for x in (lo[0],hi[0]) for y in (lo[1],hi[1]) for z in (lo[2],hi[2])]
    points=[[sum(q[i][j]*p[j] for j in range(3))*row['local_scale'] for i in range(3)] for p in corners]
    low=[min(p[i] for p in points) for i in range(3)];high=[max(p[i] for p in points) for i in range(3)]
    center=[(low[i]+high[i])*.5 for i in range(2)]+[low[2]]
    return center,high[2]-low[2],q[2][2]

def recipe_bounds(recipe):
    low=[1.e9]*3;high=[-1.e9]*3
    for p in recipe['parts']:
        c=p['center'];size=p['size'];kind=p['primitive']
        if kind in ('beam','triangle'):
            pts=[p[k] for k in ('center','end','tip') if k in p];r=size[0] if kind=='beam' else 0
            a=[min(q[i] for q in pts)-r for i in range(3)];b=[max(q[i] for q in pts)+r for i in range(3)]
        elif kind=='cone':
            r=max(size[0],size[2]);a=[c[0]-r,c[1],c[2]-r];b=[c[0]+r,c[1]+size[1],c[2]+r]
        else:
            factor=1 if kind in ('ellipsoid','canopy') else .5
            a=[c[i]-size[i]*factor for i in range(3)];b=[c[i]+size[i]*factor for i in range(3)]
        low=[min(low[i],a[i]) for i in range(3)];high=[max(high[i],b[i]) for i in range(3)]
    return low,high

def fit_fixtures(recipes,models,attached,height):
    counts=Counter(r['file_data_id'] for r in attached);refs=[]
    for recipe in recipes:
        family=recipe['id'].split(':')[1]
        if family not in FIT:continue
        choices=[(m['count'],m['model_id'],m['bounds']) for m in models if m['family']==family]
        choices += [(counts[a['file_data_id']],a['file_data_id'],a['bounds']) for a in attached if a['family']==family]
        _,fid,bounds=max(choices,key=lambda c:(c[0],-c[1]));a,b=bounds;dz=b[2]-a[2];base=height(family)
        pose_ref=None
        if family=='candelabra_tipped':
            row=next(r for r in attached if r['family']==family and r['file_data_id']==fid)
            q=quaternion_matrix(row['local_rotation_xyzw']);yaw=math.atan2(q[1][2],q[0][2])
            points=[]
            for x in (a[0],b[0]):
                for y in (a[1],b[1]):
                    for z in (a[2],b[2]):
                        p=[sum(q[i][j]*[x,y,z][j] for j in range(3)) for i in range(3)]
                        points.append([math.cos(yaw)*p[0]+math.sin(yaw)*p[1],-math.sin(yaw)*p[0]+math.cos(yaw)*p[1],p[2]])
            a=[min(p[i] for p in points) for i in range(3)];b=[max(p[i] for p in points) for i in range(3)];dz=b[2]-a[2]
            pose_ref='pose.'+row['id']
        target=[(b[1]-a[1])*base/dz,base,(b[0]-a[0])*base/dz]
        low,high=recipe_bounds(recipe);scale=[target[i]/max(.01,high[i]-low[i]) for i in range(3)]
        origin=[(low[0]+high[0])*.5,low[1],(low[2]+high[2])*.5]
        def point(p):return [round((p[i]-origin[i])*scale[i],6) for i in range(3)]
        for p in recipe['parts']:
            for key in ('center','end','tip'):
                if key in p:p[key]=point(p[key])
            if p['primitive']=='cone':p['size']=[p['size'][0]*min(scale[0],scale[2]),p['size'][1]*scale[1],p['size'][2]*min(scale[0],scale[2])]
            elif p['primitive']=='beam':p['size']=[v*min(scale) for v in p['size']]
            else:p['size']=[p['size'][i]*scale[i] for i in range(3)]
            p['size']=[round(max(.005,v),6) for v in p['size']]
        refs.append({'id':'fit.'+family,'reference_model_id':fid,'reference_ids':['model.m2-'+str(fid)]+([pose_ref] if pose_ref else []),'recipe':recipe['id'],'target_native_local_extent':target,
                     'source_bounds':bounds,'posed_reference':pose_ref,
                     'note':'Procedural fixture footprint normalized to a measured representative. Tipped candelabras align the stem with the measured projected source-up axis. Other family members and remaining non-yaw silhouette remain approximations.'})
    return refs
