"""Fit retained numeric scenery origins; procedural templates stay project authored.

No original mesh is read. Source ground deltas separate outdoor objects from
interior stores, whose rooms have an independently adapted native layout.
"""
from __future__ import annotations
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
from source_frame import to_chart,heading,parameters
from author_terrain import write_if_changed

ROOT=Path(__file__).resolve().parents[2]


def profile(path):
    p=path.lower().rsplit('/',1)[-1]
    if p=='8ne_pvp_warsongbg_gazebo01.wmo':return ('moon_gazebo',1.,6.3,True)
    if 'nightelftent' in p:return ('moon_camp_tent',.92,2.9,True)
    if 'orctent01' in p:return ('ember_camp_tent',1.,3.6,True)
    if 'storehouse_crane' in p:return ('crane',1.22,5.0,True)
    if 'logmachine' in p:return ('logging_machine',1.,2.7,True)
    if 'crate' in p:return ('supply_crate',1.,.76,False)
    if any(t in p for t in ['jar','pottery','bowl','bottle','mug']):return ('field_vessels',1.,.62,False)
    if any(t in p for t in ['weaponrack','toolrack']):return ('field_weapon_rack',1.,1.05,False)
    if 'bench' in p:return ('woodland_bench',1.,1.1,False)
    if 'biglog' in p or '8wsg_orc_log' in p:return ('log_stack',.8,2.3,False)
    if 'wisp' in p:return ('woodland_wisps',1.,.4,False)
    return None


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--reference-root',type=Path,required=True)
    args=p.parse_args();source=args.reference_root/'evidence/client/retail-70783-placements.csv'
    records=[];omitted=[];clusters=[]
    for row in csv.DictReader(source.open(encoding='utf-8-sig',newline='')):
        prof=profile(row['source_path'])
        if not prof:continue
        visual,scale,radius,landmark=prof
        xyz=[float(row[k]) for k in ['x_north','y_west','z_up']];w,n,h=to_chart(*xyz)
        if abs(w)>228 or abs(n)>354:continue
        source_scale=float(row['scale']);delta=(xyz[2]-float(row['ground_z']))*.9144
        r=dict(source_id=int(row['placement_id']),file_data_id=int(row['file_data_id']),source_path=row['source_path'],
               source_xyz=xyz,west=round(w,6),north=round(n,6),source_height_m=round(h,6),
               source_ground_delta_m=round(delta,6),visual='gulch:'+visual,
               yaw=round(heading(float(row['rotation_adt_y_deg']),w),8),scale=round(min(4.,scale*source_scale),7),
               radius=round(radius*scale*source_scale,5),landmark=landmark)
        reason=None
        if not landmark and (delta < -1.8 or delta > 2.5):reason='original-interior-or-elevated-placement'
        if visual=='field_vessels' and any(v=='field_vessels' and math.hypot(w-a,n-b)<1.3 for a,b,v in clusters):
            reason='represented-by-nearby-vessel-cluster'
        if visual=='logging_machine' and r['source_id']==22310194:
            reason='represented-by-existing-source-fitted-lumber-shed'
        if reason:r['reason']=reason;omitted.append(r);continue
        records.append(r);clusters.append((w,n,visual))
    records.sort(key=lambda r:r['source_id'])
    lines=['// Generated numeric scenery origins; tools/gulch/author_scenery_layout.py.\n',
           '// Retail 12.1.5.70783. Procedural M2 shape dimensions remain estimates.\n']
    for r in records:
        lines.append(f'    {{{r["source_id"]}U, "{r["visual"].split(":")[1]}", {r["west"]:.6f}, {r["north"]:.6f}, '
                     f'{r["yaw"]:.8f}, {r["scale"]:.7f}, {r["radius"]:.5f}, {str(r["landmark"]).lower()}, '
                     f'{r["source_ground_delta_m"]:.6f}}},\n')
    write_if_changed(ROOT/'src/modes/gulch/scenery_placements.inc',''.join(lines))
    write_if_changed(ROOT/'docs/warsong-gulch/scenery-layout.json',json.dumps(dict(schema=1,
        source_build='12.1.5.70783',source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),axes=parameters(),
        copyright_sensitive=True,distribution_review_required=True,records=records,omitted=omitted,
        qualification='Exact fitted origins and source scales. Native ground owns footing; native route/structure clearance can omit an origin. Gazebo and tent proportions use retained WMO envelopes and footage. Missing M2 faces and asymmetric local headings remain estimates. Original interior stores are not transposed into adapted native rooms.'),indent=2)+'\n')
    print(f'Authored {len(records)} numeric scenery candidates; {len(omitted)} qualified omissions.')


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
