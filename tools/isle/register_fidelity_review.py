"""Register the bounded 2026-11-18 source-view review without claiming live tests."""
from pathlib import Path
from datetime import datetime,timezone
import json,hashlib
ROOT=Path('D:/Battleground Research/Isle of Conquest')
SPECS={
 'nb3EIHvUMqw':[(180,'Pale low ground vegetation, narrow dark conifers, rocky trail shoulders; native round broadleaf trees are a poor dominant-family replacement.'),
 (200,'The approach is a worn earth road bending between rough rock shoulders; scattered pale vegetation remains off the road.'),
 (240,'Rock outcrops and conifer trunks break the objective approach into distinct channels; a map icon alone does not define the travel corridor.'),
 (360,'Alliance gunship port rail supports a row of pale metal and gold cannon mounts, with open sight lines toward the ground.'),
 (480,'Alliance gunship has a gold/pale stacked aft superstructure, deck hatch, rigged side equipment and a blue boarding portal. It is not a sailboat with a gabled cabin.'),
 (500,'Blue ore faces and a rocky path are visibly distinct from the grassy forest; site identity must be joined to the owning map record.')],
 '-kt20PMGJ8U':[(160,'Historical southern keep view has pale masonry, inset timber/door trim and a lit portal; this is PTR footage, not current live collision evidence.'),
 (400,'Historical Alliance gunship deck is timber with pale/gold superstructure and a blue portal at its base.'),
 (420,'Alliance deck guns overlook a red/spiked enemy keep, supporting distinct ship and target-keep identities.'),
 (440,'The red crown of the opposing keep is visible from the Alliance ship rail; this perspective cannot establish north without a map join.'),
 (460,'Multiple port gun mounts line the same deck side. Preserve the side and spacing in the visual replacement; active seat count is separate.'),
 (480,'The ship side rail and raised aft deck remain open to the air; no large central sail crosses the deck.')],
 'V-M7gsp9A6E':[(60,'A timber interior has broad plank flooring, heavy posts and furnished alcoves; exact room identity remains qualified against model groups.'),
 (260,'Horde exterior gate view shows dark gray masonry/iron, red cloth and prominent pale thorn-like trim, rather than uniformly red brick.'),
 (300,'Horde courtyard paving, red hanging faction cloth, ramps and open gate framing are visible; keep courtyard and upper hall are separate spaces.'),
 (560,'Quarry has steep saturated blue mineral faces beside timber deck/mast elements and a narrow route at their base.')],
 'AEmsV_hjV7s':[(20,'Dated Retail starting area shows a crowded roster on gray cobbles inside a fortified compound; exact build is not in the recording metadata.'),
 (75,'Starting compound includes raised side paving, stair edges, a gate and clustered characters; the native roster should remain inside its team compound.'),
 (126,'The active approach has worn road, rock banks, low pale vegetation and dark conifers; foliage palette is cooler than the current bright green native scene.'),
 (190,'Combat takes place on a broad objective approach surrounded by rocky banks; exact route timing cannot be inferred from a single frame.'),
 (334,'The player is next to the blue Quarry face and stationary ship mast; these must remain distinct from the capture banner anchor.'),
 (405,'A rock-walled road corridor provides a separate ground-level landmark and shows conifer silhouettes above the banks.'),
 (1126,'Keep-gate breach warning and fortified approach provide a dated enemy-keep state; current health/scaling are not inferred from it.'),
 (1221,'Combat is inside the breached enemy compound with a large boss visible beyond the gate framing; this is observed traversal in this recording only.')]
}
sources={r['id']:r for r in json.loads((ROOT/'data/sources.json').read_text(encoding='utf-8'))['records']}
videos={json.loads(p.read_text(encoding='utf-8'))['id']:p for p in (ROOT/'evidence/video').glob('*.info.json')}
records=[]
for video,observations in SPECS.items():
    stem=videos[video].name.removesuffix('.info.json');metadata=json.loads(videos[video].read_text(encoding='utf-8'))
    for second,summary in observations:
        path=f'evidence/frames/{stem}/fidelity-20261118/t{second:09.3f}.jpg'
        assert (ROOT/path).is_file(),path
        records.append({'id':f'observation.fidelity20261118.{video}.{second}','kind':'observation',
            'title':f'Visual control {video} at {second}s','summary':summary,'source_ids':['src.video.'+video],
            'edition_tags':sources['src.video.'+video].get('edition_tags',['edition-unknown']),
            'published':metadata.get('upload_date'),'time_seconds':second,'frame_path':path,
            'source_seek_url':f'https://www.youtube.com/watch?v={video}&t={second}s',
            'build':'footage-build-unresolved','comparison_client_build':'12.1.5.70783',
            'confidence':'direct visual reading; interpretation/identity limitations in summary',
            'copyright_sensitive':True,'distribution_review_required':True})
(ROOT/'data/fidelity-view-observations.json').write_text(json.dumps({'schema_version':1,'records':records},indent=2)+'\n',encoding='utf-8')
print('registered',len(records),'new timestamped observations')
