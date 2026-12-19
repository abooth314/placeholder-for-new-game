"""Register the qualified native follow-up in the user-authorized research archive.

This writes numeric research metadata, never original art or a runtime asset.
The earlier pre-correction orientation audit remains unchanged.
"""
import argparse,hashlib,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]


def load(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def save(p,d):p.write_text(json.dumps(d,indent=2)+'\n',encoding='utf-8')


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--reference-root',type=Path,required=True)
    p.add_argument('--native',type=Path,required=True);args=p.parse_args();archive=args.reference_root.resolve()
    native=args.native.resolve();assert native.is_relative_to(ROOT)
    trees=load(ROOT/'docs/warsong-gulch/tree-layout.json');scenery=load(ROOT/'docs/warsong-gulch/scenery-layout.json')
    liquid=load(ROOT/'docs/warsong-gulch/liquid-fit.json');layout=load(native/'layout.json')
    tree_decisions={r['source_placement_id']:r for r in load(native/'trees.json')['records']}
    scene_decisions={r['source_id']:r for r in load(native/'scenery.json')}
    combined=dict(schema=1,source_build='12.1.5.70783',native_tree_decisions=list(tree_decisions.values()),
                  native_scenery_decisions=list(scene_decisions.values()),teams=layout['teams'],anchors=layout['anchors'],
                  source_tree_layout=trees,source_scenery_layout=scenery,source_liquid_fit=liquid,
                  native_layout_sha256=hashlib.sha256((native/'layout.json').read_bytes()).hexdigest(),
                  qualification='Post-correction native observation. Exact source origins and source scales are retained; native support, room adaptation and clearance qualify the result. This is not proof of original M2 shape parity, live server traversal rights or physical device use.')
    path=archive/'evidence/reconstruction-20261118/native-followup.json';save(path,combined)
    evidence_id='evidence.native-followup-20261118'
    media=load(archive/'data/media.json');media['records']=[r for r in media['records'] if r['id']!=evidence_id]
    media['records'].append(dict(id=evidence_id,kind='numeric-reconstruction-audit',title='Native follow-up placement and qualification audit',
        summary='Source-fitted trees, camps, workyards, liquid declarations and observed native placement decisions after correction.',
        path=path.relative_to(archive).as_posix(),source_ids=['src.retail-wdt-current','src.db2-bfa'],
        edition_tags=['retail-remaster','midnight','native-adaptation'],
        origin=dict(treatment='Numeric derivation from retained source evidence and the separately built procedural native prototype'),
        rights='Source numbers describe Blizzard Entertainment reference content. Native reconstruction is project authored. No distribution permission or public license is assigned.',
        bytes=path.stat().st_size,sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    save(archive/'data/media.json',media)
    records=[]
    def add(id,title,summary,**extra):
        records.append(dict(id='reconstruction.'+id,kind='native-placement-fit',title=title,summary=summary,
            source_ids=['src.retail-wdt-current'],evidence_ids=[evidence_id],edition_tags=['retail-remaster','midnight','native-adaptation'],
            confidence='Pinned numeric source data; qualified native adaptation, not original M2 shape proof',**extra))
    for r in trees['records']+trees['outside_prototype']:
        id=r['placement_id'];decision=tree_decisions.get(id,dict(decision='outside-retained-prototype-rectangle'))
        add('tree-fit-'+str(id),'Tree / stump source placement '+str(id),
            'Exact fitted horizontal origin, source instance scale and qualified procedural family shape. Native exclusions do not jitter the source origin.',
            source_placement_id=id,source_fit=r,native_observation=decision)
    for r in scenery['records']+scenery['omitted']:
        id=r['source_id'];decision=scene_decisions.get(id,dict(reason=r.get('reason','not-a-runtime-candidate')))
        add('scenery-fit-'+str(id),'Scenery source placement '+str(id),
            'Source-fitted camp, workyard or furnishing. Native room, route and footing differences remain explicit. Original M2 dimensions and asymmetric headings are estimates.',
            source_placement_id=id,source_fit=r,native_observation=decision)
    for r in liquid['records']:
        add('liquid-fit-'+str(r['source_col'])+'-'+str(r['source_row']),'Retained liquid cell '+str(r['source_col'])+','+str(r['source_row']),
            'Retained flat source liquid declaration. It is exposed only where native ground intersects within .65m depth; it is not a new river or a swimming-access claim.',source_fit=r)
    add('native-followup-summary','Post-correction native placement audit',
        'Both base owners preserved. Graveyards lowered/repositioned, separate gazebo/gateway, hollow trunks, source-fitted camps/workyards and small shallow liquid intersections. Ordinary title, join and return were checked separately.',
        native_teams=layout['teams'],source_fitted_broken_wagon=dict(source_placement_id=23606567,
            fitted_west=91.454665,fitted_north=-19.324379,source_scale=.7597656,
            qualification='Procedural broken-wagon template; original M2 geometry unavailable. Replaces an estimated pocket that overlapped a surveyed tree.'),
        source_tree_origins=len(trees['records'])+len(trees['outside_prototype']),
        source_scenery_candidates=len(scenery['records']),source_liquid_declarations=len(liquid['records']))
    save(archive/'data/native-followup.json',dict(schema_version=1,records=records))
    print(json.dumps(dict(new_followup_records=len(records),total_new_reconstruction_records=len(records)+154,
                          media_records=len(media['records']),source_records=len(load(archive/'data/sources.json')['records'])),indent=2))


if __name__=='__main__':main()
