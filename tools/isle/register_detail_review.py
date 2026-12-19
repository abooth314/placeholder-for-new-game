"""Register explicitly viewed historical room frames with source/build limits."""
from pathlib import Path
import argparse,hashlib,json

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    root=a.archive;video='V-M7gsp9A6E';folder=root/'evidence/frames/ptr-2009-second-look-V-M7gsp9A6E/detail-20261118b'
    source=next(r for r in json.loads((root/'data/sources.json').read_text(encoding='utf-8'))['records'] if r['id']=='src.video.'+video)
    notes={10:'The visible area label says Alliance Keep; pale masonry, blue hanging cloth and a broad cobbled courtyard establish the historical starting compound.',
        20:'The player approaches the Horde keep entrance with red hanging cloth, dark masonry and pale angular/tusk-like gate trim.',
        30:'Horde keep entry rises through broad stone steps into a dark framed opening; this recording is a traversed keep route, not gunship footage.',
        40:'An interior folded stair surrounds a central opening; stone walls, wooden stair flights, railing and wall lighting are visible.',
        50:'The route reaches the Horde commander hall: broad timber floor, tusk-framed map table, rear seat and commander. This resolves the earlier qualified timber-room identity.',
        70:'The same commander room shows rounded dark walls, broad wood boards and framed furniture around the encounter; source furniture positions are independently measured in the pinned client.',
        80:'The post-encounter view still shows the Horde commander hall, faction cloth and map-table tusks; the scoreboard does not establish current server rules.',
        100:'The player is outside on worn gray/brown ground with distant spiked silhouettes and narrow trees; it does not establish a gunship crew area.',
        120:'The visible Docks area label, ship hull, timber support and cobbled approach provide a historical docks ground view; cabin collision is not observed.'}
    records=[]
    for second,note in notes.items():
        path=folder/f't{second:05d}.000.jpg';assert path.is_file(),path
        records.append({'id':f'observation.detail20261118b.{video}.{second}','kind':'observation',
            'title':f'Keep and Docks route view at {second}s, original 3.2 PTR footage','summary':note,
            'source_ids':['src.video.'+video],'edition_tags':source['edition_tags'],'published':source.get('published'),
            'time_seconds':second,'frame_path':path.relative_to(root).as_posix(),'frame_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),
            'source_seek_url':f'https://www.youtube.com/watch?v={video}&t={second}s',
            'build':'2009 3.2 PTR; exact build unresolved','comparison_client_build':'12.1.5.70783',
            'confidence':'direct frame reading and route continuity; historical source, not current live collision or server policy',
            'copyright_sensitive':True,'distribution_review_required':True})
    (root/'data/detail-view-observations-20261118b.json').write_text(json.dumps({'schema_version':1,'records':records},indent=2)+'\n',encoding='utf-8')
    print(json.dumps({'observations':len(records),'video':video,'subject':'keep and Docks route, not gunship crew'}))

if __name__=='__main__':main()
