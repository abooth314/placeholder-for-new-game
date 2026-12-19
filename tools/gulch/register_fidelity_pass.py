"""Append this Gulch fidelity pass without replacing prior research receipts."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

ROOT=Path(__file__).resolve().parents[2]


def load(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def save(p,d):p.write_text(json.dumps(d,indent=2)+'\n',encoding='utf-8')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--reference-root',required=True,type=Path)
    p.add_argument('--native',required=True,type=Path)
    p.add_argument('--baseline',required=True,type=Path)
    args=p.parse_args();archive=args.reference_root.resolve();native=args.native.resolve()
    assert native.is_relative_to(ROOT)
    out=archive/'evidence/fidelity-20261118';out.mkdir(parents=True,exist_ok=True)
    media=load(archive/'data/media.json');added=[]
    def register(id,path,kind,title,summary,sources,origin):
        added.append(dict(id=id,kind=kind,title=title,summary=summary,path=path.relative_to(archive).as_posix(),
            source_ids=sources,edition_tags=['retail-remaster','native-adaptation'],origin=origin,
            bytes=path.stat().st_size,sha256=sha(path),
            rights='Underlying World of Warcraft references by Blizzard Entertainment; footage by its named uploader. Native recipes and derivations are project authored. No distribution clearance or public license is assigned.'))
    proportions=out/'proportions.json'
    register('evidence.fidelity-proportions-20261118',proportions,'numeric-reference-measurement',
        'Original stump cut, origin and world-section measurements',
        'Pinned render-face bounds, vertical rays and radial sections; shallow cut surface and yaw-only qualification. No faces become native art inputs.',
        ['src.retail-wdt-current'],dict(build='12.1.5.70783',map_id=2106,
            derivation_script='work/20261118-fidelity/measure_reference_details.py',
            derivation_script_sha256=sha(archive/'work/20261118-fidelity/measure_reference_details.py')))
    for second in [100,216,278,347,482,548]:
        register(f'evidence.fidelity-exploration-20190215-{second:03}',out/f'exploration-{second:03}.jpg','still',
            f'MrGM exploration {second//60:02}:{second%60:02} detail follow-up',
            'Uncropped source frame for workyards, structural openings, camp grounds or underground passage review. Exact PTR build and queue are not established.',
            ['src.video-mrgm-exploration-20190215'],dict(url='https://www.youtube.com/watch?v=h5hx30j18Wo',
                timestamp_url=f'https://www.youtube.com/watch?v=h5hx30j18Wo&t={second}s',start_s=second,end_s=None,
                video_id='h5hx30j18Wo',uploader='MrGM',upload_date='2019-02-15',
                treatment='FFmpeg single original playback frame; no crop or reconstructed pixels'))
    before={r['source_placement_id']:r for r in load(args.baseline)['records'] if r['decision']=='placed'}
    after={r['source_placement_id']:r for r in load(native/'trees.json')['records'] if r['decision']=='placed'}
    assert len(before)==137 and before.keys()==after.keys(),'Accepted tree identities changed'
    differences=[]
    for id,b in before.items():
        a=after[id]
        assert a['scale']==b['scale'] and a['visual']==b['visual'],'Accepted tree family or scale changed'
        assert max(abs(a['fermi_m'][i]-b['fermi_m'][i]) for i in [0,1])<1e-8,'Accepted tree origin changed'
        if abs(a['fermi_m'][2]-b['fermi_m'][2])>1e-7:
            differences.append(dict(placement_id=id,before_height=b['fermi_m'][2],after_height=a['fermi_m'][2]))
    views=load(native/'views.json');scenery=load(native/'scenery.json');layout=load(native/'layout.json')
    assert {f'p{i:02}-perimeter-sector' for i in range(16)} <= views.keys(), 'Missing final perimeter observation'
    visual_count=sum(len(load(p).get('visuals',[])) for p in (ROOT/'assets/gulch').glob('*.json'))
    detail_counts={id:sum(r['visual']=='gulch:'+id for r in layout['enabled_props'])
                   for id in ['moon_shell_detail','ember_shell_detail','moon_camp_detail','ember_camp_detail','hoist_load']}
    result=dict(schema_version=1,date='2026-11-18',source_build='12.1.5.70783',
        tree_comparison=dict(accepted_count=len(after),same_source_ids=True,same_horizontal_origins=True,
            same_instance_scales=True,footing_height_differences=differences),
        views=views,native_scenery=scenery,native_layout=layout,gulch_visual_ids=visual_count,detail_counts=detail_counts,
        provenance_sha256=sha(ROOT/'src/modes/gulch/provenance.json'),
        qualification='Observer receipt for this procedural native adaptation. Perimeter views prove coverage of rendered viewpoints, not complete live-server access. M2 visible geometry, source tilt, wheel-body geometry, long AI match-to-win, physical devices and physical listening remain separately unqualified.')
    audit=out/'native-fidelity-audit.json';save(audit,result)
    register('evidence.native-fidelity-20261118',audit,'numeric-reconstruction-audit',
        'Native Gulch finer-detail pass and retained placement comparison',
        'Accepted tree origins/scales, every perimeter sector, quieter interiors/camps and render submission observations after the detail corrections.',
        ['src.retail-wdt-current','src.video-mrgm-exploration-20190215'],
        dict(treatment='Native observer JSON, not source game art',native_diagnostic='--gulch-diagnostic',
             native_evidence_root=str(native),source_layout_sha256=sha(ROOT/'docs/warsong-gulch/tree-layout.json')))
    records=[]
    def record(id,title,summary,**extra):
        records.append(dict(id='fidelity-20261118.'+id,kind='native-fidelity-observation',title=title,summary=summary,
            source_ids=['src.retail-wdt-current'],evidence_ids=['evidence.native-fidelity-20261118'],
            edition_tags=['retail-remaster','native-adaptation'],confidence='Pinned source coordinates; qualified procedural approximation',**extra))
    measurements=load(proportions)
    for stump in measurements['stump_measurements']:
        record('stump-'+str(stump['placement_id']),'Shallow cut and origin of surveyed hollow trunk',
            'Original render rays identify a shallow cut, not a ground-deep shaft. Native template datum is lowered while its full height and the accepted instance scale stay fixed; the second placed source stump is tilted.',
            source_measurement=stump,related_ids=['evidence.fidelity-proportions-20261118'])
    for section in measurements['stump_measurements'][0]['horizontal_sections']:
        record('section-'+str(section['relative_world_z_source_units']),'Upright trunk world-horizontal radial section',
            'Outer radii from 72 plane/ray intersections of render-marked source faces; descriptive world-space measurements, not native imported geometry.',
            measurement=section,related_ids=['evidence.fidelity-proportions-20261118'])
    for name,view in views.items():
        if name.startswith('p') and name.endswith('-perimeter-sector'):
            record(name,'Rendered Gulch perimeter sector '+name[1:3],
                'Native camera remains inside the retained boundary and above ground. Visible terrain, scenery and source placement exclusions reviewed; no inference of original out-of-bounds access.',view=view)
    for row in scenery:
        if row.get('visual') in ['gulch:moon_camp_tent','gulch:ember_camp_tent']:
            record('camp-'+str(row['source_id']),'Surveyed camp entry and interior '+str(row['source_id']),
                'Fitted horizontal origin and source scale retained. Native centre grade is smoothed within the existing camp footprint; poles extend into soil. Seams, ropes, a bedroll and corner stores retain an open walking route.',native_observation=row)
        elif row.get('reason')=='elevated-camp-furnishing-without-native-support':
            record('camp-omission-'+str(row['source_id']),'Qualified elevated furnishing omission',
                'Source bowls are above their source terrain on original support that the adapted native camp does not reproduce. Grounding the generic cluster blocked the entry; the recorded origin is explicitly omitted.',native_observation=row)
        elif row.get('visual')=='gulch:crane':
            record('hoist-'+str(row['source_id']),'Surveyed hoist detail qualification '+str(row['source_id']),
                'Existing source-fitted hoist, winch and hook remain. The added suspended-load variant is omitted when its footprint intersects the current native bank; no source origin or heading is shifted to force a load into view.',
                native_observation=row,placed_load_count_for_map=detail_counts['hoist_load'])
    for family in ['ancient_tree','violet_tree','gold_acacia']:
        record('crown-'+family.replace('_','-'),'Consistent clustered crown '+family,
            'Each previous foliage volume is broken into smaller irregular clusters. Numeric foliage envelope, trunk solids, accepted source origins and instance scales are retained. Original Retail M2 visible dimensions remain estimates.')
    for pickup in ['speed','restoration','fury']:
        record('pickup-'+pickup,'Shared procedural '+pickup+' pickup',
            'Gulch and Coppermere use the same editable powerup recipe with native-clock bob/spin. Simulation owns collection, cooldown and respawn; project visuals remain removal-inventoried.')
    record('missing-retail-m2','Retail M2 proportion boundary',measurements['m2_limit'])
    record('waterwheel','Wheel effect versus missing wheel-body geometry',
        'The retained separately named water M2 is not proof of the visible wheel body. Existing WMO spatial groups and source liquid limits remain qualified.',measurement=measurements['waterwheel_limit'])
    record('retained-placements','137 accepted surveyed tree identities retained',
        'No fitted horizontal tree origin, source identity, procedural family or accepted instance scale was changed in this pass.',comparison=result['tree_comparison'])
    save(archive/'data/fidelity-followup.json',dict(schema_version=1,records=records))
    ids={r['id'] for r in added};media['records']=[r for r in media['records'] if r['id'] not in ids]+added
    save(archive/'data/media.json',media)
    shutil.copy2(Path(__file__),archive/'work/20261118-fidelity/register_fidelity_pass.py')
    print(json.dumps(dict(new_records=len(records),new_media=len(added),media_records=len(media['records']),
        accepted_trees=len(after),footing_height_differences=differences,gulch_visual_ids=visual_count),indent=2))


if __name__=='__main__':main()
