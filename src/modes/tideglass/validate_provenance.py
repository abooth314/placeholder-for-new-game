"""Check mode-owned recipe/removal coverage without the external archive."""
import json
from collections import Counter,defaultdict
from pathlib import Path
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
p=json.load(open(HERE/'provenance.json'))
pack=json.load(open(HERE/'content/pack.json'))
recipes=[]
for name in pack['files']:
    assert (HERE/'content'/name).stat().st_size<=2097152,(name,'native 2 MiB input limit')
    data=json.load(open(HERE/'content'/name))
    assert len(data.get('visuals',[]))<=64,(name,'visuals exceed the native per-file limit')
    recipes.extend(v['id'] for v in data.get('visuals',[]))
    recipes.extend(s['id'] for s in data.get('sounds',[]))
listed=set()
for g in p['visual_groups']:
    assert g['copyright_sensitive'] is True and g['distribution_review_required'] is True,g['id']
    assert g['reference_ids'] and g['consumers'] and g['removal'],g['id']
    for path in g['paths']:assert (ROOT/path).is_file(),path
    listed.update(g['assets'])
assert set(recipes)<=listed,set(recipes)-listed
assert len(recipes)==len(set(recipes))
survey=json.load(open(HERE/'survey.json'))
assert all(r['copyright_sensitive'] and r['distribution_review_required'] for r in survey['placements'])
assert len(set(r['id'] for r in survey['placements']))==len(survey['placements'])
attachments=survey['selected_attachments']
assert len({r['id'] for r in attachments})==len(attachments)
assert all(r['copyright_sensitive'] and r['distribution_review_required'] for r in attachments)
references={ref for group in p['visual_groups'] for ref in group['reference_ids']}
assert {r['id'] for r in attachments}<=references
assert p['removal']['runtime']==['assets/tideglass','docs/TIDEGLASS.md','notices/tideglass-provenance.json']
for name in pack['files']:
    data=json.load(open(HERE/'content'/name))
    for v in data.get('visuals',[]):
        assert len(v['parts'])<=640,v['id']
        for part in v['parts']:
            if part.get('collision_only'):assert part.get('solid'),v['id']
            if part.get('solid'):assert part['primitive'] in ('box','cone','roof','ellipsoid'),v['id']
            assert all(abs(x)<=48 for key in ['center','end','tip'] for x in part.get(key,[])),v['id']
            if part['primitive'] not in ('cone','beam','triangle','leaf'):
                assert all(.001<=x<=48 for x in part['size']),v['id']
ship=next(v for name in pack['files'] for v in json.load(open(HERE/'content'/name)).get('visuals',[]) if v['id']=='tideglass:ship_mid')
edges=Counter();graph=defaultdict(set)
for part in ship['parts']:
    if part['primitive']!='triangle' or part.get('finish')!='boards':continue
    pts=[tuple(round(x,6) for x in part[k]) for k in ['center','end','tip']]
    for a,b in zip(pts,pts[1:]+pts[:1]):
        edges[tuple(sorted((a,b)))]+=1;graph[a].add(b);graph[b].add(a)
remaining=set(graph);components=0
while remaining:
    components+=1;todo=[remaining.pop()]
    while todo:
        for q in graph[todo.pop()]:
            if q in remaining:remaining.remove(q);todo.append(q)
assert components==2 and max(edges.values())==2,'Both editable hull skins must be connected, manifold strips'
receipt=dict(schema=1,passed=True,recipe_and_sound_ids=len(recipes),provenance_groups=len(p['visual_groups']),
             hull_connected_sides=components,hull_boundary_edges=sum(n==1 for n in edges.values()),
             source_placement_ids=len(survey['placements']),selected_attachment_ids=len(attachments),runtime_external_drive_dependency=False,
             statement='Static packaging/coverage audit. Native load/render and fresh excluded-runtime checks have separate receipts.')
print(json.dumps(receipt,indent=2))
