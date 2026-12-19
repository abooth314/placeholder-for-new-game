"""Seal the compact native review from real receipts and exact local bytes."""
from pathlib import Path
from datetime import datetime,timezone
import argparse,hashlib,json,xml.etree.ElementTree as ET
from PIL import Image

ROOT=Path(__file__).resolve().parents[2]
def read(path):return json.loads(path.read_text(encoding='utf-8-sig'))
def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda:f.read(2*1024*1024),b''):h.update(b)
    return h.hexdigest()
def save(path,data):path.write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
def manifest(base):return [{'path':p.relative_to(base).as_posix(),'bytes':p.stat().st_size,'sha256':digest(p)} for p in sorted(base.rglob('*')) if p.is_file()]

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--task',type=Path,required=True);ap.add_argument('--holding',type=Path,required=True);a=ap.parse_args()
    task=a.task.resolve();holding=a.holding.resolve();runtime=task/'runtime-detail'
    if ROOT not in task.parents or ROOT not in holding.parents:raise ValueError('Review paths must remain under this workspace')
    placement=read(task/'placement-after.json');detail=read(task/'detail-after.json');provenance=read(task/'provenance-after.json');capture=read(task/'capture-receipt.json')
    junit=ET.parse(task/'regression/junit.xml').getroot();cases=junit.findall('testcase')
    expected={'geometry','terrain','content','structures','camera','recipes','isle_of_conquest'}
    assert {c.attrib['name'] for c in cases}==expected and len(cases)==7
    assert junit.attrib['failures']=='0' and junit.attrib.get('skipped','0')=='0' and junit.attrib.get('disabled','0')=='0'
    assert placement['mismatches']==0 and placement['distance_ratios_within_one_percent'] and placement['team_bindings_correct']
    assert placement['north_up_east_right'] and placement['ai_opening_home_exit_checked']
    assert detail['model_count']==39 and detail['maximum_static_plan_error_m']<1e-6 and provenance['ok']
    assert capture['saved_views']==85 and capture['normal_menu_join'] and capture['normal_menu_return'] and capture['gunship_supported']
    assert capture['gunship_passenger_travel_m']>1 and capture['audio_driver']=='dummy'
    source_files=manifest(ROOT/'src/modes/saltwake/content');installed=manifest(runtime/'assets/saltwake')
    assert source_files==installed,'Installed mode content differs from current editable source'
    index_path=task/'final-evidence/capture-index.json';index=read(index_path);raw=holding/'render-final/isle-of-conquest'
    assert len(index['frames'])==85
    for frame in index['frames']:assert digest(raw/(frame['name']+'.bmp'))==frame['source_bmp_sha256']
    selected=list((task/'final-evidence').glob('*.png'))
    for png in selected:
        with Image.open(png) as compact,Image.open(raw/(png.stem+'.bmp')) as original:
            assert compact.convert('RGB').tobytes()==original.convert('RGB').tobytes(),png
    index['raw_capture_holding_directory']=str(raw);index['representative_lossless_pngs']=len(selected);index['all_recorded_raw_hashes_checked']=True;save(index_path,index)
    runtime_files=manifest(runtime);save(task/'runtime-manifest.json',{'runtime':str(runtime),'files':runtime_files,
        'mode_assets_match_source':True,'executable_sha256':digest(runtime/'curved_world.exe')})
    inventory=read(ROOT/'src/modes/saltwake/provenance.json');paths={p for r in inventory['records'] for p in r['paths']
        if p.startswith(('src/modes/saltwake/','tools/isle/','docs/isle-of-conquest/'))}
    paths.add('src/modes/saltwake/provenance.json')
    save(task/'source-manifest.json',{'files':[{'path':p,'bytes':(ROOT/p).stat().st_size,'sha256':digest(ROOT/p)} for p in sorted(paths)],
        'scope':'Owning mode, authoring tools and reference documentation. Other ongoing shared-checkout work is preserved and not qualified by this review.'})
    cleanup=read(task/'cleanup.json');ships=detail['moving_ship_fittings'];moving=sum(len(s['parts'])-(3 if s['team'] else 1) for s in ships)
    receipt={'completed_utc':datetime.now(timezone.utc).isoformat(),'mode':'saltwake:strait','source_build':'12.1.5.70783',
        'uniform_source_scale':.22,'native_curvature_radius_m':1024,'focused_validation_passed':True,
        'native_tests':{'passed':7,'failed':0,'skipped':0,'names':sorted(expected),'receipt':'regression/junit.xml'},
        'spacing':{'anchors':len(placement['rows']),'pairs':len(placement['distance_pairs']),'ground_position_mismatches':placement['mismatches'],
            'maximum_ratio_error_percent':placement['maximum_distance_ratio_error_percent'],'metric':placement['distance_metric'],
            'faction_and_roster_bindings_correct':placement['team_bindings_correct']},
        'furnishings':{'source_models':39,'selected_controls':375,'static_placed':detail['static_placed'],'moving_placed':moving,
            'unsupported_floor_omissions':detail['static_omitted_no_nearby_native_floor'],'tilted_candidates_excluded':23,
            'maximum_static_plan_error_m':detail['maximum_static_plan_error_m'],'maximum_native_floor_adjustment_m':detail['maximum_static_floor_adaptation_m']},
        'rendered_review':{'views':85,'representative_lossless_pngs':len(selected),'all_raw_hashes_checked':True,
            'normal_menu_join_and_return':True,'passenger_travel_m':capture['gunship_passenger_travel_m'],'silent_audio_driver':capture['audio_driver']},
        'provenance':{'ok':True,'tracked_paths':provenance['tracked_paths'],'active_visual_recipes':provenance['procedural_visuals']},
        'runtime':str(runtime),'runtime_manifest':'runtime-manifest.json','source_manifest':'source-manifest.json',
        'cleanup':{'holding':str(holding),'moved_mib':cleanup['moved_mib'],'deleted_files':0},
        'qualification':['Uniformly scaled source plan and numerical model/attachment controls; independent procedural shapes and materials, no imported finished game art.',
            'Docks ceiling, widened openings, side ramp, gangway bevel and other body-clearance adjustments are native adaptations for the 1.9 m actor.',
            'Moving-platform circulation uses native player intents because the static path graph intentionally excludes kinematic platforms.',
            'Historical 2009 PTR footage is kept distinct from the pinned Retail client and is not current live-server collision or indoor-policy proof.',
            'Distant background vegetation is incomplete. Selected unsupported furnishings and source tilt are explicitly omitted.',
            'Full shared suite, fresh optional OFF-build exclusion, physical controller, other platforms, human audio listening and current autonomous siege victory were not tested.'],
        'reference_archive_checks':'archive-originals-check.json and archive-verification.json are separate companion receipts from the final archive refresh.'}
    assert moving==28 and detail['static_placed']==339 and detail['static_omitted_no_nearby_native_floor']==8
    save(task/'verification.json',receipt)
    print(json.dumps({'ok':True,'tests':7,'views':85,'fittings':339+moving,'runtime_files':len(runtime_files),'selected_pngs':len(selected)}))

if __name__=='__main__':main()
