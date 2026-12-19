"""Reference-only scalar research; never an input to native art generation.

Reads retained, already approved WMO faces. Writes bounds, section radii and
vertical rays for a qualified procedural comparison, without exporting faces.
"""
import argparse
import csv
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import statistics
import sys
from zipfile import ZipFile


def load(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def section_radii(triangles, origin, rise):
    """Intersect render faces with a world-horizontal plane, then 72 rays.

    These are world-space sections of this particular upright placement, not
    object-local mesh dimensions or permission to walk on a live server.
    """
    segments=[]
    z=origin[2]+rise
    for tri in triangles:
        points=[]
        for a,b in zip(tri,tri[1:]+tri[:1]):
            if (a[2]<=z<b[2]) or (b[2]<=z<a[2]):
                t=(z-a[2])/(b[2]-a[2])
                points.append((a[0]+t*(b[0]-a[0])-origin[0],a[1]+t*(b[1]-a[1])-origin[1]))
        if len(points)==2:segments.append(points)
    radii=[]
    for i in range(72):
        a=i*math.tau/72;u,v=math.cos(a),math.sin(a);hits=[]
        for p,q in segments:
            dx,dy=q[0]-p[0],q[1]-p[1];denom=u*dy-v*dx
            if abs(denom)<1e-10:continue
            t=(p[0]*dy-p[1]*dx)/denom;s=(p[0]*v-p[1]*u)/denom
            if t>0 and -1e-6<=s<=1+1e-6:hits.append(t*.9144)
        if hits:radii.append(max(hits))
    return dict(relative_world_z_source_units=rise,ray_count=len(radii),
                outer_radius_m=dict(min=min(radii),median=statistics.median(radii),max=max(radii)))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--reference-root',required=True,type=Path)
    p.add_argument('--output',required=True,type=Path)
    args=p.parse_args();root=args.reference_root.resolve()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    sys.path.insert(0,str(root))
    spec=importlib.util.spec_from_file_location('gulch_reference_geometry',root/'geometry.py')
    geometry=importlib.util.module_from_spec(spec);spec.loader.exec_module(geometry)
    archive=root/'evidence/client/map-2106-static-geometry.zip'
    media=load(root/'data/media.json')['records']
    source=next(r for r in media if r['path']==archive.relative_to(root).as_posix())
    assert sha(archive)==source['sha256'],'Retained world geometry pin changed'
    placements=root/'evidence/client/retail-70783-placements.csv'
    poses={int(r['placement_id']):r for r in csv.DictReader(placements.open(encoding='utf-8-sig',newline=''))}
    measurements=[]
    with ZipFile(archive) as z:
        catalog=json.loads(z.read('catalog.json'));render=catalog['face_flag_bits']['render_bit']
        for placement_id in [23531879,23556982]:
            pose=poses[placement_id];origin=[float(pose[k]) for k in ['x_north','y_west','z_up']]
            triangles=[];all_points=[];members=[];ray_faces=[]
            for row in catalog['meshes']:
                if int(row['placement_id'])!=placement_id:continue
                payload=z.read(row['member']);assert hashlib.sha256(payload).hexdigest()==row['sha256']
                vertices,faces=geometry.read_mesh(z,row)
                for index,(face,flags) in enumerate(faces):
                    if not flags&render:continue
                    tri=[vertices[i] for i in face];triangles.append(tri);all_points.extend(tri)
                    ray_faces.append((tri,flags,index,row['member']))
                members.append(dict(member=row['member'],sha256=row['sha256']))
            rays=[]
            for dx,dy in [(0,0),(5,0),(-5,0),(0,5),(0,-5),(10,0)]:
                hits=[]
                for tri,flags,index,member in ray_faces:
                    hit=geometry.height_at(origin[0]+dx,origin[1]+dy,*tri)
                    if hit:
                        hits.append(dict(relative_z_source_units=hit[0]-origin[2],slope_degrees=hit[1],
                                         face_flags=flags,face_index=index,member=member))
                rays.append(dict(offset_xy_source_units=[dx,dy],hits=sorted(hits,key=lambda r:r['relative_z_source_units'])))
            bounds=[[min(v[k]-origin[k] for v in all_points) for k in range(3)],
                    [max(v[k]-origin[k] for v in all_points) for k in range(3)]]
            measurements.append(dict(placement_id=placement_id,file_data_id=int(pose['file_data_id']),
                source_origin_xyz=origin,source_scale=float(pose['scale']),
                source_rotation_adt_xyz_degrees=[float(pose[k]) for k in ['rotation_adt_x_deg','rotation_adt_y_deg','rotation_adt_z_deg']],
                source_ground_z=float(pose['ground_z']),render_bounds_world_relative_origin=bounds,
                world_render_height_m=(bounds[1][2]-bounds[0][2])*.9144,members=members,vertical_render_rays=rays,
                horizontal_sections=([section_radii(triangles,origin,rise) for rise in [11,18,26,29.5,31,33]] if placement_id==23531879 else []),
                qualification='Render-marked original faces in this placed world pose. Tilt is retained in the measurement; the native template uses yaw only. These are reference measurements, not live-server collision or access evidence.'))
    report=dict(schema_version=1,build='12.1.5.70783',map_id=2106,measured_date='2026-11-18',
        axes='Source X north, Y west, Z up; native W west, N flag axis, normal height. Horizontal sections use source world Z.',
        input_files=[dict(path=archive.relative_to(root).as_posix(),sha256=sha(archive)),
                     dict(path=placements.relative_to(root).as_posix(),sha256=sha(placements))],
        derivation=dict(script='work/20261118-fidelity/measure_reference_details.py',sha256=sha(Path(__file__)),
                        method='Select render bit, bound referenced vertices, barycentric world-vertical ray/triangle intersections and 72 radial intersections of horizontal triangle/plane segments. Only scalar results are exported.'),
        stump_measurements=measurements,
        native_recipe_correction=dict(recipe='gulch:hollow_trunk',instance_scale=1.8415906,
            before_local_y_bounds=[-1.3,19.827236710386782],after_local_y_bounds=[-3.75,17.377236710386782],
            full_recipe_height_preserved=21.127236710386782,cut_surface_local_y=14.864214,
            qualification='Hand-authored primitive approximation of a shallow cut and thick irregular rim. Same two origins and source/instance scales; yaw-only tilt approximation remains. No original face is an art-generation input.'),
        m2_limit='Retained Legacy M2 collision hulls do not establish Retail visible crown dimensions or byte identity. The accepted footage-based family heights remain estimates; no unapproved Retail M2 files were requested.',
        waterwheel_limit=dict(placement_id=23606202,file_data_id=2400503,
            source_path=poses[23606202]['source_path'],
            source_xyz=[float(poses[23606202][k]) for k in ['x_north','y_west','z_up']],
            adjacent_horde_wmo=2143042,collision_shell=2437244,
            qualification='The separately named M2 is a water effect. No independently identified wheel-body geometry or new liquid/access extent is established.'))
    args.output.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(output=str(args.output),stumps=len(measurements),sha256=sha(args.output)),indent=2))


if __name__=='__main__':main()
