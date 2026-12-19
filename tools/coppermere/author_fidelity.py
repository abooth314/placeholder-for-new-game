"""Build editable procedural scenery and a numeric survey-placement receipt.

Only positions, headings, dimensions and instance scales are read from the
reference archive. No source mesh, image, material or animation is imported.
"""
from pathlib import Path
import argparse, collections, copy, csv, hashlib, json, math

ROOT=Path(__file__).resolve().parents[2]
CONTENT=ROOT/'src/modes/coppermere/content'
L=256.

def author(x,y):
    e,n=(1000-y)*.9144,(x-1000)*.9144
    k=.96136474609375-.048154296875*(e*e+n*n)/(L*L)
    e,n=e*k*1.00374755859375+e*n*n*.09676513671875/(L*L),n*k/1.00374755859375+n*e*e*.10731201171875/(L*L)
    r=math.hypot(e,n)
    if not r: return 0.,0.
    return L*math.asinh(e*math.sinh(r/L)/r),L*math.atanh(n*math.tanh(r/L)/r)

def point(e,n):
    u,v=-e/L,n/L
    return math.cosh(u)*math.cosh(v),math.sinh(u),0.,math.cosh(u)*math.sinh(v)

def heading(a,b):
    p,q=point(*a),point(*b);d=1+p[0]
    east=(p[1],1+p[1]*p[1]/d,0,p[1]*p[3]/d)
    north=(p[3],p[1]*p[3]/d,0,1+p[3]*p[3]/d)
    dot=lambda a,b:-a[0]*b[0]+sum(a[i]*b[i] for i in range(1,4))
    return math.atan2(dot(q,east),dot(q,north))

def part(primitive,center,size,color,finish='plain',**extra):
    return dict(primitive=primitive,center=center,size=size,color=color,finish=finish,**extra)

def beam(a,b,r,color,finish='boards'):
    return part('beam',a,[r,.01,.01],color,finish,end=b,sides=6)

WOOD=[.30,.225,.135];IRON=[.20,.22,.20];LEAF=[.31,.39,.13]

def recipes():
    old={v['id'].split(':')[1]:v for v in json.loads((CONTENT/'landmarks.json').read_text())['visuals']}
    out=[]
    # Existing editable branch/crown recipes, normalized to a 16 m reference
    # height. Three measured proportions reproduce the source family envelopes.
    for name,base,width in [('survey_oak_tall','slope_oak',18.),('survey_oak_broad','meadow_oak',25.),('survey_oak_small','meadow_oak',14.5)]:
        v=copy.deepcopy(old[base]);v['id']='coppermere:'+name
        parts=v['parts']
        hi=max(p['center'][1]+(p['size'][1] if p['primitive'] in ['cone','canopy','ellipsoid'] else p['size'][1]/2) for p in parts)
        lo=min(p['center'][1] for p in parts)
        max_x=max(abs(p['center'][0])+p['size'][0] for p in parts)
        max_z=max(abs(p['center'][2])+p['size'][2] for p in parts)
        factors=[width/(2*max_x),16./hi,width/(2*max_z)]
        for p in parts:
            for key in ['center','end','tip']:
                if key in p:p[key]=[round(a*b,5) for a,b in zip(p[key],factors)]
            if p['primitive']=='cone':
                p['size']=[round(p['size'][0]*.90,5),round(p['size'][1]*factors[1],5),round(p['size'][2]*.90,5)]
            elif p['primitive']=='beam':p['size'][0]=round(p['size'][0]*.90,5)
            else:p['size']=[round(a*b,5) for a,b in zip(p['size'],factors)]
        # Calibrate against this project's evaluated procedural mesh, including
        # the below-origin root cone and canopy irregularity. The source M2
        # measurement is a full used-vertex envelope, not just the crown top.
        evaluated={
            'survey_oak_tall':([-8.5246124268,-1.0666699409,-8.5683689117],[15.0745258331,17.0666694641,17.0622062683],[15.79,16.,19.92]),
            'survey_oak_broad':([-12.5470199585,-1.1316900253,-12.4042644501],[25.2726535797,17.1316909790,22.7356262207],[25.17,16.,25.84]),
            'survey_oak_small':([-7.0378770828,-1.1316900253,-7.3170008659],[14.1208534241,17.1316909790,13.4069118500],[14.20,16.,14.52])}
        low,span,wanted=evaluated[name];gain=[a/b for a,b in zip(wanted,span)]
        for p in parts:
            for key in ['center','end','tip']:
                if key in p:
                    p[key]=[round(p[key][0]*gain[0],6),round((p[key][1]-low[1])*gain[1],6),round(p[key][2]*gain[2],6)]
            if p['primitive']=='cone':
                p['size'][1]=round(p['size'][1]*gain[1],6)
            elif p['primitive'] not in ['beam']:
                p['size']=[round(a*b,6) for a,b in zip(p['size'],gain)]
        parts[0]['solid']=True
        out.append(v)
    shrub=[]
    for i,(x,z) in enumerate([(-.45,-.30),(.35,-.26),(-.15,.34),(.48,.29),(0,0)]):
        shrub.append(beam([0,-.03,0],[x,.49+(i%2)*.15,z],.027,WOOD,'bark'))
        shrub.append(part('canopy',[x,.56+(i%2)*.15,z],[.47,.34,.41],
                          [.27+.017*i,.35+.014*i,.11+.008*i],'foliage',sides=7))
    for p in shrub:
        p['center'][1]*=2./1.05
        if 'end' in p:p['end'][1]*=2./1.05
        if p['primitive']=='canopy':p['size'][1]*=2./1.05
    out.append(dict(id='coppermere:highland_shrub',parts=shrub))
    fern=[]
    for arm in range(9):
        a=arm*2*math.pi/9;x,z=math.sin(a),math.cos(a)
        end=[x*.82,.30+(arm%3)*.14,z*.82]
        fern.append(beam([0,0,0],end,.012,[.29,.37,.10],'bark'))
        for k in range(1,5):
            t=k/5.;c=[x*.82*t,end[1]*(1-(1-t)**2),z*.82*t];w=.24*(1-t*.65)
            for side in [-1,1]:
                tip=[c[0]+side*z*w-x*.08,c[1]+.04,c[2]-side*x*w-z*.08]
                fern.append(part('leaf',c,[.085,.04,.03],[.32+.025*(k%2),.40,.13],
                                 'foliage',end=tip,sides=4))
    for p in fern:
        p['center']=[x*f for x,f in zip(p['center'],[1.5,2./.65,1.5])]
        if 'end' in p:p['end']=[x*f for x,f in zip(p['end'],[1.5,2./.65,1.5])]
    out.append(dict(id='coppermere:highland_fern',parts=fern))
    weed=[]
    for i in range(8):
        a=i*2.399;r=.11+(.07*(i%3));x,z=math.sin(a)*r,math.cos(a)*r
        weed.append(part('leaf',[x,-.05,z],[.10,.13,.025],[.22,.31,.16],'foliage',
                         end=[x+math.sin(a+.6)*.31,.57+.11*(i%4),z+math.cos(a+.6)*.31]))
    for p in weed:
        p['center'][1]*=2./.95
        p['end'][1]*=2./.95
    out.append(dict(id='coppermere:waterweed',parts=weed))
    tools=[part('box',[0,.14,0],[.90,.28,.55],WOOD,'boards'),
           part('box',[0,.32,0],[.95,.08,.60],[.23,.17,.11],'boards')]
    for x in [-.39,.39]:tools.append(part('box',[x,.20,0],[.045,.30,.59],IRON,'mineral'))
    tools += [beam([-.24,.36,-.10],[.26,.39,.12],.035,WOOD),
              part('box',[.27,.40,.12],[.17,.14,.12],IRON,'mineral'),
              beam([-.29,.36,.13],[.15,.38,-.13],.024,WOOD),
              beam([.08,.39,-.12],[.22,.39,-.12],.025,IRON,'mineral')]
    out.append(dict(id='coppermere:tool_cache',parts=tools,material='furniture'))
    plow=[beam([0,.32,-1.65],[0,.34,1.65],.10,WOOD),
          part('box',[0,.16,-.12],[1.20,.15,.50],IRON,'mineral'),
          beam([-.47,.23,.04],[-.67,1.18,-1.41],.07,WOOD),
          beam([.47,.23,.04],[.67,1.18,-1.41],.07,WOOD)]
    for x in [-.44,.44]:
        plow += [beam([x,.2,.3],[x,.1,.75],.055,IRON,'mineral'),
                 part('triangle',[x-.17,.08,.72],[.01,.01,.01],IRON,'mineral',
                      end=[x+.17,.08,.72],tip=[x,.05,1.14])]
    out.append(dict(id='coppermere:field_plow',parts=plow,material='wood'))
    return out

def write_json(path,value):path.write_text(json.dumps(value,indent=2)+'\n',encoding='utf-8')

def main():
    p=argparse.ArgumentParser();p.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Arathi Basin'));p.add_argument('--receipt',type=Path,required=True)
    args=p.parse_args();source=args.archive/'documents/tbc-anniversary-69546/object-placements.csv'
    bdoc=args.archive/'documents/fidelity-20261118/additional-fixture-bounds.json'
    fixtures={r['file_data_id']:r for r in json.loads(bdoc.read_text())['fixtures']}
    dims={key:r['size_xyz_local'] for key,r in fixtures.items()}
    trees={203688:'survey_oak_broad',203689:'survey_oak_tall',203690:'survey_oak_tall',203691:'survey_oak_small',203692:'survey_oak_broad'}
    shrubs=[203643,203646,203652,203296,203297,203302,203595,203596,203597]
    short=[203645,203647,203650]
    weeds=[2198499,2198548,189772]
    props={190619:('field_plow',1.45),197617:('tool_cache',.95),197621:('tool_cache',1.),
           197641:('bucket',1.),197643:('bucket',1.1),198372:('barrel',1.),
           189820:('bucket',.45),199122:('bucket',.42),198177:('field_shed',.36),
           199713:('barrel',.65),199714:('barrel',.63),199715:('fallen_log',.45),
           199717:('crate',1.),199718:('crate',.76),199719:('fallen_log',.8),
           199720:('fallen_log',1.2),199721:('fallen_log',1.1)}
    lines=['// Survey origins and measured dimensions; procedural recipes only.',
           '// Build 2.5.6.69546. Source placement / asset IDs follow each record.',
           'constexpr SurveyScenery survey_scenery[]{']
    receipt=[]
    for r in csv.DictReader(source.open(newline='')):
        fid=int(r['file_data_id']);scale=float(r['scale']);kind='';ground_offset=0.
        if fid in trees:
            visual=trees[fid];scale*=dims[fid][2]*.9144/16.;kind='Tree'
            ground_offset=fixtures[fid]['bounds_local'][2][0]*.9144*float(r['scale'])
        elif fid in shrubs:
            visual='highland_shrub';scale*=dims[fid][2]*.9144/2.;kind='Plant'
        elif fid in short:
            visual='field_grass';scale*=dims[fid][2]*.9144/1.2;kind='Plant'
        elif fid==201930:
            visual='highland_fern';scale*=dims[fid][2]*.9144/2.;kind='Plant'
        elif fid in weeds:
            visual='waterweed';scale*=dims[fid][2]*.9144/2.;kind='Weed'
        elif fid in props:
            visual,factor=props[fid];scale*=factor
            kind='Float' if 199713<=fid<=199721 else 'Prop'
        else:continue
        x,y,z=map(float,(r['x_north'],r['y_west'],r['z_up']))
        e,n=author(x,y);a=math.radians(float(r['rotation_adt_y_deg']))
        yaw=heading((e,n),author(x-math.sin(a),y+math.cos(a)))
        height=2.18+(z+64.5)*.9144
        # Runtime placement scales are bounded independently of recipe size.
        # Native World placement contract is 0 < scale <= 4. Normalized base
        # recipe heights preserve the measured families within that range.
        native_scale=min(4.,max(.10,scale))
        lines.append(f'    {{"{visual}", {{{e:.5f}, {n:.5f}, {height:.5f}}}, {yaw:.7f}, {native_scale:.6f}, {ground_offset:.6f}, SceneryKind::{kind}}}, // {r["placement_id"]} / {fid}')
        receipt.append(dict(placement_id=int(r['placement_id']),file_data_id=fid,kind=kind,
            visual='coppermere:'+visual,source_scale=float(r['scale']),source_dimensions=dims.get(fid),
            fitted_origin=[e,n,height],native_yaw=yaw,native_scale=native_scale,
            native_ground_offset_m=ground_offset,
            dimension_scale_limited=native_scale!=scale))
    lines.append('};')
    (ROOT/'src/modes/coppermere/fidelity_placements.inc').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    write_json(CONTENT/'fidelity.json',{'schema':1,'visuals':recipes()})
    args.receipt.parent.mkdir(parents=True,exist_ok=True)
    write_json(args.receipt,dict(build='2.5.6.69546',conversion='source Z up, metres=source_units*0.9144; existing L=256 nonlinear horizontal fit',
       source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),bounds_sha256=hashlib.sha256(bdoc.read_bytes()).hexdigest(),
       counts=dict(collections.Counter(r['kind'] for r in receipt)),placements=receipt,
       qualification='Source static-pose mesh envelopes, not live collision or texture-alpha silhouettes. Native terrain seating and route/interaction admission may omit instances.'))
    print(dict(collections.Counter(r['kind'] for r in receipt)))

if __name__=='__main__':main()


# Keep generated numeric authoring controls in the actual runtime pack path.
if __name__ == '__main__':
    import pathlib as _landscape_paths
    import subprocess as _landscape_process
    import sys as _landscape_python
    _landscape_script = next(parent / 'tools' / 'pack-landscape.py'
        for parent in _landscape_paths.Path(__file__).resolve().parents
        if (parent / 'tools' / 'pack-landscape.py').is_file())
    _landscape_process.run([_landscape_python.executable, str(_landscape_script), '--migrate'],
                           cwd=_landscape_script.parent.parent, check=True)
