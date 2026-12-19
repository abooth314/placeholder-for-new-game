"""Offline inventory/exclusion audit. Does not fetch assets or open game software."""
from pathlib import Path
import argparse, json, re
ROOT=Path(__file__).resolve().parents[2]

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--output',type=Path,required=True)
    ap.add_argument('--runtime',type=Path);ap.add_argument('--excluded',action='store_true');a=ap.parse_args()
    p=ROOT/'src/modes/saltwake/provenance.json';data=json.loads(p.read_text(encoding='utf-8'))
    errors=[];tracked=set();sources=set()
    for key in ('copyright_sensitive','distribution_review_required'):
        if data.get(key) is not True: errors.append('Missing flag '+key)
    allowed={'external-reference-only','project-authored-recreation','reusable-project-content'}
    for record in data['records']:
        if record['provenance'] not in allowed:errors.append('Unknown provenance '+record['id'])
        if not record.get('removal'):errors.append('Missing removal '+record['id'])
        sources.update(record.get('source_ids',[]))
        for rel in record.get('paths',[]):
            path=(ROOT/rel).resolve()
            if ROOT not in path.parents:errors.append('Escaping path '+rel)
            elif not path.is_file():errors.append('Missing '+rel)
            tracked.add(rel)
    for file in (ROOT/'src/modes/saltwake').rglob('*'):
        if file.is_file() and file.relative_to(ROOT).as_posix() not in tracked and file!=p:
            errors.append('Uninventoried mode file '+file.relative_to(ROOT).as_posix())
    refs=ROOT/'docs/isle-of-conquest/source-index.json'
    if refs.exists():
        known={r['id'] for r in json.loads(refs.read_text(encoding='utf-8'))['records']}
        errors += ['Missing source metadata '+s for s in sorted(sources-known)]
    else:errors.append('Missing retained offline source index')
    content=ROOT/'src/modes/saltwake/content'
    manifest=json.loads((content/'pack.json').read_text(encoding='utf-8'))
    visuals=[v for name in manifest['files']
             for v in json.loads((content/name).read_text(encoding='utf-8')).get('visuals',[])]
    declared=[i for group in data.get('asset_groups',[]) for i in group['visual_ids']]
    expected={v['id'] for v in visuals}
    if len(expected)!=len(visuals) or len(declared)!=len(set(declared)) or set(declared)!=expected:
        errors.append('Procedural visual inventory is incomplete or duplicated')
    runtime_check=None
    if a.runtime:
        runtime=a.runtime.resolve();pack=runtime/'assets/saltwake/pack.json'
        if a.excluded:
            found=[]
            for file in (runtime/'assets').rglob('*.json'):
                if 'saltwake:' in file.read_text(encoding='utf-8'):found.append(file.relative_to(runtime).as_posix())
            if pack.exists() or (runtime/'notices/isle-of-conquest-provenance.json').exists() or found:
                errors.append('Excluded runtime retains mode inputs: '+str(found))
        elif not pack.exists():errors.append('Included runtime is missing mode pack')
        runtime_check={'path':str(runtime),'excluded':a.excluded,'mode_pack_present':pack.exists()}
    out=a.output.resolve()
    if ROOT not in out.parents:raise SystemExit('Output must stay under repository')
    out.parent.mkdir(parents=True,exist_ok=True)
    receipt={'ok':not errors,'errors':errors,'tracked_paths':len(tracked),'procedural_visuals':len(expected),'source_ids':sorted(sources),'runtime':runtime_check}
    out.write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8');print(json.dumps(receipt))
    raise SystemExit(bool(errors))
if __name__=='__main__':main()
