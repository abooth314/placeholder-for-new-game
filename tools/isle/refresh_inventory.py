"""Refresh the mode's machine-readable removal inventory from authored inputs.

The optional archive supplies source metadata only. No source art is installed.
"""
from pathlib import Path
import argparse,json

ROOT=Path(__file__).resolve().parents[2]

def save(path,value):
    path.write_text(json.dumps(value,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    path=ROOT/'src/modes/saltwake/provenance.json';data=json.loads(path.read_text(encoding='utf-8'))
    records={row['id']:row for row in data['records']}
    structures=records['structures-and-scenery']
    for name in ('ship_art.hpp','equipment_art.hpp','equipment_art.cpp','alliance_ship.cpp','horde_ship.cpp',
                 'dock_ship.cpp','furnishings.cpp','furnishing-survey.hpp','furnishing-survey.json'):
        structures['paths'].append('src/modes/saltwake/'+name)
    structures['paths'].append('src/modes/saltwake/content/visuals-4.json')
    structures['paths'] += ['src/modes/saltwake/content/quarry-detail.json',
                            'src/modes/saltwake/content/refinery-detail.json',
                            'src/modes/saltwake/content/docks-major.json',
                            'src/modes/saltwake/content/quarry-major.json',
                            'src/modes/saltwake/content/quarry-gangway-major.json',
                            'src/modes/saltwake/content/coast-icebergs.json',
                            'src/modes/saltwake/content/quarry-scatter.json',
                            'src/modes/saltwake/coast-icebergs.hpp',
                            'src/modes/saltwake/coast-icebergs-survey.json',
                            'src/modes/saltwake/quarry-scatter.hpp',
                            'src/modes/saltwake/quarry-scatter-survey.json',
                            'src/modes/saltwake/extra-trees.hpp',
                            'src/modes/saltwake/extra-trees-survey.json',
                            'src/modes/saltwake/docks-relief.hpp',
                            'src/modes/saltwake/docks-relief-survey.json',
                            'src/modes/saltwake/content/landscape/docks-relief.lnd',
                            'src/modes/saltwake/content/landscape/docks-relief.json',
                            'src/modes/saltwake/content/landscape/coast-icebergs.lnd',
                            'src/modes/saltwake/content/landscape/coast-icebergs.json',
                            'src/modes/saltwake/content/landscape/quarry-scatter.lnd',
                            'src/modes/saltwake/content/landscape/quarry-scatter.json',
                            'src/modes/saltwake/content/landscape/extra-trees.lnd',
                            'src/modes/saltwake/content/landscape/extra-trees.json']
    structures['source_ids']+=['src.video.-kt20PMGJ8U','src.video.V-M7gsp9A6E','src.trinitycore-battlegroundic-h','src.m2-format','src.wmo-format']
    records['terrain.survey']['paths'] += ['src/modes/saltwake/background-survey.hpp','src/modes/saltwake/background-survey.json']
    records['rules-and-presentation']['paths'] += ['src/modes/saltwake/map_view.hpp','src/modes/saltwake/map_atlas.hpp','src/modes/saltwake/map_atlas.cpp']
    validation=records['source-and-validation']
    validation['paths'] += ['src/modes/saltwake/placement_report.hpp','docs/isle-of-conquest/placement-source-controls.json',
        'docs/isle-of-conquest/FIDELITY.md','src/modes/saltwake/detail_report.hpp',
        'docs/isle-of-conquest/SCATTER-ROCKS.md','src/modes/saltwake/circulation_tests.cpp',
        'docs/isle-of-conquest/QUARRY-DETAIL-20261120.md','docs/isle-of-conquest/REFINERY-DETAIL-20261120.md',
        'docs/isle-of-conquest/DOCKS-MAJOR-20261120.md','docs/isle-of-conquest/QUARRY-MAJOR-20261120.md',
        'docs/isle-of-conquest/KEEP-INTERIORS-20261120.md','docs/isle-of-conquest/COAST-MAJOR-20261120.md',
        'docs/isle-of-conquest/DOCKS-TERRAIN-20261120.md',
        'tools/isle/author_quarry_gangway.cpp']
    validation['paths'] += [p.relative_to(ROOT).as_posix() for p in (ROOT/'tools/isle').glob('*.py')]
    validation['source_ids'] += ['src.trinitycore-battlegroundic-h','src.video.QB8amQQQzmE']
    for row in records.values():
        row['paths']=sorted(set(row['paths']))
        row['source_ids']=sorted(set(row.get('source_ids',[])))
    old_ids={v for g in data.get('asset_groups',[]) for v in g['visual_ids']}
    groups=[];active=set()
    content=ROOT/'src/modes/saltwake/content'
    manifest=json.loads((content/'pack.json').read_text(encoding='utf-8'))
    for recipe in sorted(content/name for name in manifest['files']):
        document=json.loads(recipe.read_text(encoding='utf-8'))
        if 'visuals' not in document:continue
        ids=sorted(v['id'] for v in document['visuals']);active.update(ids)
        groups.append({'id':'procedural-'+recipe.stem,'provenance':'project-authored-recreation',
            'recipe':recipe.relative_to(ROOT).as_posix(),'visual_ids':ids,
            'source_ids':structures['source_ids'],'consumers':['curved_saltwake_domain','curved_saltwake_client','src/view/renderer.cpp'],
            'copyright_sensitive':True,'distribution_review_required':True,
            'removal':'Replace this complete recipe group and its placements/supports, or exclude the mode.'})
    data['asset_groups']=groups
    data['retired_visual_ids']=sorted(set(data.get('retired_visual_ids',[]))|(old_ids-active))
    data['retirement_notes']={'saltwake:oil_surface_*':'Removed unsupported opaque oil overlays; the pinned LiquidType1 row is Water. Native liquid faces use the retained levels and beds.'}
    save(path,data)
    index=ROOT/'docs/isle-of-conquest/source-index.json';refs=json.loads(index.read_text(encoding='utf-8'))
    known={r['id']:r for r in refs['records']}
    archive={r['id']:r for r in json.loads((a.archive/'data/sources.json').read_text(encoding='utf-8'))['records']}
    required={sid for row in data['records']+groups for sid in row.get('source_ids',[])}
    for sid in required:
        if sid not in archive:raise ValueError('Missing archive source '+sid)
        known[sid]=archive[sid]
    refs['records']=[known[sid] for sid in sorted(known)];save(index,refs)
    print(json.dumps({'mode_paths':len({p for r in data['records'] for p in r['paths']}),
        'active_visuals':len(active),'retired_visuals':len(data['retired_visual_ids']),'sources':len(known)}))

if __name__=='__main__':main()
