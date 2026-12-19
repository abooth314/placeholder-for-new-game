"""Update Stormglass's explicit recipe/placement/removal inventory locally."""
import json
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PREFIX='src/modes/stormglass/'
MODE=ROOT/PREFIX


def main():
    old=json.loads((MODE/'provenance.json').read_text(encoding='utf-8'))
    layout=json.loads((MODE/'reference_layout.json').read_text(encoding='utf-8'))
    def group(id,paths,assets,refs,consumers,derivation,removal,kind='project-authored-recreation'):
        return dict(id=id,provenance=kind,copyright_sensitive=kind!='reusable-project-content',
                    distribution_review_required=kind!='reusable-project-content',paths=paths,
                    assets=assets,reference_ids=refs,consumers=consumers,derivation=derivation,removal=removal)
    pin='src.casc-12.1.5.70783-map566'
    refs=old['reference_index']
    refs[0]['use']='Normal geometry pin: numeric height fans, all direct poses, scalar envelopes, ordinary-material structure bounds, source/render comparisons.'
    if not any(r['id']=='src.trinity-2023-spawns' for r in refs):
        refs.append(dict(id='src.trinity-2023-spawns',pin='Community runtime SQL; reported builds 50791/51485; current live behavior unverified',
                         provenance='external-reference-only',paths=['D:/Battleground Research/Eye of the Storm/data/runtime-references.json'],
                         use='Four buff and forcefield reference locations; event kits remain separate.'))
    for id,path,use in [
        ('reference.independent-orientation','D:/Battleground Research/Eye of the Storm/data/orientation-audit.json','Independent client chunk/area/projection joins and source/native index permutation.'),
        ('reference.entrance-apertures','D:/Battleground Research/Eye of the Storm/data/fidelity-apertures.json','Low ordinary-geometry openings establish model-specific entrance axes; missing faces alone do not prove access.'),
        ('reference.model-height-profiles','D:/Battleground Research/Eye of the Storm/data/fidelity-height-profiles.json','Scalar model-local bands after full inverse ADT pose establish crown lean, shoulder heights and blade plane; original source topology is not emitted.'),
        ('reference.detail-sections','D:/Battleground Research/Eye of the Storm/data/detail-20261118.json','Actual horizontal sections in the audited recipe basis, crown tip/eye, roof pitch, pendant heel, seven coarse rock profiles and independently distinguished prop/effect roles. No source vertices or textures become runtime inputs.'),
        ('reference.fidelity-footage','D:/Battleground Research/Eye of the Storm/data/fidelity-footage.json','Additional dated map labels, dome, bridge, room and terrain views with exact offsets and qualifications.')]:
        if not any(r['id']==id for r in refs):refs.append(dict(id=id,pin='Build/queue/confidence retained per record',provenance='external-reference-only',paths=[path],use=use))
    data=dict(schema=1,mode='stormglass',reference_product='World of Warcraft / Eye of the Storm (Blizzard Entertainment)',
              scope='Reference-guided reconstruction, source/runtime provenance and explicit removal inventory. Review flags record intentional reference derivation, not distribution clearance.',
              copyright_sensitive=True,distribution_review_required=True,public_license_assigned=False,
              selected_reference=dict(build='12.1.5.70783',map=566,queue='normal 15v15',
                  source_transform='src/modes/stormglass/reference_layout.json',native_curvature_m=256,source_unit_scale=.65),
              provenance_classes=old['provenance_classes'],reference_index=refs)
    data['rule_groups']=old['rule_groups']
    for r in data['rule_groups']:
        r.update(copyright_sensitive=True,distribution_review_required=True,
                 removal='Remove this match driver with its bot/client/HUD consumers and manifest registration, or replace the complete rule table and timings. Shared native commands and capabilities remain reusable.')
    data['visual_groups']=[
        group('visuals.surveyed-land',[PREFIX+x for x in ['landform.hpp','landform.cpp','terrain_survey.inc','route_survey.inc','road_survey.inc','reference_layout.json']]+['tools/stormglass/author_reference.py'],
              [{'id':'stormglass:reach','reference_ids':[pin,'site.central-flag']}],[pin],
              [PREFIX+'battlefield.cpp',PREFIX+'hud.cpp','src/world/terrain.cpp','src/view/landscape.cpp','src/view/terrain_atlas.cpp'],
              'Numeric four-triangle terrain fans and source-aligned Fermi anchors. Twenty-three manually interpreted painted-road centerlines carry source edition/uncertainty separately from navigation. Source Z=1120 skirt seam; procedural closed underside. Local access adaptations are recorded in REBUILD.md and FIDELITY.md.',
              'Disable CURVED_BUILD_STORMGLASS for removal as a unit. For replacement keep landform interface and re-author all compiled survey, anchor, route and placement consumers together; delete the external-source transform/records when no longer used.'),
        group('visuals.measured-landmarks',[PREFIX+x for x in ['landmarks.cpp','art.hpp','battlefield.cpp']],
              [{'id':'stormglass:'+a,'reference_ids':[f'structure.12.1.5.70783-map566-{b}']} for a,b in
               [('archive',106773),('archive_shell_lower',106773),('archive_shell_upper',106773),('shattercourt',1559608),('saffron',114135),('ruined_hut_small',1560126),('ruined_hut_large',1559614),('ruined_fragment',1559612)]]+
              [{'id':'stormglass:copperwake','reference_ids':['site.fel-reaver-ruins']}],
              [pin,'site.mage-tower','site.draenei-ruins','site.blood-elf-tower','site.fel-reaver-ruins',
               'measurement.model-height-profile-106773','measurement.model-height-profile-1559608','measurement.model-height-profile-114135',
               'measurement.detail-sections-106773','measurement.detail-sections-1559608','measurement.detail-sections-114135','measurement.detail-mage-furniture-candidates'],
              [PREFIX+'battlefield.cpp',PREFIX+'client.cpp',PREFIX+'tests.cpp'],
              'Project-authored round tower, low hipped corner roofs/flat stubs and narrow central roof, hooked spires, broken hut shells, room paving, native stairs, tables/benches/candles, projecting window bays and enclosures. Actual source sections correct Draenei positive-X crown arm, near-axis tip and eye plane; Blood Elf has repeated low pilasters and relief. Native Mage stairs, bay access and furnishing arrangement are explicit adaptations; upper spires are scenery.',
              'Replace/remove recipes by ID with every building/annex placement, land-height cap, support route, diagnostic view and test. Rebuild source-derived silhouettes and labels before publication review.'),
        group('visuals.crossings-and-starts',[PREFIX+x for x in ['field_props.cpp','landform.hpp','landform.cpp','art.hpp']],
              [{'id':'stormglass:'+x,'reference_ids':[pin,'structure.12.1.5.70783-map566-113534']} for x in ['windcut','paleglass']]+
              [{'id':'stormglass:'+x,'reference_ids':['safe.1103','safe.1104','runtime-reference.2023-gameobject-166313','runtime-reference.2023-gameobject-166314']} for x in ['launch_deck','launch_gate','launch_bubble']],
              [pin,'safe.1103','safe.1104','src.trinity-2023-spawns','reference.fidelity-footage','measurement.model-height-profile-113534','measurement.detail-sections-113534'],
              [PREFIX+'battlefield.cpp',PREFIX+'match.cpp',PREFIX+'bots.cpp',PREFIX+'client.cpp',PREFIX+'tests.cpp'],
              'Independent native bridge frames and pitches, continuous faceted pendant skins with broad offset heels, pale shoulders, rails and abutments. Start safe locations use project-authored supported floating rocks and a purple preparation bubble; native jumps replace the retired speculative ramps. The rock shape and support approximate rather than copy source topology.',
              'Replace endpoints, aprons, procedural structure and route support together. Remove the start gate/bubble identities from Match::open, bot takeoff handling, component-admission portals and starting-rock supports when retiring these recipes.'),
    ]
    assets=[]
    by_visual={}
    for r in layout['placements']:by_visual.setdefault(r['visual'],set()).update(r['reference_ids'])
    for id,ids in sorted(by_visual.items()):
        assets.append(dict(id=id,reference_ids=sorted(ids),placement_records=PREFIX+'reference_layout.json#placements[id]',
                           removal='Remove/replace the procedural family and every numeric placement with this visual ID. Original static meshes are not runtime dependencies.'))
    data['visual_groups'].append(group('visuals.posed-scenery',[PREFIX+x for x in ['reference_props.cpp','prop_profiles.inc','reference_placements.inc','reference_layout.json','battlefield.cpp']],
        assets,[pin,'measurement.detail-floating-rock-profiles','measurement.detail-effect-family-separation','measurement.detail-small-prop-roles'],[PREFIX+'battlefield.cpp',PREFIX+'match.cpp',PREFIX+'match.hpp','src/sim/objects.cpp','src/view/renderer.cpp'],
        'All 1,102 direct scenery/effect records retain stable source IDs, original scales, full-pose envelope centers and native yaw. The two start-overhang records guide supported rock replacements and are not drawn a second time. Seven rock families use coarse measured section envelopes and closed periodic skins. Non-colliding floating rocks and lightning use five-degree pitch/roll variants, at most 2.5 degrees per source angle. Floating particles, lightning, urns, masks, bowls and sacks have distinct authored roles. Match owns an explicitly native eight-second staggered cycle with two 100ms flashes; deployment/results hide lightning. Original source emission/animation/alpha timing, other scenery tilt and fine topology remain approximate.',
        'Remove/replace all listed family recipes, placement records, compiled inputs and their builder call together. Preserve every unrelated mode. No external client-model file is loaded.'))
    data['placement_inputs']=[dict(id=r['id'],path=PREFIX+'reference_layout.json',record_id=r['id'],
        provenance='project-authored-recreation',copyright_sensitive=True,distribution_review_required=True,
        reference_ids=r['reference_ids'],runtime_consumers=[PREFIX+'reference_placements.inc',PREFIX+'battlefield.cpp',r['visual']],
        removal='Remove this ID from the numeric authoring ledger and regenerate reference_placements.inc; remove an unused family only after its final consumer is gone.') for r in layout['placements']]
    for record in data['placement_inputs']:
        if record['id'] in ('placement.995848','placement.995856'):
            record['runtime_consumers']=[PREFIX+'reference_placements.inc',PREFIX+'battlefield.cpp','stormglass:launch_deck']
            record['adaptation']='The retained source pose/envelope guides a supported starting-rock replacement; the visual-only source proxy is suppressed to avoid a second cap.'
    data['road_inputs']=[dict(id=r['id'],path=PREFIX+'reference_layout.json',record_id=r['id'],
        provenance='project-authored-recreation',copyright_sensitive=True,distribution_review_required=True,
        reference_ids=[r['id'],'environment.minimap-crop'],runtime_consumers=[PREFIX+'road_survey.inc',PREFIX+'landform.cpp'],
        removal='Replace/remove this painted centerline in the authoring survey, regenerate road_survey.inc, and review the terrain palette. Navigation uses native terrain/commands separately.') for r in layout['painted_roads']]
    data['ownership_placement_inputs']=[dict(id=r['id'],path=PREFIX+'reference_layout.json',record_id=r['id'],
        provenance='project-authored-recreation',copyright_sensitive=True,distribution_review_required=True,
        reference_ids=[r['runtime_reference_id'],'src.trinity-2023-spawns'],
        runtime_consumers=[PREFIX+'ownership_survey.inc',PREFIX+'battlefield.cpp',PREFIX+'match.cpp','stormglass:signal_mast'],
        removal='Replace/remove this standard placement and its owning-site/color binding, regenerate ownership_survey.inc, and validate neutral/captured/contested states together.') for r in layout['ownership_standards']]
    data['entrance_inputs']=[dict(id=r['id'],path=PREFIX+'reference_layout.json',record_id=r['id'],
        provenance='project-authored-recreation',copyright_sensitive=True,distribution_review_required=True,
        reference_ids=[r['id'],pin],runtime_consumers=[PREFIX+'landform.hpp',PREFIX+'landform.cpp',PREFIX+'landmarks.cpp',PREFIX+'battlefield.cpp'],
        removal='Replace the model-specific forward-axis/yaw mapping together with shell, door, stairs, paving, terrain cap and approach. Verify against a fixed north-up source/native view; a model-relative camera can hide a wrong world heading.') for r in layout['entrance_orientation']]
    data['visual_groups'] += [
        group('visuals.pickups',[PREFIX+'content/powerups.json'],[{'id':'stormglass:'+x,'reference_ids':['src.trinity-2023-spawns']} for x in ['swiftness','renewal','fury']],
              ['src.trinity-2023-spawns','D:/Battleground Research/Eye of the Storm/data/extra-art.json'],[PREFIX+'content/pack.json',PREFIX+'battlefield.cpp',PREFIX+'match.cpp','src/view/renderer.cpp'],
              'Independent pack copies of project-authored boots, healing orb and armored fist recipes. Contact/effects are native. Source spawn candidates guide placement; shared recipe source is tools/battlegrounds/author_powerups.py.',
              'Remove/replace these three IDs, pack file registration, ground-effect placements and match pickup table together. Keep Gulch and Coppermere copies and the shared authoring tool unless separately authorized.'),
        group('visuals.objective-bindings',[PREFIX+'field_props.cpp',PREFIX+'ownership_survey.inc'],[{'id':'stormglass:'+x} for x in ['signal_mast','signal_pennant','signal_stone','waystone']],
              [pin,'site.central-flag','src.trinity-2023-spawns'],[PREFIX+'battlefield.cpp',PREFIX+'client.cpp',PREFIX+'match.cpp'],
              'Original procedural pennant/cloth/crest, twelve community-reported standards with per-site ownership binding, and grave markers. Fallback waves return to supported starting rocks. The measured center cannon base supplies the supported flag stand.',
              'Replace/remove the standard/flag/grave IDs and their simulation/presentation bindings together. signal_stone is a retained unused recipe and can be removed independently after verifying no consumers.'),
        group('visuals.hud-and-map',[PREFIX+'hud.cpp',PREFIX+'map_projection.hpp',PREFIX+'content/teams.json',PREFIX+'content/pack.json'],
              [{'id':'stormglass:'+x} for x in ['hud_scores','map','court_glyphs','pennant_glyph','aurora','cinder']],
              ['D:/Battleground Research/Eye of the Storm/docs/hud-audio.md','src.video-retail-2026'],[PREFIX+'client.cpp','src/app/front_menu.cpp'],
              'Project-authored paired score ribbons/crests, four architectural silhouettes and neutral flag state. PaperMap crops the square atlas gutters before drawing the rectangular chart and projects markers from the same strip bounds. Blue/red palette and source/native index order are reference-guided; all game-facing names remain original provisional labels.',
              'Replace score, court, flag and map drawing routines with their call sites, team colors and labels. No shared SVG/icon aliases or external raster artwork were added.'),
        group('visuals.recipe-helper',[PREFIX+'recipe_builder.hpp'],[],[],[PREFIX+'landmarks.cpp',PREFIX+'field_props.cpp',PREFIX+'reference_props.cpp'],
              'Generic native primitive composition and physical normalization helper.',
              'May be retained as reusable project content after removing mode-specific namespace, palette and callers. It contains no original model mesh or texture payload.','reusable-project-content'),
    ]
    sounds=json.loads((MODE/'content/sounds.json').read_text())['sounds']
    data['audio_groups']=[group('audio.events',[PREFIX+'content/sounds.json'],[r['id'] for r in sounds],
        ['D:/Battleground Research/Eye of the Storm/docs/hud-audio.md','src.video-retail-2026'],[PREFIX+'client.cpp',PREFIX+'content/pack.json'],
        'Project-authored synthesized waveforms. Match commit events drive countdown/start, capture, pickup/drop/reset/delivery and result cues. Reference SoundKits 3439, 8173, 8212, 8174, 8213, 8192, 8454 and 8455 guide event roles; original samples are not used.',
        'Remove/replace each sound ID with cue_ids/emit mapping and pack sound registration. Shared synthesized combat, mount and ambience infrastructure remains reusable.')]
    data['bindings']=old['bindings']
    for r in data['bindings']:
        r.setdefault('provenance','reusable-project-content')
        r.setdefault('copyright_sensitive',False);r.setdefault('distribution_review_required',False)
        r.setdefault('reference_ids',[])
        r.setdefault('removal','Remove these Stormglass-specific bindings with the optional mode; preserve unrelated content and native infrastructure.')
    roster=next(r for r in data['bindings'] if r['id']=='catalog.roster')
    roster['derivation']='Original provisional title, team identities and landmark labels. Team colors and score styling are reference-guided and inventoried in visuals.hud-and-map.'
    build=next(r for r in data['bindings'] if r['id']=='shared.build')
    if 'curved_stormglass_visual_tests' not in build['consumers']:build['consumers'].append('curved_stormglass_visual_tests')
    evidence=next(r for r in data['bindings'] if r['id']=='local.evidence')
    evidence.update(provenance='external-reference-only',copyright_sensitive=True,distribution_review_required=True,
        reference_ids=[pin],removal='Local source/model comparison sheets include original research-reference imagery alongside native captures. They are not installed or cleared for distribution. Review/remove these local sheets separately; preserve the read-only research archive and unrelated captures.')
    if 'out/stormglass-fidelity-20261118' not in evidence['paths']:evidence['paths'].append('out/stormglass-fidelity-20261118')
    if 'out/stormglass-detail-20261118' not in evidence['paths']:evidence['paths'].append('out/stormglass-detail-20261118')
    data['bindings']=[r for r in data['bindings'] if r['id'] not in ['shared.hidden-colliders','shared.suspended-land-material','authoring.validation']]
    data['bindings'] += [
        group('shared.hidden-colliders',['src/content/catalog.hpp','src/content/catalog.cpp','src/assets/mesh.cpp','docs/RECIPES.md'],
              ['PartRecipe.collision_only'],[],[PREFIX+'recipe_builder.hpp',PREFIX+'landmarks.cpp',PREFIX+'reference_props.cpp',PREFIX+'tests_mesh.cpp'],
              'Reusable recipe flag: validated solid parts retain native collision/support and emit no render vertices. Procedural visible skins are separate authored parts.',
              'Retain as generic content capability after excluding the mode, or remove the parser/member/mesh branch and its documented contract together after checking all callers.','reusable-project-content'),
        group('shared.suspended-land-material',['src/view/landscape_shaders.hpp'],['suspended-land purple shale material'],
              [pin,'D:/Battleground Research/Eye of the Storm/docs/materials-environment.md'],['src/view/landscape.cpp',PREFIX+'landform.cpp'],
              'Procedural purple shale, strata, cracks and muted seam color are tuned against the reference. No sampled source pixels or textures are bundled. The shared shader remains present when this optional mode is excluded.',
              'Replace/parameterize the suspended-land material branch when removing all reference-derived presentation; preserve unrelated landscape shaders.'),
        group('authoring.validation',[PREFIX+'tests.cpp',PREFIX+'tests_mesh.cpp',PREFIX+'client.cpp',PREFIX+'REBUILD.md',PREFIX+'FIDELITY.md','tools/stormglass/author_reference.py','tools/stormglass/update_provenance.py','tools/stormglass/audit_reference.py','tools/stormglass/audit_placement.py','tools/stormglass/audit_detail.py'],
              ['survey compiler','provenance compiler','native traversal/rules/bot checks','native renderer diagnostic','native closed-skin and source-section audit'],[pin],
              ['local task evidence',PREFIX+'CMakeLists.txt'],
              'Explicit offline authoring and validation. Diagnostic cameras and fixtures follow the measured map and native access adaptations. External archive reads occur only in the explicitly invoked authoring tool.',
              'Remove mode tests, cameras, source paths and authoring scripts with the optional source unit. Preserve unrelated build/test infrastructure.'),
    ]
    runtime=next(r for r in data['bindings'] if r['id']=='runtime.install')
    runtime['paths']=['assets/stormglass','docs/STORMGLASS.md','docs/STORMGLASS_REBUILD.md','docs/STORMGLASS_FIDELITY.md','notices/stormglass-provenance.json','notices/stormglass-reference-layout.json']
    data['retired_baseline']=dict(source_snapshot='out/stormglass-rebuild-20261118/retired-source',
        retained_evidence='out/stormglass-20261117/evidence',replacement_document=PREFIX+'REBUILD.md',
        retired_ids=['stormglass:ruined_arcade','stormglass:drift_shale','stormglass:shale_outcrop','stormglass:lensing_shards','stormglass:glimmerfern','stormglass:salvage'],
        policy='Keep the compact snapshot/manifest for review or rollback. It is not an authoring template for the rebuilt map. No source changes are staged, committed or published.')
    (MODE/'provenance.json').write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8',newline='\n')
    print(f'Inventoried {len(assets)} scenery/effect recipe IDs, {len(data["placement_inputs"])} stable placement records and all native mode bindings.')


if __name__=='__main__':main()
