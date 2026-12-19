"""Archive the verified native detail review and refresh the optional index."""
from pathlib import Path
from datetime import datetime,timezone
import argparse,json,shutil,subprocess,sys

ROOT=Path(__file__).resolve().parents[2]
def save(path,value):path.write_text(json.dumps(value,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--task',type=Path,required=True)
    ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    task=a.task.resolve();archive=a.archive.resolve();receipt=json.loads((task/'verification.json').read_text(encoding='utf-8'))
    if not receipt['focused_validation_passed']:raise ValueError('Missing passing native detail receipt')
    native='src.native-saltwake-detail-20261118b';relative='evidence/native-reconstruction/detail-20261118b';folder=archive/relative
    folder.mkdir(parents=True,exist_ok=True)
    for path in (task/'final-evidence').iterdir():
        if path.is_file():shutil.copy2(path,folder/path.name)
    for name in ('verification.json','placement-after.json','detail-after.json','layout-distances.json','detail-tests.log',
                 'provenance-after.json','runtime-manifest.json','capture-receipt.json','source-manifest.json','cleanup.json'):
        shutil.copy2(task/name,folder/name)
    (folder/'regression').mkdir(exist_ok=True);shutil.copy2(task/'regression/junit.xml',folder/'regression/junit.xml')
    sources=json.loads((archive/'data/sources.json').read_text(encoding='utf-8'))
    sources['records']=[r for r in sources['records'] if r['id']!=native]
    sources['records'].append({'id':native,'kind':'source','title':'Native Saltwake map and interior detail review, 2026-11-18b',
        'author':'Asterhallow Games project; procedural reconstruction reviewed with Codex','snapshot':relative+'/verification.json',
        'edition_tags':['native-reconstruction'],'comparison_client_build':'12.1.5.70783',
        'evidence_type':'native project captures and measured controls; no source-game execution, live collision or physical device proof',
        'rights':'Project-owned procedural reconstruction; reference resemblance and any included client comparison image retain their existing ownership and reference-only restrictions.'})
    save(archive/'data/sources.json',sources)
    save(archive/'data/native-detail-review-20261118b.json',{'schema_version':1,'records':[{
        'id':'native-review.saltwake.20261118b','kind':'reconstruction-review','title':'Saltwake extended background, source-positioned furnishings and measured ship rooms',
        'source_ids':[native,'src.client-retail-70783','src.wmo-format','src.m2-format','src.video.V-M7gsp9A6E'],
        'edition_tags':['native-reconstruction'],'comparison_client_build':'12.1.5.70783',
        'summary':'39 independent furnishing recipes; 339 static and 28 moving fittings placed from 375 selected controls, with eight unsupported floor placements and 23 tilted source candidates retained as omissions. Lower Horde gunship crew floor, aft Docks cabin, layered Refinery with open well, extended background and fixed focused atlas. All 28 anchors and 378 distance pairs remain within 0.686 percent; seven focused tests and 85 native views reviewed.',
        'receipt_path':relative+'/verification.json','detail_path':relative+'/interior-detail-preview.jpg',
        'confidence':'pinned authored controls, qualified historical footage and actual native evidence; procedural shape/material and full-size-body access adaptations remain explicit'}]})
    subprocess.run([sys.executable,str(archive/'tools/register_evidence.py')],cwd=archive,check=True)
    media_path=archive/'data/media.json';media=json.loads(media_path.read_text(encoding='utf-8'))
    original_pins=json.loads((task/'archive-originals-before.json').read_text(encoding='utf-8'));by_path={r['path']:r for r in media['records']}
    changed=[r['path'] for r in original_pins if r['path'] not in by_path or any(r[k]!=by_path[r['path']][k] for k in ('bytes','sha256'))]
    save(task/'archive-originals-check.json',{'ok':not changed,'checked_files':len(original_pins),
        'checked_bytes':sum(r['bytes'] for r in original_pins),'changed_or_missing':changed,
        'method':'Previous retained manifest pins against newly computed evidence SHA-256; original client, video, source, audio and texture directories remain unchanged.'})
    if changed:raise ValueError('Original reference files changed: '+str(changed[:5]))
    videos={1:'nb3EIHvUMqw',2:'-kt20PMGJ8U',3:'V-M7gsp9A6E',4:'AEmsV_hjV7s'}
    for row in media['records']:
        rel=row['path']
        if rel.startswith('evidence/atlas/fidelity-20261118/source-review-'):
            row['source_ids']=['src.video.'+videos[int(Path(rel).stem.rsplit('-',1)[1])]]
        elif rel.startswith('evidence/native-reconstruction/fidelity-20261118/'):
            row['source_ids']=['src.native-saltwake-fidelity-20261118'];row['evidence_type']='native reconstruction evidence, not source-game execution'
            if Path(rel).name in ('orientation-comparison.jpg','placement-changes.csv','art-envelopes.json','placement-after.json','layout-distances.json'):row['source_ids']+=['src.client-retail-70783']
        elif rel.startswith(relative+'/'):
            row['source_ids']=[native];row['evidence_type']='native detail review artifact; no source-game execution'
            if Path(rel).name=='furnishing-shape-comparison.jpg':row['source_ids']+=['src.client-retail-70783']
            row['rights']='Native procedural project evidence; included client reference images, if any, remain Blizzard-owned and reference-only.'
        elif rel.startswith('evidence/atlas/detail-20261118b/'):
            row['source_ids']=['src.video.V-M7gsp9A6E']
            row['evidence_type']='contact sheet of historical keep and Docks route frames; initial gunship-target basename does not identify its actual subject'
    save(media_path,media)
    for script in ('build_catalog.py','make_manifest.py'):
        subprocess.run([sys.executable,str(archive/'tools'/script)],cwd=archive,check=True)
    checked=subprocess.run([sys.executable,str(archive/'search.py'),'--verify'],cwd=archive,check=True,
        capture_output=True,text=True,encoding='utf-8')
    verified=json.loads(checked.stdout);verified['verified_utc']=datetime.now(timezone.utc).isoformat()
    save(archive/'data/verification.json',verified);save(task/'archive-verification.json',verified)
    print(json.dumps(verified,indent=2),flush=True)
    print(json.dumps({'archive':str(archive),'native_evidence':str(folder),'original_inputs_unchanged':len(original_pins),
        'completed_utc':datetime.now(timezone.utc).isoformat()}))

if __name__=='__main__':main()
