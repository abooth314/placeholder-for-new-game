"""Source-supported roof details over the accepted compact native rooms."""
from pathlib import Path
import argparse,copy,hashlib,json,math
ROOT=Path(__file__).resolve().parents[2];CONTENT=ROOT/'src/modes/coppermere/content'
def part(shape,center,size,color,finish='plain',**kw):
 return dict(primitive=shape,center=center,size=size,color=color,finish=finish,**kw)
def box(c,s,color,finish='boards',**kw):return part('box',c,s,color,finish,**kw)
def beam(a,b,r,color,finish='boards'):return part('beam',a,[r,.01,.01],color,finish,end=b,sides=6)
def tri(a,b,c,color,finish):return part('triangle',a,[.01,.01,.01],color,finish,end=b,tip=c)
def digest(x):return hashlib.sha256(json.dumps(x,sort_keys=True,separators=(',',':')).encode()).hexdigest()
def write(p,d):p.write_text(json.dumps(d,indent=2)+'\n')

def hall_details(red):
 roof=[.285,.335,.265] if red else [.12,.27,.51]
 wood=[.25,.21,.15] if red else [.36,.25,.14]
 stone=[.40,.43,.39] if red else [.55,.56,.49]
 out=[]
 for z,front in [(6.87,1),(-8.51,-1)]:
  out.append(box([0.,1.52,z+front*.20],[18.4,.14,.52],roof,'slate' if red else 'shingles'))
  for side in [-1,1]:
   curve=[(9.2,1.52),(10.85,1.52),(11.55,1.67),(12.10,1.93)]
   for (x0,y0),(x1,y1) in zip(curve,curve[1:]):
    slope=side*(y1-y0)/(x1-x0)
    out.append(box([side*(x0+x1)/2,(y0+y1)/2,z+front*.20],[x1-x0+.03,.14,.52],roof,
                   'slate' if red else 'shingles',rise_x=[slope,slope]))
    out.append(beam([side*x0,y0,z+front*.42],[side*x1,y1,z+front*.42],.10,wood))
   out.append(beam([side*9.72,.98,z-front*.16],[side*11.28,1.55,z+front*.23],.12,wood))
 # Raised moulding follows the existing entry pitch; no door or fanlight is
 # filled. This strengthens the transverse gable without changing its room.
 for side in [-1,1]:
  curve=[(.04,6.65),(.04+side*2.05,4.15),(.04+side*4.48,1.80)]
  for a,b in zip(curve,curve[1:]):out.append(beam([a[0],a[1],7.83],[b[0],b[1],7.83],.15,wood))
 out.append(box([.04,2.60,6.86],[6.50,.16,.18],wood))
 # Existing side windows keep their glass/opening positions. Projecting
 # sills and small hoods articulate the six source-supported window bays.
 for side in [-1,1]:
  for z in [-4.91,-.81,2.67]:
   out += [box([side*10.02,-1.63,z],[.50,.18,1.90],stone,'masonry'),
           box([side*10.04,.72,z],[.54,.14,1.90],wood)]
 return out

def mill_roof(v):
 before=len(v['parts'])
 remove={('box',(0,2.4,6.60)),('box',(0,2.65,6.73)),('roof',(0,3.65,6.5)),('roof',(0,5.95,-2.2))}
 v['parts']=[p for p in v['parts'] if (p['primitive'],tuple(p['center'])) not in remove]
 assert before-len(v['parts'])==4
 wood=[.32,.235,.145];wall=[.39,.37,.29];roof=[.285,.335,.265];dark=[.10,.14,.12]
 v['parts'].append(box([0,2.35,8.075],[4.9,.9,.10],wall))
 front,back,base,radius=8.05,5.55,2.8,2.45
 for i in range(12):
  a,b=i*math.pi/12,(i+1)*math.pi/12
  x0,y0=radius*math.cos(a),base+radius*math.sin(a)
  x1,y1=radius*math.cos(b),base+radius*math.sin(b)
  v['parts'] += [tri([x0,y0,front],[x1,y1,front],[x1,y1,back],roof,'shingles'),
                 tri([x0,y0,front],[x1,y1,back],[x0,y0,back],roof,'shingles'),
                 tri([0,base,front+.025],[x0,y0,front+.025],[x1,y1,front+.025],wall,'boards'),
                 beam([x0,y0,front+.10],[x1,y1,front+.10],.12,wood)]
 v['parts'] += [box([0,2.30,8.14],[2.9,.8,.055],dark,'plain'),
                part('ellipsoid',[0,3.05,8.15],[1.45,1.15,.055],dark,'plain',sides=12,latitude_bands=8),
                box([0,2.79,8.23],[3.15,.13,.12],wood)]
 for x in [-1.56,1.56]:v['parts'].append(box([x,2.6,8.22],[.13,1.55,.12],wood))
 # Open ridge vent retains its original four posts and base. Shaped hip
 # eaves replace the plain gable, with no new upper floor or enclosed room.
 v['parts'] += [part('cone',[0,5.95,-2.2],[2.15,.45,1.55],roof,'shingles',sides=4,square_profile=True),
                part('cone',[0,6.40,-2.2],[1.55,.60,.12],roof,'shingles',sides=4,square_profile=True)]

def mill_canopy(v):
 wood=[.32,.235,.145];roof=[.285,.335,.265];stone=[.43,.43,.37]
 for i in range(5):
  x=-11.2+(i+.5)*4.48
  v['parts'].append(box([x,3.98,9.10],[4.50,.22,1.78],roof,'shingles',rise_z=[-.10,-.10]))
  v['parts'].append(beam([x-2.24,3.90,9.99],[x+2.24,3.90,9.99],.13,wood))
 for x in [-10.85,10.85]:
  v['parts'] += [box([x,.95,9.70],[.32,6.10,.32],wood,solid=True,material='wood'),
                 box([x,-1.50,9.70],[.72,.38,.72],stone,'masonry'),
                 beam([x,2.80,9.70],[x,3.92,8.45],.14,wood)]

def main():
 p=argparse.ArgumentParser();p.add_argument('--baseline',type=Path,required=True);p.add_argument('--receipt',type=Path,required=True);a=p.parse_args()
 a.baseline.mkdir(parents=True,exist_ok=True);docs={};report=[]
 for name in ['camps','uppers','worksites']:
  src=CONTENT/(name+'.json');baseline=a.baseline/(name+'.json')
  if not baseline.exists():baseline.write_bytes(src.read_bytes())
  docs[name]=json.loads(baseline.read_text())
 for name,doc in docs.items():
  for v in doc['visuals']:
   old=copy.deepcopy(v);before=len(v['parts'])
   if v['id'] in ['coppermere:watch_hall','coppermere:company_den']:
    v['parts'] += hall_details(v['id'].endswith('company_den'))
   elif v['id']=='coppermere:mill_upper':mill_roof(v)
   elif v['id']=='coppermere:mill':mill_canopy(v)
   else:continue
   protected=lambda q:[x for x in q['parts'] if x.get('solid') or x.get('walkable') or x.get('collision_only')]
   old_protected=protected(old);new_protected=protected(v)
   assert all(x in new_protected for x in old_protected)
   assert v.get('surfaces',[])==old.get('surfaces',[]) and v.get('interiors',[])==old.get('interiors',[])
   assert len(v['parts'])<=640
   report.append(dict(id=v['id'],before_parts=before,after_parts=len(v['parts']),
       retained_structure_sha256=digest(old_protected),retained_surface_sha256=digest(old.get('surfaces',[])),
       retained_enclosure_sha256=digest(old.get('interiors',[])),new_solid_parts=len(new_protected)-len(old_protected)))
  write(CONTENT/(name+'.json'),doc)
 write(a.receipt,dict(build='2.5.6.69546',reference_ids=['legacy-wmo.107973','legacy-wmo.106787','legacy-wmo.106759'],
  scope='Source-supported eave/gable/window, rounded Mill dormer/open vent and projecting bay canopy details over unchanged compact native rooms.',
  retained='All existing solid parts, walk surfaces, enclosure volumes, hall lights, doors, foundations and floor routes. Two new Mill edge canopy posts are solid and require native route/structure validation.',
  qualifications='No source roof/upper-room traversal is claimed. Whole source building dimensions remain underfit; no height-only stretch or invented walkable upper room.',
  visuals=report,copyright_sensitive=True,distribution_review_required=True))
 print([(r['id'],r['before_parts'],r['after_parts'],r['new_solid_parts']) for r in report])
if __name__=='__main__':main()
