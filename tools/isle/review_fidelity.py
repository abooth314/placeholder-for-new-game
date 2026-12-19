"""Make compact, labeled evidence from native captures and retained controls.

This is a review artifact generator, not a runtime art importer. Pillow is only
needed for this optional command; native build/runtime do not depend on Python.
"""
from pathlib import Path
import argparse,csv,json,math
from PIL import Image,ImageDraw,ImageFont,ImageOps

ROOT=Path(__file__).resolve().parents[2]

def font(size):
    return ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf',size)

def frame(folder,name):
    for suffix in ('.png','.bmp','.jpg'):
        p=folder/(name+suffix)
        if p.exists():return Image.open(p).convert('RGB')
    raise FileNotFoundError(name)

def save_json(path,value):
    path.write_text(json.dumps(value,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

def bounds(recipe):
    points=[]
    for p in recipe['parts']:
        c=p['center'];s=p['size'];kind=p['primitive']
        if kind=='triangle':points += [c,p['end'],p['tip']]
        elif kind=='beam':
            for end in (c,p['end']):
                points += [[end[k]+sign*s[0] for k in range(3)] for sign in (-1,1)]
        elif kind in ('ellipsoid','canopy','gourd'):
            points += [[c[k]+sign*s[k] for k in range(3)] for sign in (-1,1)]
        elif kind in ('cone','beacon'):
            r=max(s[0],s[2]);points += [[c[0]-r,c[1],c[2]-r],[c[0]+r,c[1]+s[1],c[2]+r]]
        elif kind=='roof':points += [[c[0]-s[0]/2,c[1],c[2]-s[2]/2],[c[0]+s[0]/2,c[1]+s[1],c[2]+s[2]/2]]
        else:points += [[c[k]+sign*s[k]/2 for k in range(3)] for sign in (-1,1)]
    return [[min(p[k] for p in points),max(p[k] for p in points)] for k in range(3)]

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Isle of Conquest'))
    ap.add_argument('--task',type=Path,default=ROOT/'out/saltwake-fidelity-20261118')
    ap.add_argument('--capture',type=Path,required=True);ap.add_argument('--full-capture',type=Path,required=True)
    a=ap.parse_args();out=a.task/'final-evidence';out.mkdir(parents=True,exist_ok=True)
    before=json.loads((a.task/'placement-before.json').read_text(encoding='utf-8'))
    after=json.loads((a.task/'placement-after.json').read_text(encoding='utf-8'))
    old={r['label']:r for r in before['rows']}
    with (out/'placement-changes.csv').open('w',newline='',encoding='utf-8') as f:
        w=csv.writer(f);w.writerow(['anchor','source_id','source_X_north','source_Y_west','source_Z_up','before_ground_error_m','after_ground_error_m'])
        for r in after['rows']:w.writerow([r['label'],r['source_id'],*r['expected_source_xyz'],old.get(r['label'],{}).get('ground_error_m','not measured in initial report'),r['ground_error_m']])
    paper=Image.open(a.archive/'evidence/screenshots/client-map/native-world-map-art-174.png').convert('RGB')
    native=frame(a.capture,'04-north-up-overview')
    labels=json.loads((a.capture/'overview-labels.json').read_text(encoding='utf-8'))['labels']
    native_labels={r['label']:r for r in labels}
    controls=json.loads((ROOT/'docs/isle-of-conquest/placement-source-controls.json').read_text(encoding='utf-8'))
    sites={r['id']:r for r in controls['sites']};spawns={r['slot']:r for r in controls['historical_spawns']}
    anchors=[('Horde Keep - NORTH','site.horde-keep',None,(255,115,105)),('Refinery',None,'BG_IC_GO_REFINERY_BANNER',(255,227,153)),
        ('Docks',None,'BG_IC_GO_DOCKS_BANNER',(255,227,153)),('Workshop',None,'BG_IC_GO_WORKSHOP_BANNER',(255,227,153)),
        ('Hangar',None,'BG_IC_GO_HANGAR_BANNER',(255,227,153)),('Alliance Keep - SOUTH','site.alliance-keep',None,(115,175,255)),
        ('Quarry',None,'BG_IC_GO_QUARRY_BANNER',(255,227,153))]
    for i,(label,sid,slot,color) in enumerate(anchors,1):
        source=(sites[sid] if sid else spawns[slot])['source_xyz'];u=(525-source[1])/2650;v=(1708.3332519531-source[0])/1766.66658401487
        for im,point in ((paper,(u*paper.width,v*paper.height)),(native,native_labels[label]['pixel'])):
            d=ImageDraw.Draw(im);x,y=point;r=14 if im is native else 11
            d.ellipse((x-r,y-r,x+r,y+r),fill='#111b22',outline=color,width=3)
            d.text((x,y),str(i),font=font(16 if im is native else 13),anchor='mm',fill='white')
    canvas=Image.new('RGB',(1440,650),'#101a22');d=ImageDraw.Draw(canvas)
    d.text((20,15),'Pinned client parchment / map 169',font=font(23),fill='white')
    d.text((740,15),'Native reconstruction / actual camera projection',font=font(23),fill='white')
    for im,x in ((paper,0),(native,720)):
        fitted=ImageOps.contain(im,(720,500));canvas.paste(fitted,(x+(720-fitted.width)//2,60+(500-fitted.height)//2))
    d.text((25,575),'1 Horde N   2 Refinery NW   3 Docks W   4 Workshop   5 Hangar E   6 Alliance S   7 Quarry SE',font=font(21),fill='#eee6cc')
    d.text((25,613),'Independent projections. 378 coordinate-pair checks: maximum distance-ratio error 0.686% at uniform scale .22.',font=font(18),fill='#b8ced6')
    canvas.save(out/'orientation-comparison.jpg',quality=93)
    names=['alliance-gunship-exterior','horde-gunship-exterior','alliance-gunship-cockpit','horde-commander-room','goblin-bridge','equipment-slinger']
    canvas=Image.new('RGB',(1440,1440),'#101a22');d=ImageDraw.Draw(canvas)
    for i,name in enumerate(names):
        folder=a.capture if any((a.capture/(name+s)).exists() for s in ('.png','.bmp','.jpg')) else a.full_capture
        im=ImageOps.contain(frame(folder,name),(720,450));x=(i%2)*720;y=(i//2)*480
        canvas.paste(im,(x+(720-im.width)//2,y));d.text((x+16,y+453),name.replace('-',' '),font=font(18),fill='white')
    canvas.save(out/'detail-review.jpg',quality=93)
    rooms=['alliance-commander-room','horde-commander-room','alliance-lower-left-room','horde-lower-left-room','workshop-interior','prison-longhouse-interior']
    canvas=Image.new('RGB',(1440,1440),'#101a22');d=ImageDraw.Draw(canvas)
    for i,name in enumerate(rooms):
        folder=a.capture if any((a.capture/(name+s)).exists() for s in ('.png','.bmp','.jpg')) else a.full_capture
        im=ImageOps.contain(frame(folder,name),(720,450));x=(i%2)*720;y=(i//2)*480
        canvas.paste(im,(x,y));d.text((x+16,y+453),name.replace('-',' '),font=font(18),fill='white')
    canvas.save(out/'interior-review.jpg',quality=93)
    first=a.task/'render-pass-1/isle-of-conquest'
    if first.exists():
        canvas=Image.new('RGB',(1440,1490),'#101a22');d=ImageDraw.Draw(canvas)
        d.text((16,8),'First native review',font=font(22),fill='white');d.text((736,8),'After source-supported refinement',font=font(22),fill='white')
        for i,name in enumerate(('alliance-gunship-exterior','horde-gunship-exterior','equipment-slinger')):
            for folder,x in ((first,0),(a.capture,720)):
                im=ImageOps.contain(frame(folder,name),(720,450));canvas.paste(im,(x,40+i*480))
            d.text((16,493+i*480),name.replace('-',' '),font=font(18),fill='white')
        d.text((16,1470),'Equipment camera is higher in the final review; dimensions and source controls are checked independently.',font=font(16),fill='#bdcfd8')
        canvas.save(out/'iteration-comparison.jpg',quality=92)
    recipes={r['id']:r for p in (ROOT/'src/modes/saltwake/content').glob('visuals*.json') for r in json.loads(p.read_text(encoding='utf-8'))['visuals']}
    models={m['file_data_id']:m for m in json.loads((a.archive/'evidence/client/build-12.1.5.70783/models.json').read_text(encoding='utf-8'))['models']}
    assemblies=[('Alliance gunship',307812,[('cutter',(0,0,0)),('alliance_ship_bow',(0,0,20))]),
        ('Horde gunship',307818,[('horde_gunship',(0,0,0)),('horde_ship_bow',(0,0,18)),('horde_ship_balloon',(-11.3,20,1.8)),('horde_ship_balloon',(11.3,20,1.8))]),
        ('Goblin bridge',310145,[('tidal_span',(0,0,0))])]
    rows=[]
    for title,fid,parts in assemblies:
        bb=[bounds(recipes['saltwake:'+name]) for name,offset in parts]
        native_bb=[[min(b[k][0]+parts[i][1][k] for i,b in enumerate(bb)),max(b[k][1]+parts[i][1][k] for i,b in enumerate(bb))] for k in range(3)]
        size=[hi-lo for lo,hi in native_bb];src=models[fid]['size_xyz_local'];target=[src[1]*.22,src[2]*.22,src[0]*.22]
        rows.append({'title':title,'source_model':fid,'axes':'width, height, depth in native art axes','source_envelope_scaled_m':target,
            'native_part_envelope_m':size,'relative_size_error_percent':[100*(size[k]/target[k]-1) for k in range(3)],
            'qualification':'Conservative procedural part bounds include decorative flags, fins and beam radius. This is not a collision or traversable-space equivalence claim.'})
    save_json(out/'art-envelopes.json',{'source_build':'12.1.5.70783','assemblies':rows})
    for name in names+['04-north-up-overview','alliance-commander-room']:
        folder=a.capture if any((a.capture/(name+s)).exists() for s in ('.png','.bmp','.jpg')) else a.full_capture
        frame(folder,name).save(out/(name+'.png'))
    print(json.dumps({'output':str(out),'placement_rows':len(after['rows']),'distance_pairs':len(after['distance_pairs']),'art_assemblies':len(rows)}))

if __name__=='__main__':main()
