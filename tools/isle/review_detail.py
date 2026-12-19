"""Compact native frame review; source images remain reference evidence only."""
from pathlib import Path
import argparse,hashlib,json,math
from PIL import Image,ImageDraw,ImageFont,ImageOps
from review_fidelity import bounds

ROOT=Path(__file__).resolve().parents[2]
def font(size):return ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf',size)
def save_json(path,data):path.write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
def contact(paths,out,title,columns=3,width=480):
    height=int(width*.625);row=height+32
    canvas=Image.new('RGB',(columns*width,46+math.ceil(len(paths)/columns)*row),'#101a22');d=ImageDraw.Draw(canvas)
    d.text((16,8),title,font=font(22),fill='white')
    for i,p in enumerate(paths):
        im=ImageOps.contain(Image.open(p).convert('RGB'),(width,height));x=i%columns*width;y=46+i//columns*row
        canvas.paste(im,(x+(width-im.width)//2,y));d.text((x+8,y+height+2),p.stem.replace('-',' '),font=font(16),fill='#e1e6dc')
    canvas.save(out,quality=91)

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--task',type=Path,required=True);ap.add_argument('--capture',type=Path,required=True)
    ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'));a=ap.parse_args()
    out=a.task/'final-evidence';out.mkdir(exist_ok=True);frames=sorted(a.capture.glob('*.bmp'));groups={}
    rooms=('commander-room','lower-left-room','lower-right-room','side-stairs','docks-hold','docks-aft','docks-furnished',
        'workshop-interior','refinery-control','crew-room','cockpit','prison-longhouse-interior','prison-upper-room','prison-drain-interior')
    for p in frames:
        group='interiors' if any(k in p.stem for k in rooms) else 'ships-equipment' if ('gunship' in p.stem or p.stem.startswith('equipment')) else 'landscape-exteriors'
        groups.setdefault(group,[]).append(p)
    for name,items in groups.items():
        for first in range(0,len(items),18):contact(items[first:first+18],out/f'{name}-{first//18+1}.jpg','Native detail review / '+name+' / '+str(first//18+1))
    selections=['03-north-up-battle-map','04-north-up-overview','05-southern-island','alliance-front','horde-front',
        'alliance-commander-room','horde-commander-room','alliance-lower-left-room','horde-lower-right-room',
        'docks-aft-cabin','docks-furnished-hold','refinery-layered-decks','refinery-control-hut',
        'alliance-gunship-exterior','horde-gunship-exterior','horde-gunship-crew-room','prison-upper-room','equipment-slinger']
    for name in selections:Image.open(a.capture/(name+'.bmp')).convert('RGB').save(out/(name+'.png'))
    preview=['alliance-lower-left-room','horde-lower-right-room','docks-aft-cabin','horde-gunship-crew-room']
    contact([a.capture/(name+'.bmp') for name in preview],out/'interior-detail-preview.jpg','Native source-positioned interiors',columns=2,width=720)
    contact([a.capture/(name+'.bmp') for name in ['04-north-up-overview','refinery-layered-decks','alliance-gunship-exterior','horde-gunship-exterior']],
        out/'map-detail-preview.jpg','Native map, layered Refinery and gunships',columns=2,width=720)
    canvas=Image.new('RGB',(1440,1506),'#101a22');d=ImageDraw.Draw(canvas)
    for i,(fid,name) in enumerate([(198001,'alliance-lower-left-room'),(199160,'horde-lower-right-room'),(202367,'horde-gunship-crew-room')]):
        y=i*502;d.text((16,y+8),f'Pinned client {fid}: untextured shape reference',font=font(20),fill='white')
        d.text((616,y+8),'Independent native procedural reconstruction',font=font(20),fill='white')
        source=ImageOps.contain(Image.open(a.archive/f'evidence/atlas/build-12.1.5.70783-scenery/{fid}.png').convert('RGB'),(600,440))
        native=ImageOps.contain(Image.open(a.capture/(name+'.bmp')).convert('RGB'),(840,440))
        canvas.paste(source,((600-source.width)//2,y+45));canvas.paste(native,(600+(840-native.width)//2,y+45))
    canvas.save(out/'furnishing-shape-comparison.jpg',quality=92)
    index=[{'name':p.stem,'source_bmp_sha256':hashlib.sha256(p.read_bytes()).hexdigest(),'dimensions':Image.open(p).size} for p in frames]
    save_json(out/'capture-index.json',{'source_build':'12.1.5.70783','frames':index,'original_capture_directory':str(a.capture),
        'qualification':'Actual native frames. Contacts and PNG selections are compact derivatives. Superseded/raw captures are retained in the task manual-delete holding folder after review.'})
    recipes={v['id']:v for p in (ROOT/'src/modes/saltwake/content').glob('visuals*.json') for v in json.loads(p.read_text(encoding='utf-8'))['visuals']}
    models={m['file_data_id']:m for m in json.loads((a.archive/'evidence/client/build-12.1.5.70783/models.json').read_text(encoding='utf-8'))['models']}
    rows=[]
    for label,fid,parts in [('Alliance gunship',307812,[('cutter',(0,0,0)),('alliance_ship_bow',(0,0,20))]),
        ('Horde gunship',307818,[('horde_gunship',(0,0,0)),('horde_ship_bow',(0,0,18)),('horde_ship_balloon',(-11.3,20,1.8)),('horde_ship_balloon',(11.3,20,1.8))])]:
        b=[bounds(recipes['saltwake:'+name]) for name,offset in parts]
        actual=[max(v[k][1]+parts[i][1][k] for i,v in enumerate(b))-min(v[k][0]+parts[i][1][k] for i,v in enumerate(b)) for k in range(3)]
        size=models[fid]['size_xyz_local'];expected=[size[1]*.22,size[2]*.22,size[0]*.22]
        rows.append({'title':label,'source_model':fid,'scaled_source_size_m':expected,'native_size_m':actual,
            'relative_size_error_percent':[100*(x/y-1) for x,y in zip(actual,expected)],
            'qualification':'Conservative independently authored primary hull/balloon envelopes, not source topology or collision equivalence; attached furnishings audited separately.'})
    save_json(out/'art-envelopes.json',{'source_build':'12.1.5.70783','assemblies':rows})
    print(json.dumps({'reviewed_native_frames':len(frames),'representative_pngs':len(selections),'groups':{k:len(v) for k,v in groups.items()},'output':str(out)}))

if __name__=='__main__':main()
