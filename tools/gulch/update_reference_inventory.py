"""Sync research metadata and removal coverage without copying reference media."""
import argparse,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]


def load(path):return json.loads(path.read_text(encoding='utf-8-sig'))
def save(path,data):
    text=json.dumps(data,indent=2)+'\n'
    if not path.exists() or path.read_text(encoding='utf-8')!=text:path.write_text(text,encoding='utf-8')


def main():
    p=argparse.ArgumentParser();p.add_argument('--reference-root',type=Path,required=True);args=p.parse_args()
    index_path=ROOT/'docs/warsong-gulch/reference-index.json';index=load(index_path)
    index['media']=load(args.reference_root/'data/media.json')['records']
    index['sources']=load(args.reference_root/'data/sources.json')['records']
    index['audit_20261118']={'searchable_claims_added':777,'new_dated_stills':18,
        'placement_fit':'evidence.reconstruction-fit-20261118',
        'native_axes':'W west / N flag axis / physical normal height',
        'orientation':'Geographic north is about 4.3 degrees from the native flag axis. North and south owners agree; no base flip.',
        'qualification':'Original 8.1.5 DB2 named sites and current retained 12.1.5.70783 placement/terrain pins remain separately dated. Original M2 faces are not available. Reference files are never runtime art inputs.'}
    followup=args.reference_root/'data/fidelity-followup.json'
    if followup.exists():
        index['fidelity_followup_20261118']={'searchable_claims_added':len(load(followup)['records']),
            'new_dated_stills':6,'measurements':'evidence.fidelity-proportions-20261118',
            'native_observations':'evidence.native-fidelity-20261118',
            'qualification':'Shallow stump cut and datum use retained render-face scalar measurements. Tree crown envelopes and 137 fitted origins/scales are retained; missing Retail M2 visible geometry and yaw-only tilt remain qualified.'}
    save(index_path,index)
    path=ROOT/'src/modes/gulch/provenance.json';manifest=load(path)
    landmark_path=ROOT/'assets/gulch/landmarks.json'
    refs={
        'moon_gazebo':['evidence.model-retail-2445974','evidence.exploration-20190215-560'],
        'moon_camp_tent':['evidence.model-retail-113721','evidence.exploration-20190215-330'],
        'ember_camp_tent':['evidence.exploration-20190215-088'],
        'hollow_trunk':['evidence.model-retail-2411643'],
        'moon_graveyard_art':['evidence.retail-a-gy'],
        'ember_graveyard_art':['evidence.retail-h-gy'],
        'moon_shell_detail':['evidence.fidelity-exploration-20190215-347'],
        'ember_shell_detail':['evidence.fidelity-exploration-20190215-216'],
        'moon_camp_detail':['evidence.fidelity-exploration-20190215-548'],
        'ember_camp_detail':['evidence.fidelity-exploration-20190215-100'],
        'hoist_load':['evidence.fidelity-exploration-20190215-100'],
    }
    actual_ids={r['id'] for r in index['media']}
    group=dict(id='visuals.surveyed-landmarks',provenance='project-authored-recreation',copyright_sensitive=True,
        paths=['assets/gulch/landmarks.json','tools/gulch/author_detail_assets.py','tools/gulch/author_followup_assets.py'],reference_ids=[],
        composition='Project-authored editable primitive recipes. Retained source envelopes and footage inform proportions; no original mesh, texture or recording is an authoring/runtime input. Original M2 shapes and asymmetric heading calibration remain estimates.',
        consumers=['src/modes/gulch/surveyed_scenery.cpp','src/modes/gulch/trees.cpp','src/modes/gulch/scenery.cpp','src/modes/gulch/battlefield.cpp','assets/gulch/pack.json'],
        removal='Remove or replace these recipes together with placements, native support turns and source-fitted includes; retain tests and provenance until replacement routes and references are qualified.',assets=[])
    for r in load(landmark_path)['visuals']:
        name=r['id'].split(':')[1];ids=refs.get(name,['evidence.reconstruction-fit-20261118'])
        group['assets'].append(dict(id=r['id'],reference_ids=[i for i in ids if i in actual_ids]))
    manifest['visual_groups']=[g for g in manifest['visual_groups'] if g['id']!=group['id']]+[group]
    for g in manifest['visual_groups']:
        if g['id']=='visuals.remaster':
            for item in ['assets/gulch/trees.json','tools/gulch/author_followup_assets.py']:
                if item not in g['paths']:g['paths'].append(item)
    additions={
        'map.layout-and-names':['src/modes/gulch/relief.inc','src/modes/gulch/liquid.inc','src/modes/gulch/scenery_placements.inc',
             'src/modes/gulch/surveyed_scenery.cpp','src/modes/gulch/surveyed_scenery.hpp','tools/gulch/source_frame.py',
             'tools/gulch/author_terrain.py','tools/gulch/author_scenery_layout.py','tools/gulch/author_liquid.py',
             'docs/warsong-gulch/relief-fit.json','docs/warsong-gulch/liquid-fit.json','docs/warsong-gulch/scenery-layout.json'],
        'hud.flag-scores-and-map':['src/modes/gulch/audit.cpp','src/modes/gulch/audit.hpp'],
        'docs.reference-and-inventory':['docs/warsong-gulch/reconstruction-audit.md','docs/warsong-gulch/fidelity-followup.md',
            'tools/gulch/update_reference_inventory.py','tools/gulch/register_followup.py','tools/gulch/register_fidelity_pass.py',
            'tools/gulch/measure_reference_details.py','docs/RECIPES.md']}
    for record in manifest['records']:
        for item in additions.get(record['id'],[]):
            if item not in record['paths']:record['paths'].append(item)
    save(path,manifest)
    print(f'Synced {len(index["media"])} media and {len(index["sources"])} source records; {len(group["assets"])} landmark recipes inventoried.')


if __name__=='__main__':main()
