"""Independent source/local-basis, retained placement and evaluated detail audit.

Explicit offline research tool only. Reads an external archive on request and
writes compact receipts under this repository. Nothing imports source meshes
or reads the archive during CMake or gameplay.
"""
import argparse
import hashlib
import json
import math
import re
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
MODE=ROOT/'src/modes/stormglass'
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def mul(a,b):return [[sum(a[i][k]*b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
def chain(*matrices):
    result=matrices[0]
    for m in matrices[1:]:result=mul(result,m)
    return result
def rx(a):
    c,s=math.cos(a),math.sin(a);return [[1,0,0],[0,c,-s],[0,s,c]]
def ry(a):
    c,s=math.cos(a),math.sin(a);return [[c,0,s],[0,1,0],[-s,0,c]]
def rz(a):
    c,s=math.cos(a),math.sin(a);return [[c,-s,0],[s,c,0],[0,0,1]]
def apply(a,p):return [sum(a[i][j]*p[j] for j in range(3)) for i in range(3)]
def determinant(a):return sum(a[0][i]*(a[1][(i+1)%3]*a[2][(i+2)%3]-a[1][(i+2)%3]*a[2][(i+1)%3]) for i in range(3))
def maximum_difference(a,b):
    if isinstance(a,list):return max((maximum_difference(x,y) for x,y in zip(a,b)),default=0.) if len(a)==len(b) else math.inf
    return abs(a-b) if isinstance(a,(float,int)) and isinstance(b,(float,int)) else 0. if a==b else math.inf

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--archive',type=Path,required=True)
    p.add_argument('--before',type=Path,required=True)
    p.add_argument('--before-layout',type=Path,required=True)
    p.add_argument('--before-source',type=Path,required=True)
    p.add_argument('--capture',type=Path,required=True)
    p.add_argument('--output',type=Path,required=True)
    args=p.parse_args();out=args.output.resolve()
    if not out.is_relative_to(ROOT):raise ValueError('Receipts must remain under the native repository')
    archive=args.archive.resolve();research=read(archive/'data/detail-20261118.json')
    layout=read(MODE/'reference_layout.json');old_layout=read(args.before_layout)
    before=read(args.before);capture=read(args.capture);native=read(out.parent/'native-sections.json')
    checks={};input_checks=[]
    for rel,digest in research['input_sha256'].items():
        path=(archive/rel).resolve()
        if not path.is_relative_to(archive):raise ValueError('Source hash path escapes archive')
        input_checks.append(dict(path=rel,sha256=digest,matches=sha(path)==digest))
    checks['detail_source_inputs_unchanged']=all(r['matches'] for r in input_checks)
    old={r['id']:r for r in old_layout['placements']};new={r['id']:r for r in layout['placements']}
    checks['all_source_poses_retained']=set(old)==set(new) and all(old[k][f]==new[k][f] for k in old for f in ['source_xyz','source_scale','source_adt_angles'])
    center_error=max(maximum_difference(old[k]['native_visual_origin'],new[k]['native_visual_origin']) for k in old)
    checks['all_native_pose_centers_retained']=center_error<1e-8
    retained_errors=[]
    for group,fields in [('native_sites',['root_native_fermi','root_native_heading','capture_native_fermi','graveyard_native_fermi']),
                         ('native_annexes',['root_native_fermi','root_native_heading','entry_native_fermi']),
                         ('native_factions',['start_native_fermi','start_native_heading','home_graveyard_native_fermi','home_courts'])]:
        for a,b in zip(before[group],capture[group]):
            retained_errors.extend(maximum_difference(a[f],b[f]) for f in fields)
    checks['settled_sites_openings_starts_graves_retained']=max(retained_errors)<1e-8
    checks['settled_map_projection_retained']=maximum_difference(before['paper_map_atlas_u'],capture['paper_map_atlas_u'])<1e-12 and before['paper_map_aspect']==capture['paper_map_aspect']
    roles={193185:'stormglass:rift_particles',**{fid:'stormglass:rift_arc' for fid in range(193214,193220)}}
    checks['particle_and_lightning_families_separated']=all(r['visual'].startswith(roles[int(r['reference_ids'][1].rsplit('-',1)[1])])
        for r in new.values() if int(r['reference_ids'][1].rsplit('-',1)[1]) in roles)
    # Source XYZ -> native E,up,N. Source ADT has a proper double sign flip.
    # Convert to E,N,up before checking determinant so axis storage order is
    # not mistaken for a world reflection. Existing H3 yaw fitting is audited
    # separately by audit_placement.py; this checks the local 3D basis.
    conversion=[[0,-1,0],[0,0,1],[1,0,0]];double_flip=[[-1,0,0],[0,-1,0],[0,0,1]]
    basis=[[0,1,0],[0,0,1],[-1,0,0]];enu=[[1,0,0],[0,0,1],[0,1,0]]
    exact_error=0.;det_error=0.;tilt_error=0.;compiled_error=0.;lightning=0
    multipliers={r['visual']:r['native_recipe_multiplier'] for r in new.values()}
    reference=native['effect_strokes']['stormglass:rift_arc'];reference_scale=multipliers.get('stormglass:rift_arc',1.)
    for r in new.values():
        fid=int(r['reference_ids'][1].rsplit('-',1)[1])
        if fid not in range(193214,193220):continue
        lightning+=1;ax,ay,az=map(math.radians,r['source_adt_angles'])
        expected=chain(conversion,double_flip,rz(ay),ry(ax),rx(az))
        encoded=chain(ry(-ay),rx(-ax),rz(az),basis)
        exact_error=max(exact_error,max(abs(expected[i][j]-encoded[i][j]) for i in range(3) for j in range(3)))
        det_error=max(det_error,abs(determinant(mul(enu,encoded))-1.))
        tx,tz=map(math.radians,r['native_tilt_degrees']);rotation=mul(rx(-tx),rz(tz))
        tilt_error=max(tilt_error,max(abs(math.remainder(a-b,360.)) for a,b in zip([r['source_adt_angles'][0],r['source_adt_angles'][2]],r['native_tilt_degrees'])))
        actual=native['effect_strokes'][r['visual']];factor=multipliers[r['visual']]
        if len(actual)!=len(reference):raise ValueError('Lightning stroke topology differs between pose variants')
        for base,posed in zip(reference,actual):
            for endpoint in ['start','end']:
                point=apply(rotation,[x/reference_scale for x in base[endpoint]])
                compiled_error=max(compiled_error,maximum_difference(point,[x/factor for x in posed[endpoint]]))
    checks['source_local_3d_basis_and_handedness']=exact_error<1e-12 and det_error<1e-12
    checks['lightning_tilt_quantization_bounded']=lightning>0 and tilt_error<=2.5000001
    checks['compiled_lightning_geometry_matches_pose_basis']=compiled_error<.000002
    checks['closed_native_rock_and_bridge_skins']=native['closed_rock_recipes']>7 and native['closed_bridge_pendants']==4
    checks['lightning_is_translucent']=all(part['opacity']<.25 for parts in native['effect_strokes'].values() for part in parts)
    checks['all_lightning_variants_audited']=lightning==23 and {int(r['reference_ids'][1].rsplit('-',1)[1]) for r in new.values() if r['visual'].startswith('stormglass:rift_arc')}==set(range(193214,193220))
    frames={f['name']:f for f in capture['frames']}
    flash,clear=frames['detail-lightning-flash'],frames['detail-lightning-cleared']
    checks['rendered_lightning_flashes_and_clears']=flash['observed_lightning']['enabled'] and not clear['observed_lightning']['enabled'] and flash['observed_lightning']['name']==clear['observed_lightning']['name'] and 0<clear['tick']-flash['tick']<=9
    checks['deployment_and_result_clear_lightning']=all(frames[k]['lightning_active']==0 for k in ['01-deployment','02-character-and-team','03-countdown','10-victory'])
    source={r.get('file_data_id'):r for r in research['records'] if r.get('file_data_id')}
    def at(profile,height):return next(s for s in profile if s['height_m']==height)
    def width(s):return (s['maximum'][0]-s['minimum'][0])*.5
    roof_source=width(at(source[106773]['sections'],41.));roof_after=width(at(native['profiles']['mage'],41.))
    old_source=args.before_source.read_text(encoding='utf-8-sig')
    if 'a.cone(xyz(0,33.1,c),18.1,13.04,.04,blue,8' not in old_source:raise ValueError('Expected frozen central-roof baseline controls absent')
    roof_before=18.1*(1-(41.-33.1)/13.04)
    old_slices=[list(map(float,s.split(','))) for s in re.findall(r'Slice\{([^}]+)\}',old_source)]
    low,high=old_slices[-2:];probe=60.1;t=(probe-low[0])/(high[0]-low[0]);before_crown=low[3]+t*(high[3]-low[3])
    s=at(source[1559608]['sections'],probe);n=at(native['profiles']['draenei'],probe)
    source_crown=(s['maximum'][0]+s['minimum'][0])*.5;after_crown=(n['maximum'][0]+n['minimum'][0])*.5
    checks['mage_high_roof_section_closer_to_source']=abs(roof_after-roof_source)<abs(roof_before-roof_source) and abs(roof_after-roof_source)<.10
    checks['draenei_crown_section_closer_to_source']=abs(after_crown-source_crown)<abs(before_crown-source_crown) and abs(after_crown-source_crown)<.12
    bridge_depth=source[113534]['pendant_depth_below_center_deck_m']
    metrics=dict(mage_roof_half_width_y41_m=dict(source=roof_source,before_main_cap_control=roof_before,after_evaluated_mesh=roof_after),
                 draenei_crown_section_center_x_y60_1_m=dict(source=source_crown,before_loft_control=before_crown,after_evaluated_mesh=after_crown),
                 bridge_pendant_depth_below_local_deck_m=dict(source_static_estimate=bridge_depth,before_authored_control=60.,after_authored_control=56.6),
                 native_center_max_change_m=center_error,settled_anchor_max_change=max(retained_errors),lightning_placements=lightning,
                 maximum_tilt_quantization_error_degrees=tilt_error,source_basis_max_residual=exact_error,proper_enu_determinant_max_error=det_error,
                 compiled_effect_point_max_error_m=compiled_error,closed_rock_recipes=native['closed_rock_recipes'])
    report=dict(schema=1,passed=all(checks.values()),checks=checks,metrics=metrics,input_checks=input_checks,
                baseline_source_sha256=sha(args.before_source),capture_sha256=sha(args.capture),
                qualification='Before roof/crown values are evaluated frozen source controls; after values are independently evaluated native mesh sections. Coordinates are local recipe metres before H3 placement, not global route distances or pixel parity. Bridge depths are local authored/static anatomy, separate from fitted deck pitch. Active source effect timing, ordinary access and server enforcement remain unproved.')
    out.parent.mkdir(parents=True,exist_ok=True);out.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(passed=report['passed'],checks=checks,metrics=metrics),indent=2))
    if not report['passed']:raise SystemExit(1)
if __name__=='__main__':main()
