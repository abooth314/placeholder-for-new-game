"""Register the authorized derived review without changing raw reference files.

Refreshes media/source bindings, the portable catalog and full hash verification.
The native reconstruction is explicitly separate from original-game evidence.
"""
from pathlib import Path
from datetime import datetime,timezone
import argparse,json,shutil,subprocess,sys

ROOT=Path(__file__).resolve().parents[2]

def save(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(value,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'))
    ap.add_argument('--task',type=Path,default=ROOT/'out/saltwake-fidelity-20261118');a=ap.parse_args()
    archive=a.archive.resolve();task=a.task.resolve();native='src.native-saltwake-fidelity-20261118'
    receipt=json.loads((task/'verification.json').read_text(encoding='utf-8'))
    if not receipt['focused_validation_passed']:raise ValueError('Native review has no passing focused receipt')
    folder=archive/'evidence/native-reconstruction/fidelity-20261118';folder.mkdir(parents=True,exist_ok=True)
    for path in (task/'final-evidence').iterdir():
        if path.is_file():shutil.copy2(path,folder/path.name)
    for name in ('verification.json','placement-after.json','layout-distances.json','final-tests.log','provenance-after.json','runtime-manifest.json'):
        shutil.copy2(task/name,folder/name)
    (folder/'regression').mkdir(exist_ok=True)
    shutil.copy2(task/'regression/junit.xml',folder/'regression/junit.xml')
    sources=json.loads((archive/'data/sources.json').read_text(encoding='utf-8'))
    sources['records']=[r for r in sources['records'] if r['id']!=native]
    sources['records'].append({'id':native,'kind':'source','title':'Native Saltwake reconstruction fidelity review, 2026-11-18',
        'author':'Asterhallow Games project; authored procedural reconstruction reviewed with Codex',
        'snapshot':'evidence/native-reconstruction/fidelity-20261118/verification.json',
        'edition_tags':['native-reconstruction'],'evidence_type':'native project render and validation receipts; not World of Warcraft execution or source-game traversal proof',
        'rights':'Project-owned procedural work with reference resemblance tracked in its removal inventory; no public source-code license assigned',
        'source_workspace':str(ROOT),'comparison_client_build':'12.1.5.70783'})
    save(archive/'data/sources.json',sources)
    save(archive/'data/native-fidelity-review.json',{'schema_version':1,'records':[{
        'id':'native-review.saltwake.20261118','kind':'reconstruction-review','title':'Saltwake arrangement, interiors and proportional-distance review',
        'source_ids':[native,'src.client-retail-70783','src.trinitycore-battlegroundic-h'],
        'edition_tags':['native-reconstruction'],'comparison_client_build':'12.1.5.70783',
        'summary':'Horde north / Alliance south is correct. Corrected banner and graveyard offsets, source-fitted goblin bridge, distinct gunships and equipment, conifer and industrial scenery. 28 anchors and 378 distance pairs; maximum ratio error below 0.69 percent at uniform .22 scale. Source/live-server and native evidence remain distinct.',
        'receipt_path':'evidence/native-reconstruction/fidelity-20261118/verification.json',
        'comparison_path':'evidence/native-reconstruction/fidelity-20261118/orientation-comparison.jpg',
        'detail_path':'evidence/native-reconstruction/fidelity-20261118/detail-review.jpg',
        'confidence':'Measured pinned source controls and actual native frames; procedural materials, small opening adaptations and background cropping remain qualified.'}]})
    subprocess.run([sys.executable,str(archive/'tools/register_evidence.py')],cwd=archive,check=True)
    media_path=archive/'data/media.json';media=json.loads(media_path.read_text(encoding='utf-8'))
    videos={1:'nb3EIHvUMqw',2:'-kt20PMGJ8U',3:'V-M7gsp9A6E',4:'AEmsV_hjV7s'}
    for row in media['records']:
        rel=row['path']
        if rel.startswith('evidence/atlas/fidelity-20261118/source-review-'):
            index=int(Path(rel).stem.rsplit('-',1)[1]);row['source_ids']=['src.video.'+videos[index]]
            row['evidence_type']='contact sheet of timestamped sought footage frames; exact source build remains qualified'
        elif rel.startswith('evidence/native-reconstruction/fidelity-20261118/'):
            row['source_ids']=[native];row['evidence_type']='native reconstruction review artifact, not an original-game screenshot'
            if Path(rel).name in ('orientation-comparison.jpg','placement-changes.csv','art-envelopes.json','placement-after.json','layout-distances.json'):
                row['source_ids'] += ['src.client-retail-70783']
            row['rights']='Native project evidence; any included client reference image retains Blizzard ownership and reference-only status.'
    save(media_path,media)
    for command in (archive/'tools/build_catalog.py',archive/'tools/make_manifest.py'):
        subprocess.run([sys.executable,str(command)],cwd=archive,check=True)
    subprocess.run([sys.executable,str(archive/'search.py'),'--verify'],cwd=archive,check=True)
    print(json.dumps({'archive':str(archive),'native_evidence':str(folder),'completed_utc':datetime.now(timezone.utc).isoformat()}))

if __name__=='__main__':main()
