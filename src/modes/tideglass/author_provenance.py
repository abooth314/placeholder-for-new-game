"""Regenerate the mode-owned reference/removal inventory from authoring inputs."""
import json
from pathlib import Path
HERE=Path(__file__).resolve().parent
PREFIX='src/modes/tideglass/'
def record(id,paths,refs,consumers,composition,provenance='project-authored-recreation',assets=None):
    return dict(id=id,provenance=provenance,copyright_sensitive=True,distribution_review_required=True,
        paths=[PREFIX+p for p in paths],reference_ids=refs,consumers=consumers,composition=composition,
        assets=assets or [],removal='Replace the named editable recipes/data and their native consumers together, retaining matched solids, supports, apertures and placement frames; or disable CURVED_BUILD_TIDEGLASS and install into a fresh runtime.')
survey=json.load(open(HERE/'survey.json'));groups=[]
groups.append(record('terrain.gilneas-70783',['landform.cpp','landform.hpp','hydrology.cpp','hydrology.hpp','buildings.hpp','structure_fit.hpp','author_fit.py','ship.hpp','survey.inc','routes.inc','wall_layout.inc','reconstruction.json','survey.json','author_reference.py'],
    ['db2.70783.Map.761','boundary.ui-map','site.overlook','sector.nw-island-wrecks','sector.n-offshore-fleet','sector.ne-horde-cliffs','sector.e-mines-rim','sector.se-wall-rainbow','sector.s-waterworks-rim','sector.sw-stronghold','sector.w-lighthouse-coast'],
    [PREFIX+'battlefield.cpp','src/world/terrain.cpp','src/view/landscape.cpp','src/view/terrain_atlas.cpp'],
    'Build-70783 numeric relief and liquid cells, source-positioned districts, route station grades and explicitly native admission perimeter. A signed Fermi fit replaces the rejected diagonal channel.'))
groups.append(record('placements.gilneas-70783',['reference_placements.inc','battlefield.cpp','battlefield.hpp','survey.json'],
    [p['id'] for p in survey['placements']], [PREFIX+'battlefield.cpp','src/sim/objects.cpp','src/view/scene_batch.cpp'],
    'Every ADT source placement is inventoried. Accepted families retain numeric XY, yaw and scale. The --survey native-metrics.json export records clearance omissions with source IDs in placement_decisions; major assemblies are separately authored.'))
groups.append(record('reference.selected-attachments',['survey.json','author_reference.py','author_furnishings.py','furnishings.inc','furnishings.json','ship_furnishings.inc','ship_furnishings.json'],
    [p['id'] for p in survey['selected_attachments']],[PREFIX+'author_rebuild.py',PREFIX+'README.md'],
    'Global plus occurrence-selected WMO attachment sets are fully inventoried. furnishings.json records room-frame numeric fits, family approximations and explicit native floor/aisle omissions. Other sets remain reference-only; current visibility and exact mesh parity are not claimed.'))
groups.append(record('structures.mine-loop',['mine.hpp','mine_layout.inc','landform.cpp'],
    ['model.70783-313786','placement.70783-6023852','struct.mine','site.mines'],[PREFIX+'battlefield.cpp','src/world/terrain.cpp','src/sim/walking.cpp'],
    'Portal-aligned loop, separate large and small chamber envelopes, hallway and entry. Native flat lower floors and segmented rock shells are qualified adaptations; visibility portals do not prove ordinary live entry.'))
models={'cottage':[1575944],'house_e':[308349],'house_c':[255414],'house_c_roof':[255414],'stronghold_hall':[457550],
    'stronghold_spire':[457550],'stronghold_tower':[457550],'stronghold_fence':[457550],'stronghold_gate_return':[457550],'side_pier':[427035],'lighthouse_base':[308564],'lighthouse_shaft':[308564],'lighthouse_upper':[308564],
    'lighthouse_lantern':[308564],'broken_lighthouse':[307724],'fixed_bridge':[6996187],
    'dock':[427035],'gangway':[427035],'ship_mid':[427035,116334],'ship_bow':[427035,116334],
    'ship_stern':[427035,116334],'ship_rig':[427035,116334],'ship_bowsprit':[427035,116334],'wreck':[111513,111520,114871,114878,114880],
    'ruin':[308869],'ruin_upper':[308869],'great_wall':[457667],'wall_foundation':[457667],'wall_tower':[457667],'wall_tower_roof':[457667],
    'landing_closed_gate':[427035],'landing_open_leaf':[427035],'landing_standard':[427035],
    'stronghold_closed_gate':[457550],'stronghold_open_leaf':[457550],'stronghold_gate_torch':[457550],
    'mine_segment':[313786],'mine_open_segment':[313786],'mine_room':[313786],'mine_room_wall':[313786],
    'mine_entry_ramp':[313786],'mine_entrance':[313786],'mine_throat':[313786],'rowboat':[575272]}
for file in ['scenery.json','details.json','interiors.json']:
    for visual in json.load(open(HERE/'content'/file))['visuals']:
        family=visual['id'].split(':')[1]
        family=family.removesuffix('_panel')
        if family.startswith('track_grade_'):family='track'
        refs=[f'model.70783-{n}' for n in models.get(family,[])]
        if family=='worgen_barricade':
            refs += sorted(p['id'] for p in survey['placements'] if p['file_data_id']==308640)
        waterfall_rocks={'waterfall_rock_ground':313756,'waterfall_rock_pillar':313759,'waterfall_rock_wall':313764}
        if family in waterfall_rocks:
            refs += sorted(p['id'] for p in survey['placements'] if p['file_data_id']==waterfall_rocks[family])
            refs.append('research.tideglass-waterfall-rocks-20261120')
        if family in ('landing_closed_gate','landing_open_leaf','landing_standard'):refs.append('source.video.midnight-warrior')
        if family in ('stronghold_closed_gate','stronghold_open_leaf','stronghold_gate_torch'):refs.append('source.video.midnight-blitz')
        if family=='ship_mid':refs.append('source.video.out-of-bounds')
        if family in ('house_c','house_c_roof','ship_bow','ship_stern','ship_bowsprit','stronghold_fence'):
            refs.append('detail2.70783-'+str(255414 if family.startswith('house_c') else 457550 if family=='stronghold_fence' else 427035)+'-sections')
        refs += sorted(set(p['id'] for p in survey['placements'] if p['recipe_family']==family))
        furnishings=json.load(open(HERE/'furnishings.json'))
        refs += [r['id'] for r in furnishings['records'] if r['family']==family and r['decision'].startswith('authored')]
        refs += [r['id'] for r in json.load(open(HERE/'ship_furnishings.json'))['records'] if r['family']==family and r['decision'].startswith('authored')]
        fixture_refs={r['file_data_id']:r['id'] for r in survey.get('fixture_measurements',[])}
        refs += sorted(set(fixture_refs[p['file_data_id']] for p in survey['placements'] if p['recipe_family']==family and p['file_data_id'] in fixture_refs))
        fitted_ids={r['id'] for r in furnishings['records'] if r['family']==family and r['decision'].startswith('authored')}
        fitted_ids.update(r['id'] for r in json.load(open(HERE/'ship_furnishings.json'))['records'] if r['family']==family and r['decision'].startswith('authored'))
        refs += sorted({fixture_refs[a['file_data_id']] for a in survey['selected_attachments'] if a['id'] in fitted_ids and a['file_data_id'] in fixture_refs})
        if family=='pine_upper':refs.append(fixture_refs[254287])
        if not refs:refs=['docs/presentation.md' if family in ['signal_post','contention'] else 'rule.pickups' if family in ['swiftness','renewal','fury'] else 'site.gilnean-stronghold','site.horde-landing']
        author_paths=['content/'+file,'author_rebuild.py','author_scenery.py']
        if family in ('cottage','house_e','house_c','house_c_roof','stronghold_hall'):
            author_paths+=['author_buildings.py','author_interiors.py','room_reference_fit.json']
            refs.append('reference.gilnean-rooms-20261122')
        if family.startswith('mine_'):
            author_paths+=['author_mine.py','room_reference_fit.json']
            refs.append('reference.gilnean-rooms-20261122')
        if family=='mine_entrance':author_paths.append('author_mine_entrance.py')
        if family.startswith('ship_'):
            author_paths+=['author_ship_detail.py','ship_reference_fit.json']
            refs.append('reference.owner.ship-20261122')
        if family=='track':author_paths.append('track_fit.json')
        groups.append(record('visual.'+visual['id'].split(':')[1],author_paths,refs,
            [PREFIX+'battlefield.cpp','src/assets/mesh.cpp','src/world/objects.cpp','src/view/scene_batch.cpp'],
            'Project-authored editable primitive mesh/material recipe with native physical collision/support where declared. No third-party model/texture is a runtime asset.',assets=[visual['id']]))
groups.append(record('presentation.labels-icons-hud',['hud.cpp','content/pack.json','content/teams.json','README.md'],
    ['site.lighthouse','site.waterworks','site.mines','docs/presentation.md'],[PREFIX+'client.cpp','src/app/front_menu.cpp'],
    'Source-specific objective names, lighthouse/water/mine pictograms and resource-state row. Provisional mode/team names and stable session/faction IDs remain project labels.'))
groups.append(record('rules.blitz-2026',['rules.cpp','rules.hpp','match.cpp','match.hpp','tests.cpp'],
    ['rule.blitz-scoring','rule.blitz-cap','rule.capture-current','rule.assault-defend','rule.no-expiring-gilneas-nodes','source.video.midnight-blitz','source.video.out-of-bounds','source.blizzard-blitz-2023'],
    [PREFIX+'client.cpp',PREFIX+'hud.cpp'],'Eight actors, 4s interaction, 30s contention, discrete 0/2/5/30 awards each second and clamped 1500 cap. Native prep, waves, pickups and timeout remain separately identified prototype policies.'))
groups.append(record('audio.mode-bindings',['content/sounds.json','client.cpp'],['docs/audio.md','docs/presentation.md','data/audio-correlation-midnight-blitz.json'],
    ['src/audio/audio.cpp','src/audio/synth.cpp',PREFIX+'client.cpp'],
    'Project-authored surf, release, claim, secured and result synthesis patches; cue timing observes native match transitions. No copied recordings. Remove mode cue bindings with the optional pack.',assets=['tideglass:release','tideglass:surf','tideglass:claim','tideglass:secure','tideglass:result','core:heal']))
result=dict(schema=1,mode='tideglass',title='Tideglass Reach',reference_product='World of Warcraft / Battle for Gilneas (Blizzard Entertainment)',
    scope='Reference-guided reconstruction and full source/runtime replacement/removal inventory. Group flags and reference IDs apply to every listed asset.',copyright_sensitive=True,distribution_review_required=True,public_license_assigned=False,
    provenance_classes={
        'external-reference-only':dict(rights='Third-party evidence remains in the external research archive. No redistribution permission is recorded.'),
        'project-authored-recreation':dict(rights='Editable code/recipes patterned after the named reference. Owner publication review required; no public license assigned.'),
        'reusable-project-content':dict(rights='Generic project mechanics/recipes. Mode-specific bindings remain tracked; no public project license assigned.')},
    reference_index=[dict(id='research.battle-for-gilneas.70783',provenance='external-reference-only',archive='D:/Battleground Research/Battle for Gilneas',
       files=['README.md','docs/coordinates.md','docs/atlas.md','docs/interiors.md','docs/terrain.md','docs/boundaries.md','docs/rules.md','docs/presentation.md','docs/audio.md','docs/fidelity-20261118.md','docs/detail2-20261118.md','data/detail2-20261118.json','data/fidelity-20261118.json','data/fixtures-fidelity-20261118.json','data/claims-fidelity-20261118.json','data/models.json','data/model-groups.json','data/sectors.json','data/timing.csv','data/observations.json','evidence/additions/tideglass-20261120-barricade/README.md','evidence/additions/tideglass-20261120-waterfall/README.md'],
       copyright_sensitive=True,distribution_review_required=True,runtime_dependency=False),
       dict(id='research.tideglass-waterfall-rocks-20261120',provenance='external-reference-only',archive='D:/Battleground Research/Battle for Gilneas',
            files=['evidence/additions/tideglass-20261120-waterfall/README.md'],
            copyright_sensitive=True,distribution_review_required=True,runtime_dependency=False)],visual_groups=groups,
    shared_pieces=[dict(id='shared.powerup-generators',paths=['tools/battlegrounds/author_powerups.py'],provenance='reusable-project-content',reference_ids=['rule.pickups'],
        copyright_sensitive=True,distribution_review_required=True,consumers=[PREFIX+'author_rebuild.py'],removal='Remove this mode generator import and its three copied namespaced recipes. Preserve Coppermere/Gulch consumers.'),
        dict(id='shared.native-observers',paths=['src/app/main.cpp','src/ui/character_hud.cpp','src/audio/synth.cpp','src/world/terrain.hpp','src/world/terrain.cpp','src/view/landscape.cpp','src/sim/objects.cpp','tests/landscape_tests.cpp','docs/GEOMETRY.md'],provenance='reusable-project-content',
             copyright_sensitive=True,distribution_review_required=True,reference_ids=['docs/presentation.md'],consumers=['curved_tideglass_client'],
             removal='Remove only CURVED_HAS_TIDEGLASS dispatch/diagnostic branches in main.cpp; retain generic HUD/audio owners and other mode registrations.')],
    dependency_edges=[dict(**{'from':a,'to':b,'kind':k}) for a,b,k in [('tideglass:reach','core','pack'),('curved_tideglass_domain','curved_domain','native'),('curved_tideglass_client','curved_presentation','native'),('curved_world','curved_tideglass_client','optional')]],
    removal=dict(exclude='Configure CURVED_BUILD_TIDEGLASS=OFF and install into a new empty runtime. Overlay installs may retain stale files.',
        source=['Remove only Tideglass option/add_subdirectory in CMakeLists.txt.','Remove only guarded Tideglass dispatch/aliases/diagnostics in src/app/main.cpp.','Remove Tideglass inventory entry in tools/test.ps1.','Remove src/modes/tideglass after removing those consumers.'],
        runtime=['assets/tideglass','docs/TIDEGLASS.md','notices/tideglass-provenance.json'],aliases=['reach','tideglassreach','tideglass:reach'],
        shared_assets='Preserve all other modes, shared mechanics and generic recipes; audit the listed shared pieces for loose bindings.'))
(HERE/'provenance.json').write_text(json.dumps(result,indent=2)+'\n')
print(len(groups),'provenance groups;',sum(len(g['assets']) for g in groups),'recipe assets')
