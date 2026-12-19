"""Refresh and validate the reconstruction's machine-readable removal inventory."""
import json
from pathlib import Path
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
def read(name):return json.loads((HERE/name).read_text(encoding='utf-8'))


def run():
    meta=read('survey/recipe-families.json');models=read('survey/prop-models.json');attached=read('survey/furnishings.json')
    assets=[]
    for path in ('content/architecture.json','content/architecture-dwellings.json','content/architecture-outskirts.json',
                 'content/scenery.json','content/scenery-furnishings.json','content/scenery-trees.json'):
        for row in read(path)['visuals']:
            name=row['id'].split(':')[1]
            refs=[]
            if name in meta:
                m=meta[name];refs=[f"model.battleground-70783-{m['reference_model_id']}",f"structure.bg-{m['reference_structure_id']}"]
            else:refs=sorted({f"model.m2-{m['model_id']}" for m in models if m['family']==name} |
                            {f"model.m2-{m['file_data_id']}" for m in attached if m['family']==name})
            if '_m' in name and name.rsplit('_m',1)[1].isdigit():refs=['model.m2-'+name.rsplit('_m',1)[1]]
            if name=='staging_dome':refs=['hud.pregame-dome','rule.pregame']
            if name in meta and meta[name]['reference_model_id'] in {108031,108024,106695,106869,106848,106834,107111,114127}:
                refs.append('measurement.detail-profile-'+str(meta[name]['reference_model_id']))
            assets.append({'id':row['id'],'path':'src/modes/kilnwater/'+path,'selector':{'collection':'visuals','id':row['id']},
                'provenance':'project-authored-recreation','copyright_sensitive':True,'distribution_review_required':True,
                'source_ids':['src.mirror-retail'] if refs else [],'reference_ids':refs,
                'derivation':'New editable primitive family. No original client mesh, image, texture, or audio payload is included.',
                'runtime_consumers':['src/modes/kilnwater/battlefield.cpp','src/modes/kilnwater/content/pack.json'],
                'dependencies':['src/modes/kilnwater/recipe_kit.py'],
                'replacement':'Replace this complete visual record and its placement bindings, preserving or retesting supports, solids and apertures.',
                'removal':'Remove the record and matching generated placement rows; regenerate the inventory and run the optional-pack audit.'})
    assets += [{'id':'kilnwater:regional-ground-palette','path':'src/modes/kilnwater/landform.cpp',
        'provenance':'project-authored-recreation','copyright_sensitive':True,'distribution_review_required':True,
        'source_ids':['src.mirror-retail'],'reference_ids':['evidence/atlas/battlefield-original-minimap.png','evidence/atlas/ground-texture-palette.png'],
        'runtime_consumers':['TerrainLayout::surface_color','Terrain::sample_ground','Renderer native terrain atlas'],
        'dependencies':['src/world/terrain.hpp','src/world/terrain.cpp','src/view/landscape.hpp','src/view/landscape.cpp',
                        'src/view/landscape_shaders.hpp','src/view/renderer.cpp'],
        'replacement':'Re-author regional_color and the mode grass, road, water and fog colors together.',
        'removal':'Remove the mode callback binding and function. Keep the generic optional callback if any other map consumes it.'}]
    sound_refs={'kilnwater-gates':['SoundKit.3439'],'kilnwater-result':['SoundKit.8454','SoundKit.8455'],
        'kilnwater-estuary':['SoundAmbience.31'],'kilnwater-forest':['SoundAmbience.31']}
    for path,collection,rows in [
        ('content/audio/cues.json','groups[].cues',[cue for group in read('content/audio/cues.json')['groups'] for cue in group['cues']]),
        ('content/audio/music.json','tracks',read('content/audio/music.json')['tracks'])]:
        for row in rows:
            refs=sound_refs.get(row['id'],['SoundKit.2523'] if collection=='tracks' else [])
            assets.append({'id':row['id'],'path':'src/modes/kilnwater/'+path,
                'selector':{'collection':collection,'id':row['id']},'provenance':'project-authored-recreation',
                'copyright_sensitive':True,'distribution_review_required':True,
                'source_ids':['src.db2-retail'] if refs else [],'reference_ids':refs,
                'derivation':'Original editable synthesis, not an imported recording. Reference candidates and exact original playback remain distinct.',
                'runtime_consumers':['src/modes/kilnwater/client.cpp','Audio per-session soundscape'],
                'dependencies':['src/modes/kilnwater/content/audio/patches.json','native synthesis and music evaluators'],
                'replacement':'Replace this complete cue/track and update its matching client event/emitter binding.',
                'removal':'Remove the cue/track and matching client binding; retain patches still used by other cues.'})
    defaults={'provenance':'project-authored-recreation','copyright_sensitive':True,'distribution_review_required':True,
              'source_ids':['src.mirror-retail']}
    collections=[]
    for file,key,id_key,refs,consumers in [
        ('survey/structures.json',None,'id',['reference_ids'],['structure_placements.inc','battlefield.cpp','landform.cpp']),
        ('survey/props.json',None,'id',['id','model_id'],['prop_placements.inc','battlefield.cpp']),
        ('survey/furnishings.json',None,'id',['id','parent_placement_id','file_data_id'],['furnishing_placements.inc','battlefield.cpp']),
        ('survey/runtime-placements.json',None,'id',['id','family_reference'],['structure_placements.inc','battlefield.cpp']),
        ('survey/anchors.json','anchors','id',['id','safe_location_id'],['battlefield.cpp','match.cpp']),
        ('survey/prop-models.json',None,'model_id',['model_id'],['author_scene.py','author_props.py']),
        ('survey/prop-bindings.json',None,'id',['reference_ids'],['author_scene.py','prop_placements.inc']),
        ('survey/fixture-fits.json',None,'id',['reference_model_id','reference_ids'],['author_pose.py','content/scenery.json','content/scenery-furnishings.json']),
        ('survey/fixture-pose-adaptations.json',None,'id',['reference_ids'],['author_pose.py','furnishing_placements.inc']),
        ('survey/detail-controls.json','records','id',['reference_ids'],['author_roof_detail.py','author_outbuildings.py','author_architecture.py']),
        ('survey/emitter-exclusions.json',None,'id',['reference_ids'],['author_survey.py','author_scene.py']),
        ('survey/landcover.json','records','id',['source_ids'],['author_landcover.py','survey_landcover.inc','landcover.cpp'])]:
        records=read(file);records=records[key] if key else records
        collections.append({'id':'kilnwater:'+Path(file).stem+'-records','path':'src/modes/kilnwater/'+file,
            'record_collection':key,'stable_id_field':id_key,'reference_fields':refs,
            'record_metadata_defaults':defaults,'metadata_resolution':'These defaults apply to every record; per-record fields supplement them.',
            'records':len(records),'runtime_consumers':['src/modes/kilnwater/'+p for p in consumers],
            'replacement':'Edit a stable-ID row in this numeric authoring inventory, regenerate with author_recipes.py and retest the affected region.',
            'removal':'Remove the stable-ID row and its corresponding generated runtime row; retain unrelated rows and source evidence.'})
    bindings=[
        ('kilnwater:kill-rank-clock-rules',['match.cpp','match.hpp','tests.cpp'],['rule.brawl-one-point','rule.brawl-clock','rule.rank-progression','rule.guard-change','rule.resurrection'],
         ['src.hotfix-2017','src.db2-bfa','src.wowhead-brawl','src.video-brawl-legion-ninja'],
         'Preserve evidenced one-point deaths, 150 cap, 40 fighters, rank participation and clock. Provisional cadence, credit and timeout policies are named in README.'),
        ('kilnwater:map-layout-and-landform',['landform.cpp','landcover.cpp','landcover.hpp','survey_landcover.inc','battlefield.cpp','battlefield.hpp','survey_terrain.inc','structure_placements.inc','prop_placements.inc','furnishing_placements.inc'],
         ['map.1280','route.southshore-approach','route.tarren-mill-approach','route.river-bridge','survey/receipt.json'],['src.mirror-retail','src.db2-bfa'],
         'Measured town positions, terrain controls, source model envelopes and selected furnishing sets, fitted to native H3. Outer fit and silhouette approximations remain explicit.'),
        ('kilnwater:labels-hud-map-icons',['hud.cpp','hud.hpp','content/pack.json','content/teams.json'],
         ['hud.legion-objectives','presentation.original-map-art','evidence/atlas/ui-map-623-content.png'],['src.video-brawl-legion-ninja','src.video-anniversary-lastsecond','src.db2-retail'],
         'Three gold score/clock rows and new procedural team/clock glyphs; native map footprints and reference-derived town labels. Provisional mode/faction/session identities are retained.'),
        ('kilnwater:audio-bindings',['client.cpp','content/audio/cues.json','content/audio/patches.json','content/audio/music.json'],
         ['SoundKit.2523','SoundAmbience.31','SoundKit.3439','SoundKit.8454','SoundKit.8455'],['src.db2-retail','src.video-brawl-legion-ninja','src.video-anniversary-zafrost'],
         'Original synthesis only. Forest score includes a long quiet period. Launch/victory references are candidates; rank/respawn tones are project feedback, not a claim of original playback.'),
        ('kilnwater:authoring-and-reference-comparisons',['author_survey.py','author_scene.py','author_architecture.py','author_roof_detail.py','author_outbuildings.py','author_props.py','author_foliage.py','author_fixtures.py','author_landcover.py','author_pose.py','author_recipes.py','author_provenance.py','audit.cpp','audit.hpp','detail_gallery.cpp','detail_gallery.hpp','README.md'],
         ['survey/receipt.json','survey/structures.json','survey/recipe-audit.json'],['src.mirror-retail'],
         'Editable reconstruction tools and reference relationships. author_survey is offline research tooling; generation from retained numeric inputs needs only the repository.')]
    items=[]
    for id,paths,refs,sources,derivation in bindings:
        items.append({'id':id,'provenance':'project-authored-recreation','copyright_sensitive':True,'distribution_review_required':True,
            'paths':['src/modes/kilnwater/'+p for p in paths],'source_ids':sources,'reference_ids':refs,'derivation':derivation,
            'runtime_consumers':['kilnwater:narrows','curved_kilnwater_domain','curved_kilnwater_client'],
            'dependencies':['core native capabilities and procedural asset evaluators'],
            'replacement':'Replace this binding group and update its matching content, tests and inventory together.',
            'removal':'Exclude the optional mode; for source retirement remove these mode-owned paths after auditing outside_mode_directory.'})
    inventory={'schema':2,'mode':'kilnwater','session_id':'kilnwater:narrows','reference_product':'World of Warcraft / Tarren Mill versus Southshore / map 1280 TrollRaid2',
        'copyright_sensitive':True,'distribution_review_required':True,'public_license_assigned':False,
        'reference_index':{'archive':'D:/Battleground Research/Tarren Mill vs Southshore','geometry_build':'12.1.5.70783','queue':789,'brawl':2,'ui_map':623,
            'rules':'post-2017 Brawl','anchor_build':'8.1.5.29683','comparison_environments':'Old Hillsbrad/overworld are comparisons only; no geometry substituted from them.',
            'source_hashes':'src/modes/kilnwater/survey/receipt.json','runtime_requires_archive':False},
        'provenance_classes':{
            'external-reference-only':'Original client files, imagery, recordings and research viewers are external evidence. They are not installed or copied into runtime assets.',
            'project-authored-recreation':'New procedural code, materials, meshes and synthesis intentionally patterned after the named reference; publication review remains required.',
            'reusable-project-content':'Generic native infrastructure and original core classes, combat, movement, mounting, water and UI primitives. No public license is assigned.'},
        'assets':assets,'collections':collections,'items':items,
        'external_reference_only':{'paths':['D:/Battleground Research/Tarren Mill vs Southshore/evidence','D:/Battleground Research/Tarren Mill vs Southshore/data','D:/Battleground Research/Tarren Mill vs Southshore/docs'],
            'copyright_sensitive':True,'distribution_review_required':True,'runtime_consumers':[],
            'removal':'Keep external archives outside all installed runtimes. Remove documentation pointers separately if retiring the relationship.'},
        'reusable_project_content':{'paths':['assets/core','src/sim','src/math','src/world','src/assets','src/audio','src/ui/character_hud.cpp','src/modes/starting_area.hpp'],
            'provenance':'reusable-project-content','runtime_consumers':['all modes'],
            'removal':'Retain generic systems and class recipes when excluding Kilnwater.'},
        'outside_mode_directory':[
            {'path':'CMakeLists.txt','remove':'Remove only CURVED_BUILD_KILNWATER and its guarded add_subdirectory; preserve every other mode.'},
            {'path':'src/app/main.cpp','remove':'Remove only CURVED_HAS_KILNWATER guarded include, pack discovery, driver, diagnostic/profile switches and bounded-case checks.'},
            {'path':'tools/test.ps1','remove':'Remove only guarded kilnwater test-inventory assertion.'},
            {'path':'src/world/terrain.hpp','remove':'The optional surface_color callback is generic. Retain it for other consumers; remove only after a fresh consumer audit.'},
            {'path':'src/world/terrain.cpp','remove':'Retain generic surface_color invocation if any other authored layout uses it.'},
            {'path':'src/view/landscape.hpp','remove':'Retain generic optional regional color vertex data for other terrain palette consumers.'},
            {'path':'src/view/landscape.cpp','remove':'Retain generic terrain palette sampling and vertex binding for other consumers.'},
            {'path':'src/view/landscape_shaders.hpp','remove':'Retain generic regional color application while the terrain palette API is supported.'},
            {'path':'src/view/renderer.cpp','remove':'Retain the generic regional vertex attribute binding; no mode identity is encoded here.'},
            {'path':'tests/landscape_tests.cpp','remove':'Retain the generic geometry/palette separation regression.'},
            {'path':'docs/RECIPES.md','remove':'Remove the Kilnwater example; retain the generic palette contract while supported.'},
            {'path':'src/sim/world.hpp','remove':'Retain the generic actor damage observer.'},
            {'path':'src/sim/combat.cpp','remove':'Retain generic applied-damage publishing.'},
            {'path':'src/audio/audio.hpp','remove':'Retain generic per-session soundscape loading.'},
            {'path':'src/audio/audio.cpp','remove':'Retain generic per-session cue and music loading.'}],
        'exclusion':{'option':'CURVED_BUILD_KILNWATER=OFF','fresh_install_required':True,
            'expected_absent':['kilnwater:narrows','assets/kilnwater','notices/kilnwater-provenance.json','curved_kilnwater_tests'],
            'retirement_archive':'out/kilnwater-rebuild-20261118/rejected-mode.zip',
            'retirement_manifest':'out/kilnwater-rebuild-20261118/retirement-manifest.json'}}
    destination=HERE/'provenance.json';text=json.dumps(inventory,indent=2)+'\n'
    if not destination.exists() or destination.read_text(encoding='utf-8')!=text:
        destination.write_text(text,encoding='utf-8')
    # Every placement has a stable source-bearing row and effective review flags.
    for collection in collections:
        assert collection['record_metadata_defaults']['copyright_sensitive'] and collection['record_metadata_defaults']['distribution_review_required']
    for asset in assets:
        assert asset['copyright_sensitive'] and asset['distribution_review_required'] and asset['removal'] and asset['replacement']
    for item in items:
        for path in item['paths']:assert (ROOT/path).is_file(),path
    for file in (HERE/'content').rglob('*'):
        if file.is_file():
            raw=file.read_text(encoding='utf-8')
            assert 'D:/' not in raw and 'D:\\' not in raw,file
    print(json.dumps({'assets':len(assets),'record_collections':len(collections),'bindings':len(items),'runtime_archive_paths':0}))


if __name__=='__main__':run()
