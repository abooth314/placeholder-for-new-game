"""Refresh the exhaustive, mode-local provenance and removal inventory."""
import json
from pathlib import Path

HERE=Path(__file__).resolve().parent
PREFIX='src/modes/cinderlock/'
def read(p):return json.loads((HERE/p).read_text())
def tracked(identifier,paths,refs,consumers,removal,**extra):
    return dict(id=identifier,paths=paths,reference_ids=refs,consumers=consumers,
                provenance='project-authored-recreation',copyright_sensitive=True,
                distribution_review_required=True,removal=removal,**extra)


def main():
    sources=['src.client-12.1.5.70961','src.trinity-sql','src.video-retail-midnight']
    visuals=[]
    for filename in ['content/'+f for f in read('content/pack.json')['files'] if f!='teams.json']:
        for recipe in read(filename)['visuals']:
            refs=['src.client-12.1.5.70961','ref.viewer-landmarks','ref.official-images']
            if recipe['id'].endswith(('fury_capsule','renewal_capsule')):refs=['ref.project-powerups','src.wowhead-cherry']
            if recipe['id'].endswith('ore_car'):refs+=['model.12.1.5.70961-603231']
            if recipe['id'].endswith(('depot_base','depot_shutter')):refs+=['model.12.1.5.70961-604662']
            if recipe['id'].endswith(('points_box','points_handle')):refs+=['model.12.1.5.70961-604785']
            if recipe['id'].endswith('muster_gate'):refs+=['src.video-short-guide-extra']
            if recipe['id'].endswith('trestle_base'):refs+=['model.12.1.5.70961-322332']
            if recipe['id'].endswith('trestle_head'):refs+=['model.12.1.5.70961-322638']
            if recipe['id'].endswith('trestle_extra'):refs+=['model.12.1.5.70961-324709']
            if recipe['id'].startswith('cinderlock:underfloor_'):refs=['group.12.1.5.70961-1','ref.viewer-landmarks']
            if recipe['id'] in ('cinderlock:moss','cinderlock:moss_3'):refs=['src.client-12.1.5.70961','terrain-flora.moss-profile.'+('589897' if recipe['id'].endswith(':moss') else '589901'),'ref.terrain-flora-source-views']
            visuals.append(tracked(recipe['id'],[PREFIX+filename,PREFIX+'author_scenery.py',PREFIX+'author_fidelity.py',PREFIX+'author_detail.py',PREFIX+'author_terrain.py'],refs,
                [PREFIX+'battlefield.cpp',PREFIX+'detail_placements.inc',PREFIX+'presentation.cpp'],
                'Replace this recipe and every matching fixture/dynamic binding together; keep or deliberately replace its native solids, supports and enclosure. Regenerate the placement ledger and this inventory.'))
    controls=[]
    for identifier,paths,refs in [
        ('cinderlock:survey.floor',['survey.json','survey.inc','survey.hpp','landform.cpp','landform.hpp'],sources),
        ('cinderlock:survey.water',['survey.json','survey.inc','landform.cpp'],['liquid.waterfall','liquid.waterfall3','liquid.lava']),
        ('cinderlock:survey.anchors',['survey.json','landform.hpp','battlefield.cpp'],['site.center','site.alliance-start','site.horde-start','site.troll-depot','site.diamond-depot','site.lava-depot','site.waterfall-depot']),
        ('cinderlock:survey.routes',['survey.json','survey.inc','routes.cpp','routes.hpp'],['route.south','route.north-west','route.north-east','route.east-south','route.east-north','src.trinity-sql']),
        ('cinderlock:survey.perimeter',['survey.json','survey.inc','landform.cpp','battlefield.cpp'],['src.client-12.1.5.70961','ref.coverage-sectors']),
        ('cinderlock:survey.props',['survey.json','detail_placements.inc','placement-ledger.json','author_scenery.py'],['src.client-12.1.5.70961','ref.prop-inventory']),
        ('cinderlock:survey.rooms',['survey.json','battlefield.cpp','landform.cpp','terrain_survey.cpp','passage_surface_clip.hpp','start_drops.json','author_start_drops.py','content/landscape/controls-landform-hpp.lnd'],['site.alliance-start','site.horde-start','src.trinity-sql','src.client-12.1.5.70961','src.video-recent-evoker']),
        ('cinderlock:survey.bridge-water-beds',['bridge_water_beds.json','author_bridge_water_beds.py','landform.cpp','content/landscape/bridge_water_beds.lnd','content/landscape/bridge_water_beds.json'],['fidelity.bridge.water-west','fidelity.bridge.water-east','src.client-12.1.5.70961']),
        ('cinderlock:survey.integral-landmarks',['battlefield.cpp','author_scenery.py'],['site.center','site.troll-depot','site.diamond-depot','site.lava-depot','site.waterfall-depot']),
        ('cinderlock:survey.underfloor',['survey.json','survey.inc','rock_placements.inc','author_scenery.py','battlefield.cpp'],['group.12.1.5.70961-1','ref.viewer-landmarks']),
        ('cinderlock:survey.fidelity-controls',['fidelity.json','fidelity_placements.inc','fidelity_bridges.inc','fidelity_ore.inc','fidelity-ledger.json','author_fidelity.py','battlefield.cpp'],['fidelity.orientation-qualification','fidelity.ruin.broad-stair','fidelity.bridge.water-west','fidelity.bridge.water-east','fidelity.g4-material-12','src.client-12.1.5.70961']),
    ]:
        controls.append(tracked(identifier,[PREFIX+p for p in paths],refs,[PREFIX+'battlefield.cpp',PREFIX+'routes.cpp',PREFIX+'hud.cpp'],
            'Re-author the named numeric controls, procedural placements and physical terrain/support together. Remove all consumers of the retired IDs. Regenerate survey.inc only from reviewed numeric authoring inputs.'))
    controls.append(tracked('cinderlock:survey.detail-planes-and-lower-rock',
        [PREFIX+'detail.json',PREFIX+'author_detail.py',PREFIX+'author_scenery.py',PREFIX+'detail_floor.inc',PREFIX+'rock_placements.inc',PREFIX+'fidelity_placements.inc'],
        ['src.client-12.1.5.70961','detail.wall-plane.east','detail.wall-plane.west','detail.underfloor-section.38.371'],
        [PREFIX+'battlefield.cpp'],
        'Replace the measured masonry planes, lower material-1 rock sections, material-7 outreach fits and hanging-crystal taper classification together with their procedural recipes. Recheck existing routes and headroom.'))
    controls.append(tracked('cinderlock:survey.terrain-and-flora',
        [PREFIX+'terrain.json',PREFIX+'terrain_grids.inc',PREFIX+'terrain_survey.cpp',PREFIX+'terrain_survey.hpp',PREFIX+'author_terrain.py'],
        ['src.client-12.1.5.70961','terrain-flora.surface-group.0','terrain-flora.surface-group.1',
         'terrain-flora.moss-profile.589897','terrain-flora.moss-profile.589901'],
        [PREFIX+'landform.cpp',PREFIX+'battlefield.cpp'],
        'Replace the regular directional depth/floor fields and moss profiles; regenerate the fixed-grid controls and procedural flora, then recheck support/headroom and source-matched renders. Original topology, UVs and texture pixels are excluded.'))
    ui=[]
    for key,refs in [('resource-bars',['src.video-retail-midnight']),('cart-control-meter',['src.video-retail-midnight']),
                     ('survey-map',['ref.coordinate-atlas','ref.ui-projection']),('map-labels',['ref.site-records']),
                     ('deployment-and-results',['src.video-retail-midnight']),('switch-prompts',['src.trinity-sql'])]:
        ui.append(tracked('cinderlock:hud.'+key,[PREFIX+'hud.cpp',PREFIX+'hud.hpp',PREFIX+'content/teams.json'],refs,
            [PREFIX+'client.cpp'],'Replace the scoped geometry, text and state binding in the mode HUD; retain the shared character HUD for other modes. No original icon/font/map pixels are included.'))
    sounds=read('content/audio/cues.json')
    ui.append(tracked('cinderlock:diagnostic.source-cameras',
        [PREFIX+'client.cpp',PREFIX+'diagnostics.cpp',PREFIX+'diagnostics.hpp'],
        ['ref.source-camera-registration','fidelity.orientation-qualification'],[PREFIX+'client.cpp'],
        'Replace the full XYZ registration, signed chart-v atlas projection, native camera-frame determinant, pinned presets and source-right marker checks together. These are native observer captures, separate from the interactive camera/input owner.'))
    cues=[cue for group in sounds.get('groups',[]) for cue in group.get('cues',[])]
    if isinstance(cues,dict):cues=[dict(id=k,**v) for k,v in cues.items()]
    audio=[]
    for cue in cues:
        audio.append(tracked(cue['id'],[PREFIX+'content/audio/cues.json',PREFIX+'content/audio/patches.json'],
            ['ref.audio-records','src.video-retail-midnight'],[PREFIX+'presentation.cpp',PREFIX+'client.cpp'],
            'Remove or replace the cue and every mode event/ambient binding. These are synthesized project recipes; no original recording is packaged.'))
    ledger=read('placement-ledger.json')['placements']
    for p in ledger:
        p.update(consumers=[PREFIX+'battlefield.cpp'],paths=[PREFIX+'detail_placements.inc',PREFIX+'placement-ledger.json'],
                 removal='Replace or remove this exact source ID in the placement authoring input and regenerate its fixture; inspect clearance before reuse.')
    for p in read('fidelity-ledger.json')['placements']:
        ledger.append(tracked('fit.'+p['source_id'],[PREFIX+'fidelity.json',PREFIX+'detail.json',PREFIX+'fidelity_placements.inc',PREFIX+'fidelity-ledger.json',PREFIX+'author_fidelity.py',PREFIX+'author_detail.py'],
            ['src.client-12.1.5.70961'],[PREFIX+'battlefield.cpp'],
            'Re-author or remove this numeric component/footprint fit and regenerate the fixtures; retain matching collision/support checks.',
            recipe_id='cinderlock:'+p['recipe'],native_position=p['point'],native_yaw=p['yaw'],native_scale=p['scale']))
    inventory=dict(schema=1,mode='cinderlock',reference_product='World of Warcraft / Silvershard Mines (Blizzard Entertainment)',
        scope='Intentional, reference-guided procedural reconstruction of Retail 12.1.5.70961, normal 10v10. The flags require owner publication review; they do not record legal clearance.',
        copyright_sensitive=True,distribution_review_required=True,public_license_assigned=False,
        provenance_classes={
            'external-reference-only':{'rights':'Blizzard client data, images, original models/audio and creator footage remain in the D: research archive, outside runtime packages.'},
            'project-authored-recreation':{'rights':'Independently authored procedural geometry/material/synthesis recipes and native code intentionally patterned after reference measurements and presentation. Owner review is required.'},
            'reusable-project-content':{'rights':'Shared project-authored mechanics and authoring infrastructure; mode-specific bindings remain separately replaceable. No public source-code license is assigned.'}},
        reference_index=[PREFIX+'reference-index.json'],visual_groups=visuals,layout_groups=controls,ui_groups=ui,audio_groups=audio,
        placement_records=ledger,
        runtime_placement_inventory=dict(id='cinderlock:all-generated-placements',generator=PREFIX+'client.cpp',
            output='placement-manifest.json in every native diagnostic receipt',
            stable_id_scheme='Original indexed prop IDs are retained; generated placements use recipe ID plus deterministic per-recipe ordinal.',
            source_inputs=[PREFIX+'survey.inc',PREFIX+'detail_floor.inc',PREFIX+'terrain_grids.inc',PREFIX+'terrain_survey.cpp',PREFIX+'detail_placements.inc',PREFIX+'fidelity_placements.inc',PREFIX+'fidelity_bridges.inc',PREFIX+'fidelity_ore.inc',PREFIX+'battlefield.cpp',PREFIX+'landform.cpp'],
            reference_ids=sources,copyright_sensitive=True,distribution_review_required=True,
            consumers=[PREFIX+'client.cpp','src/world/objects.cpp','src/view/renderer.cpp'],
            removal='Replace the indexed fixture or generated placement in its owning authoring source, regenerate, and inspect native clearance. The manifest is evidence outside the packaged runtime.'),
        loose_shared_pieces=[dict(id='shared.regular-terrain-surfaces',paths=['src/world/terrain.hpp','src/world/terrain.cpp','src/view/terrain_surfaces.hpp','src/view/landscape.cpp','src/view/landscape_shaders.hpp','src/view/renderer.hpp','src/view/renderer.cpp','tests/landscape_tests.cpp','docs/GEOMETRY.md','docs/RECIPES.md'],
            provenance='reusable-project-content',copyright_sensitive=True,distribution_review_required=True,
            reference_ids=['src.client-12.1.5.70961'],consumers=[PREFIX+'landform.cpp',PREFIX+'terrain_survey.cpp',PREFIX+'client.cpp'],
            removal='Replace the mode surface_grids/render_ground bindings and diagnostic terrain cut together with its geometry. Shared defaults retain the original visible ground and simulation/navigation. Retain reusable APIs for other consumers; no original mesh is embedded.'),
            dict(id='shared.filament-finish',paths=['src/content/catalog.hpp','src/content/catalog.cpp','src/view/renderer.cpp','docs/RECIPES.md'],
                provenance='reusable-project-content',copyright_sensitive=True,distribution_review_required=True,
                reference_ids=['terrain-flora.moss-profile.589897','terrain-flora.moss-profile.589901'],consumers=[PREFIX+'author_terrain.py'],
                removal='Replace the mode moss recipes before retiring their filaments finish. Keep the generic loader/enum/shader binding together and preserve existing foliage and waterfall finishes.'),
            dict(id='shared.powerup-authoring',paths=['tools/battlegrounds/author_powerups.py'],
            provenance='reusable-project-content',copyright_sensitive=True,distribution_review_required=True,
            reference_ids=['ref.project-powerups'],consumers=[PREFIX+'author_scenery.py'],
            removal='Cinderlock embeds independent generated recipe copies. Remove its import/bindings without changing Coppermere or Gulch.'),
            dict(id='shared.mineral-ground-presentation',paths=['src/world/terrain.hpp','src/view/landscape.hpp','src/view/renderer.cpp','src/view/landscape_shaders.hpp','docs/RECIPES.md'],
                provenance='reusable-project-content',copyright_sensitive=True,distribution_review_required=True,
                reference_ids=['ref.project-mineral-material','src.client-12.1.5.70961'],consumers=[PREFIX+'landform.cpp'],
                removal='Clear the mode mineral_ground binding when replacing its presentation. The default-false generic option and shader can remain for other authored maps; remove the enum/uniform selection/branch together only when no consumer uses it.')],
        dependencies=[dict(id='shared.native-services',provenance='reusable-project-content',
            paths=['src/world/terrain.cpp','src/world/structure.cpp','src/sim/world.cpp','src/sim/swimming.cpp','src/sim/mounts.cpp','src/ui/character_hud.cpp','src/view/renderer.cpp','src/audio/scene.cpp'],
            consumers=[PREFIX+'client.cpp',PREFIX+'match.cpp'],removal='Retain these shared domain and observer services for other maps. They do not require the Cinderlock pack.')],
        packaging=dict(enabled_option='CURVED_BUILD_CINDERLOCK',runtime_paths=['assets/cinderlock/','notices/cinderlock/'],external_content_in_package=[],
            opt_out='Configure -DCURVED_BUILD_CINDERLOCK=OFF and install into a fresh directory. The client/domain/test links and Cinderlock pack/notices are conditional.',
            source_removal='Remove src/modes/cinderlock, its option/add_subdirectory from CMakeLists.txt, conditional include/registry/diagnostic wiring in src/app/main.cpp and required-test entry in tools/test.ps1. Preserve all other registrations.',
            shared_aliases=[],runtime_archive_dependency=False),
        retired=dict(manifest='out/cinderlock-rebuild-20261118/retired-manifest.json',snapshot='out/cinderlock-rebuild-20261118/retired-mode/',
            replacement='The unregistered original compact map, invented condenser/press/kiln architecture, adit and rectangular rim are retired. The snapshot is review/rollback evidence, outside installed runtime.'))
    output=json.dumps(inventory,indent=2)+'\n';path=HERE/'provenance.json'
    if not path.exists() or path.read_text()!=output:path.write_text(output)
    print(f'Provenance: {len(visuals)} recipes, {len(controls)} layout groups, {len(ui)} UI groups, {len(audio)} cues, {len(ledger)} placements.')


if __name__=='__main__':main()
