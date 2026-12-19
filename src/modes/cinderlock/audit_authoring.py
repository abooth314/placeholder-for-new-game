"""Audit the source-sensitive inventory without depending on the research drive."""
from pathlib import Path
import argparse
import hashlib
import json
import re

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]

def audit(archive=None):
    read=lambda name:json.loads((HERE/name).read_text(encoding='utf-8'))
    pack=read('content/pack.json')
    assert {p.name for p in (HERE/'content').glob('*.json')}=={'pack.json',*pack['files']},'unused generated recipe file would enter the installation'
    recipes=[r for f in pack['files'] for r in read('content/'+f).get('visuals',[])]
    ids={r['id'] for r in recipes}
    assert len(recipes)<=128,'mode exceeds the bundled static definition budget'
    assert len(ids)==len(recipes),'duplicate procedural recipe IDs'
    for f in pack['files']:
        assert len(read('content/'+f).get('visuals',[]))<=64,'catalog file exceeds its supported recipe limit'
    for r in recipes:
        assert r['id'].startswith('cinderlock:'),'foreign recipe namespace'
        assert len(r['parts'])<=640,'unsupported procedural part count'
    provenance=read('provenance.json')
    assert {r['id'] for r in provenance['visual_groups']}==ids,'recipe provenance is incomplete'
    ledger=read('placement-ledger.json')['placements']
    survey=read('survey.json')
    static={p['id'] for p in survey['props']}
    assert len(static)==527 and static<={p['id'] for p in ledger},'static source placement was omitted'
    assert len(survey['chairs'])==18,'chair versus objective SQL classification changed'
    assert len({p['id'] for p in ledger})==len(ledger),'duplicate source placement ID'
    assert all(p['recipe_id'] in ids for p in ledger),'placement uses a missing recipe'
    fits=read('fidelity-ledger.json')['placements']
    expected={p['id'] for p in ledger}|{'fit.'+p['source_id'] for p in fits}
    assert {p['id'] for p in provenance['placement_records']}==expected,'placement provenance is stale'
    assert all('cinderlock:'+p['recipe'] in ids for p in fits),'fidelity fit uses a missing recipe'
    assert len({p['source_id'] for p in fits})==len(fits),'duplicate fidelity fit ID'
    fixture_ids=set(re.findall(r'DetailFixture\{"([^"]+)"',(HERE/'detail_placements.inc').read_text()))
    assert {'cinderlock:'+s for s in fixture_ids}<=ids,'C++ fixture recipe is missing'
    for kind in ('visual_groups','layout_groups','ui_groups','audio_groups','placement_records'):
        for record in provenance[kind]:
            assert record['copyright_sensitive'] and record['distribution_review_required'],f'unflagged record {record["id"]}'
            assert record.get('removal') and record.get('consumers'),f'incomplete replacement path {record["id"]}'
            for path in record['paths']:
                assert (ROOT/path).is_file(),f'missing owning source: {path}'
    assert provenance['packaging']['runtime_archive_dependency'] is False
    assert pack['dependencies']==['core'],'mode pack unexpectedly requires another battlefield'
    runtime_files=sorted(p for p in (HERE/'content').rglob('*') if p.is_file())
    assert all(p.suffix in {'.json','.lnd','.lua'} for p in runtime_files), \
        'non-recipe finished media entered the pack'
    for p in runtime_files:
        data=p.read_bytes()
        assert not re.search(rb'[dD]:[/\\]|Silvershard Mines[/\\]',data), \
            'runtime content depends on the archive'
    hashes=[]
    if archive:
        for source in survey['inputs']:
            actual=hashlib.sha256((archive/source['path']).read_bytes()).hexdigest()
            assert actual==source['sha256'],f'pinned measurement input changed: {source["path"]}'
            hashes.append(source)
        source=read('fidelity.json')['research_input']
        assert hashlib.sha256((archive/source['path']).read_bytes()).hexdigest()==source['sha256'], \
            'portable fidelity controls no longer match the reviewed archive pin'
        hashes.append(source)
        source=read('detail.json')['research_input']
        assert hashlib.sha256((archive/source['path']).read_bytes()).hexdigest()==source['sha256'], \
            'portable detail controls no longer match the reviewed archive pin'
        hashes.append(source)
        for source in read('detail.json')['inputs']:
            assert hashlib.sha256((archive/source['path']).read_bytes()).hexdigest()==source['sha256'], \
                'detail source pin changed: '+source['path']
        for key in ('research_input','flora_research_input'):
            source=read('terrain.json')[key]
            assert hashlib.sha256((archive/source['path']).read_bytes()).hexdigest()==source['sha256'], \
                'terrain/flora controls changed: '+source['path']
            hashes.append(source)
    return dict(schema=1,success=True,mode='cinderlock:works',source_build=survey['build'],
        recipes=len(recipes),static_replacements=len(static),dynamic_chairs=len(survey['chairs']),
        placement_records=len(ledger)+len(fits),component_and_footprint_fits=len(fits),layout_groups=len(provenance['layout_groups']),
        ui_groups=len(provenance['ui_groups']),audio_cues=len(provenance['audio_groups']),
        floor_samples=sum(map(sum,survey['grid']['floor_mask'])),
        underfloor_height_bands=len(survey['underfloor_sections_source']),
        refined_rock_height_bands=len(read('detail.json')['underfloor_sections']),
        refined_rock_rays=len(read('detail.json')['underfloor_sections'][0]),
        directional_surface_grids=len(read('terrain.json')['grids']),
        primary_floor_tiles=len(read('terrain.json')['floor_tiles']),
        runtime_recipe_files=len(runtime_files),runtime_recipe_bytes=sum(p.stat().st_size for p in runtime_files),
        archive_inputs_verified=hashes,
        qualifications=['Inventory coverage does not establish visual fidelity, live WoW behavior, or rights clearance.',
                        'Native support, match behavior, actual render views and packaging exclusion have separate receipts.'])

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive',type=Path)
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    result=audit(args.archive)
    if args.output:
        args.output.parent.mkdir(parents=True,exist_ok=True)
        args.output.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({k:v for k,v in result.items() if k!='archive_inputs_verified'},indent=2))
