"""Audit explicit numeric source coverage and measured native recipe envelopes.

This is a local research receipt, not a visual-similarity score. Run after the
native recipe test and renderer diagnostic. Nothing reads the archive at run time.
"""
import argparse
import csv
import hashlib
import importlib.util
import json
import math
import re
import sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
MODE=ROOT/'src/modes/stormglass'


def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive',type=Path,required=True)
    parser.add_argument('--capture',type=Path,required=True)
    parser.add_argument('--output',type=Path,default=ROOT/'out/stormglass-rebuild-20261118/fidelity.json')
    parser.add_argument('--placement-audit',type=Path)
    args=parser.parse_args()
    output=args.output.resolve()
    if not output.is_relative_to(ROOT):raise ValueError('Evidence output must remain under this repository')
    layout=read(MODE/'reference_layout.json');provenance=read(MODE/'provenance.json')
    meshes=read(output.parent/'recipe-bounds.json')['visuals'];capture=read(args.capture)
    folder=args.archive/'evidence/client'/layout['source_pin']
    checks={}
    checks['source_hashes_unchanged']=all(hashlib.sha256((folder/name).read_bytes()).hexdigest()==value
                                        for name,value in layout['terrain']['source_sha256'].items())
    source=list(csv.DictReader((folder/'placements.csv').open(encoding='utf-8-sig')))
    source_m2={r['placement_id'] for r in source if r['kind']=='m2'}
    visible={r['id'].removeprefix('placement.') for r in layout['placements']}
    helpers={r['id'].removeprefix('placement.') for r in layout['excluded_placements']}
    checks['all_direct_m2_accounted_for']=source_m2==visible|helpers and not visible&helpers
    checks['all_wmo_poses_retained']={r['placement_id'] for r in source if r['kind']=='wmo'}=={r['placement_id'] for r in layout['wmo_poses']}
    checks['every_visible_placement_in_provenance']={r['id'] for r in layout['placements']}=={r['id'] for r in provenance['placement_inputs']}
    for key,inventory in [('painted_roads','road_inputs'),('ownership_standards','ownership_placement_inputs'),('entrance_orientation','entrance_inputs')]:
        checks[key+'_inventoried']={r['id'] for r in layout[key]}=={r['id'] for r in provenance[inventory]}
    tilted=[];maximum_tilt_error=0.
    for r in layout['placements']:
        fdid=int(r['reference_ids'][1].rsplit('-',1)[1])
        if fdid not in range(193191,193198) or r['id'] in ['placement.995848','placement.995856']:continue
        error=max(abs(math.remainder(angle-tilt,360.)) for angle,tilt in zip([r['source_adt_angles'][0],r['source_adt_angles'][2]],r['native_tilt_degrees']))
        maximum_tilt_error=max(maximum_tilt_error,error);tilted.append(r)
    checks['floating_scenery_tilt_quantization_bounded']=maximum_tilt_error<=2.5000001
    if args.placement_audit:
        audit=read(args.placement_audit)
        checks['independent_placement_and_heading_audit']=audit['ok'] and len(audit['standard_checks'])==12
    inventoried=set()
    for group in provenance['visual_groups']:
        for asset in group['assets']:
            inventoried.add(asset['id'] if isinstance(asset,dict) else asset)
    checks['every_native_visual_inventoried']=set(meshes)<=inventoried
    checks['reference_groups_carry_review_flags']=all(g['copyright_sensitive'] and g['distribution_review_required']
        for g in provenance['visual_groups']+provenance['audio_groups'] if g['provenance']!='reusable-project-content')
    checks['source_unit_scale_within_native_instance_limits']=all(r['source_scale']/r['native_recipe_multiplier']<=4.000000001 for r in layout['placements'])
    compiled={m[0]:list(map(float,m[1:])) for m in re.findall(
        r'\{(\d+)U, "[^"]+", ([^,]+), ([^,]+), ([^,]+), ([^,]+), ([^}]+)\}',
        (MODE/'reference_placements.inc').read_text())}
    placement_error=0.
    for r in layout['placements']:
        values=compiled[r['id'].removeprefix('placement.')]
        expected=r['native_visual_origin']+[r['native_source_bearing'],r['source_scale']/r['native_recipe_multiplier']]
        placement_error=max(placement_error,max(abs(a-b) for a,b in zip(values,expected)))
    checks['compiled_placement_rounding_bounded']=placement_error<=.000000051
    spec=importlib.util.spec_from_file_location('stormglass_survey_author',ROOT/'tools/stormglass/author_reference.py')
    sys.dont_write_bytecode=True
    author=importlib.util.module_from_spec(spec);spec.loader.exec_module(author)
    survey=author.Survey(folder)
    text=(MODE/'terrain_survey.inc').read_text()
    arrays=[list(map(int,re.findall(r'-?\d+',re.search(rf'{name}\[\] = \{{(.*?)\}};',text,re.S)[1])))
            for name in ['survey_outer','survey_inner']]
    maximum=0.;tested=0;all_generated=True
    cols,rows=layout['terrain']['cols'],layout['terrain']['rows']
    for center,values in enumerate(arrays):
        count=cols if center else cols+1
        for index,value in enumerate(values):
            row,col=divmod(index,count);half=.5 if center else 0.
            x=1600.+(row+half)*author.STEP;y=1950.-(col+half)*author.STEP
            source_height=survey.at(x,y);native_height=author.native(x,y,source_height)[2]
            all_generated &= value==max(-16000,min(32760,round(native_height*100)))
            if source_height>=1120.:
                tested+=1;maximum=max(maximum,abs(value*.01-native_height))
    checks['all_terrain_controls_match_compiler']=all_generated
    checks['above_rim_height_quantization_within_5mm']=maximum<=.005000001
    source_by_id={s['id'].rsplit('-',1)[1]:s for s in layout['structures']}
    fit=[]
    for name,fdid,recipes in [
        ('Mage Tower','106773',['archive','archive_shell_lower','archive_shell_upper']),
        ('Draenei tower','1559608',['shattercourt']),('Blood Elf Tower','114135',['saffron']),
        ('Draenei hut 1','1560126',['ruined_hut_small']),('Draenei hut 2','1559614',['ruined_hut_large']),
        ('Draenei fragment','1559612',['ruined_fragment']),
        ('West bridge','113534',['windcut']),('East bridge','113534',['paleglass'])]:
        scale=1. if fdid=='1559612' else 2.5
        low=[min(meshes['stormglass:'+r]['recipe_local_min'][i]*scale for r in recipes) for i in range(3)]
        high=[max(meshes['stormglass:'+r]['recipe_local_max'][i]*scale for r in recipes) for i in range(3)]
        actual=[b-a for a,b in zip(low,high)]
        first,second,height=source_by_id[fdid]['native_dimensions']
        source_x_width=fdid in ['113534','1559608','114135','1560126']
        width,depth=(first,second) if source_x_width else (second,first)
        expected=[width,height,depth]
        fit.append(dict(name=name,source_fdid=int(fdid),axis_order=['width','height','depth'],source_envelope_scaled_m=expected,
            native_visible_envelope_m=actual,native_local_min_m=low,native_local_max_m=high,
            difference_percent=[100*(a/b-1) for a,b in zip(actual,expected)],
            native_axes_source_mapping='width=X, depth=Y, height=Z' if source_x_width else 'width=Y, depth=X, height=Z',
            qualification='Includes explicit native front steps/footings. Bridge depth includes native metric endpoint fit and height includes its independent pitch. Scalar envelope fit is not a topology, traversal or visual-similarity claim.'))
    forbidden={'.m2','.wmo','.blp','.dds','.png','.jpg','.jpeg','.tga','.wav','.ogg','.mp3','.fbx','.obj','.glb','.gltf'}
    checks['mode_runtime_has_no_imported_media_or_models']=not any(p.suffix.lower() in forbidden for p in (MODE/'content').rglob('*') if p.is_file())
    checks['native_diagnostic_returned_to_title']=capture['left_for_title'] and capture['winner']==0
    checks['runtime_geometry_receipt_complete']=len(capture.get('native_sites',[]))==4 and len(capture.get('native_bridges',[]))==2 and len(capture.get('supply_clearance_displacement_m',[]))==4
    report=dict(schema=1,reference=layout['source_pin'],queue='normal 15v15',checks=checks,
        numeric_coverage=dict(source_direct_m2=len(source_m2),visible_effect_placements=len(visible),excluded_collision_helpers=len(helpers),
            source_wmo=len(layout['wmo_poses']),procedural_scenery_families=len({r['visual'] for r in layout['placements']}),
            terrain_control_count=sum(map(len,arrays)),above_rim_controls_verified=tested,
            maximum_above_rim_control_error_m=maximum,maximum_compiled_placement_rounding_error=placement_error),
        native_geometry=capture.get('native_sites',[]),bridges=capture.get('native_bridges',[]),
        source_envelope_comparison=fit,supply_clearance_displacement_m=capture.get('supply_clearance_displacement_m'),
        remaining_limits=[
            'Procedural silhouettes and scalar envelopes approximate original irregular mesh topology, collapsed pieces, local details, original materials and particle states.',
            'Non-colliding floating rocks use source pitch/roll in five-degree recipe bins; other scenery preserves native yaw, scalar scale and full-pose centers but not its complete tilted source silhouette.',
            'WMO roots/bearings and visible dimension controls are retained; full original source tilt is approximated by upright native tangent recipes.',
            'Native Fermi metric stretches northward chart spacing away from e=0. It does not preserve all original Euclidean distances or angles.',
            'The 5 mm result applies to above-rim authoring controls. Native rendering/navigation tessellation and local grading have separate approximation errors; it is not a 5 mm rendered-surface accuracy claim.',
            'Native start ramps, three Mage flights, paving caps, small approach seats and pickup clearance offsets are explicit access adaptations.',
            'The Z=1120 source skirt seam and -125 native kill height are authored policies; live server reset/boundary volumes remain unknown.',
            'Modern ordinary Mage upper access, roof access and any underground route are not established by the archive.',
            'Original texture sampling, imported models, recorded audio and WoW runtime integration are absent. No live WoW session was opened.',
            'A local renderer and buffer test does not establish physical controller operation, human audio listening or other-platform behavior.'])
    report['numeric_coverage'].update(floating_scenery_pose_count=len(tilted),maximum_floating_angle_quantization_error_degrees=maximum_tilt_error,
        painted_road_centerlines=len(layout['painted_roads']),ownership_standards=len(layout['ownership_standards']),corrected_entrances=len(layout['entrance_orientation']))
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    with output.with_suffix('.csv').open('w',newline='',encoding='utf-8') as stream:
        writer=csv.writer(stream);writer.writerow(['landmark','axis','source_fit_m','native_visible_m','difference_percent'])
        for row in fit:
            for axis,expected,actual,difference in zip(row['axis_order'],row['source_envelope_scaled_m'],row['native_visible_envelope_m'],row['difference_percent']):
                writer.writerow([row['name'],axis,round(expected,4),round(actual,4),round(difference,2)])
    print(json.dumps({'passed':all(checks.values()),'checks':checks,'numeric_coverage':report['numeric_coverage']},indent=2))
    if not all(checks.values()):raise SystemExit(1)


if __name__=='__main__':main()
