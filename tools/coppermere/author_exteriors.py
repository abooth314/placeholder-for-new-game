"""Measured exterior envelopes, retaining the established native room supports."""
from pathlib import Path
import argparse,copy,json,math
ROOT=Path(__file__).resolve().parents[2];CONTENT=ROOT/'src/modes/coppermere/content'
def part(primitive,center,size,color,finish='plain',**extra):
 return dict(primitive=primitive,center=center,size=size,color=color,finish=finish,**extra)
def beam(a,b,r,color):return part('beam',a,[r,.01,.01],color,'boards',end=b,sides=6)
def box(c,s,color,finish='boards',**extra):return part('box',c,s,color,finish,**extra)
def write(p,d):p.write_text(json.dumps(d,indent=2)+'\n')
def tower(red):
 wood=[.25,.21,.15] if red else [.36,.25,.14]
 wall=[.355,.38,.34] if red else [.68,.66,.57]
 roof=[.32,.36,.29] if red else [.12,.27,.51]
 iron=[.17,.18,.14];height=3.8
 # Deliberately retain the compact house scale. The original full-height
 # needle failed source/native silhouette review. A short taper connects
 # continuously to the 5.7 m existing tower foot; broad clock-room eaves sit
 # above it. Visual taper is procedural; the closed inner core is solid.
 shaft=[part('cone',[0,0,0],[2.85,height,2.30],wall,'mineral',sides=4,square_profile=True),
        box([0,height/2,0],[4.45,height,4.45],wall,'mineral',solid=True,material='stone'),
        box([0,.03,0],[5.84,.22,5.84],wood),box([0,height-.03,0],[4.72,.22,4.72],wood)]
 for x in [-1,1]:
  for z in [-1,1]:
   shaft.append(beam([x*2.86,0,z*2.86],[x*2.31,height,z*2.31],.12,wood))
 for side in [-1,1]:
  shaft += [beam([side*2.86,.10,-2.65],[side*2.32,height-.10,2.10],.10,wood),
            beam([-2.65,.10,side*2.86],[2.10,height-.10,side*2.32],.10,wood)]
 cap=[box([0,1.8,0],[7.4,4.,7.2],wall,'mineral',solid=True,material='stone'),
      box([0,-.15,0],[7.9,.30,7.7],wood),box([0,3.86,0],[8.2,.30,8.0],wood)]
 for x in [-3.75,3.75]:
  for z in [-3.65,3.65]:cap.append(box([x,1.8,z],[.22,4.0,.22],wood))
 # One front clock face; editable rings, twelve ticks and two fixed hands.
 cap += [part('ellipsoid',[0,1.8,3.67],[1.45,1.45,.10],iron,'mineral',sides=16,latitude_bands=12),
         part('ellipsoid',[0,1.8,3.79],[1.29,1.29,.07],[.82,.80,.58],'mineral',sides=16,latitude_bands=12)]
 for i in range(12):
  a=2*math.pi*i/12
  cap.append(beam([math.sin(a)*1.02,1.8+math.cos(a)*1.02,3.89],[math.sin(a)*1.19,1.8+math.cos(a)*1.19,3.89],.03,iron))
 cap += [beam([0,1.8,3.92],[.64,1.9,3.92],.045,iron),beam([0,1.8,3.94],[-.12,2.66,3.94],.04,iron)]
 heights=[4.04,4.55,5.35,6.36,7.44,8.90,9.18]
 radii=[4.9,4.30,3.54,2.64,1.70,.42,.13]
 for i,(r0,r1) in enumerate(zip(radii,radii[1:])):
  cap.append(part('cone',[0,heights[i],0],[r0,heights[i+1]-heights[i],r1],roof,
                  'slate' if red else 'shingles',sides=4,square_profile=True))
 cap.append(part('cone',[0,9.16,0],[.15,.26,.025],iron,'mineral',sides=6))
 return shaft,cap
def uppers():
 out=[]
 for red,name in [(False,'watch'),(True,'company')]:
  shaft,cap=tower(red)
  out += [dict(id=f'coppermere:{name}_tower_shaft',parts=shaft,material='stone'),
          dict(id=f'coppermere:{name}_tower_cap',parts=cap,material='stone')]
 wood=[.32,.235,.145];wall=[.39,.37,.29];roof=[.285,.335,.265]
 # The source has a broad bent roof, front dormer and an open ridge turret.
 # Retain the compact saw-room scale and its original roof collision below
 # these editable visual panels; do not add a tall rectangular upper room.
 mill=[]
 profile=[(-6.4,0.),(-5.8,.15),(-3.8,2.9),(0.,4.2),(3.8,2.9),(5.8,.15),(6.4,0.)]
 for (x0,y0),(x1,y1) in zip(profile,profile[1:]):
  slope=(y1-y0)/(x1-x0)
  mill.append(box([(x0+x1)/2,(y0+y1)/2,0.],[x1-x0+.04,.20,12.9],roof,'shingles',rise_x=[slope,slope]))
  for z in [-6.5,6.5]:
   mill.append(beam([x0,y0,z],[x1,y1,z],.10,wood))
   mill.append(part('triangle',[x0,y0,z],[.01,.01,.01],wall,'boards',end=[x1,y1,z],tip=[0.,0.,z]))
 mill += [box([0,2.4,6.60],[4.2,2.5,.20],wood),
          box([0,2.65,6.73],[2.65,1.50,.05],[.10,.14,.12],'plain'),
          part('roof',[0,3.65,6.5],[5.15,1.8,2.7],roof,'shingles'),
          box([0,4.32,-2.2],[3.8,.22,4.0],wood)]
 for x in [-1.28,1.28]:
  for z in [-3.56,-.84]:mill.append(box([x,5.15,z],[.24,1.6,.24],wood))
 mill.append(part('roof',[0,5.95,-2.2],[4.1,1.05,4.3],roof,'shingles'))
 out.append(dict(id='coppermere:mill_upper',parts=mill,material='wood'))
 stack=[part('cone',[0,0,0],[1.22,14.7,1.03],[.39,.20,.13],'mineral',sides=12,solid=True,material='stone'),
        part('cone',[0,14.65,0],[1.34,.40,1.34],[.46,.27,.16],'mineral',sides=12),
        part('cone',[0,15.03,0],[1.34,.26,1.23],[.27,.29,.26],'masonry',sides=12)]
 out.append(dict(id='coppermere:forge_stack_upper',parts=stack,material='stone'))
 return out
def stretch_stable(v):
 def Y(y):return y if y<=3.8 else 3.8+(y-3.8)*1.90
 for p in v['parts']:
  shape=p['primitive'];oldy=p['center'][1]
  if shape=='beam':
   for key in ['center','end']:
    if p[key][1]>3.8:p[key][0]*=1.27;p[key][2]*=1.27
    p[key][1]=Y(p[key][1])
  elif shape=='box':
   low,high=oldy-p['size'][1]/2,oldy+p['size'][1]/2
   p['center'][1]=(Y(low)+Y(high))/2;p['size'][1]=Y(high)-Y(low)
   if low>=3.8:
    p['center'][0]*=1.27;p['center'][2]*=1.27;p['size'][0]*=1.27;p['size'][2]*=1.27
    for key in ['rise_x','rise_z']:
     if key in p:p[key]=[s*1.90/1.27 for s in p[key]]
  elif oldy>=3.8:
   p['center'][0]*=1.27;p['center'][2]*=1.27;p['center'][1]=Y(oldy)
   p['size'][0]*=1.27;p['size'][2]*=1.27
   if shape in ['cone','roof']:p['size'][1]*=1.90
def main():
 p=argparse.ArgumentParser();p.add_argument('--baseline',type=Path,required=True);p.add_argument('--receipt',type=Path,required=True);a=p.parse_args();a.baseline.mkdir(parents=True,exist_ok=True)
 docs={}
 for name in ['camps','landmarks','worksites']:
  b=a.baseline/(name+'.json')
  if not b.exists():b.write_bytes((CONTENT/(name+'.json')).read_bytes())
  docs[name]=json.loads(b.read_text())
 removed={}
 for v in docs['camps']['visuals']:
  keep=[];count=0
  for p in v['parts']:
   x,y,z=p['center']
   if y>7.9 and abs(x+6.59)<4.05 and abs(z-2.72)<4.05:count+=1
   else:keep.append(p)
  # The previous closed tower core extended into the new taper. Shorten only
  # its upper closed mass, keeping its original lower bound and room solids.
  for p in keep:
   if p['primitive']=='box' and p.get('solid') and abs(p['center'][0]+6.59)<.1 and abs(p['center'][2]-2.77)<.1 and p['size'][1]>8:
    low=p['center'][1]-p['size'][1]/2;p['center'][1]=(low+7.9)/2;p['size'][1]=7.9-low
  v['parts']=keep;removed[v['id']]=count
 for v in docs['landmarks']['visuals']:
  if v['id'] not in ['coppermere:bridge','coppermere:island_bridge']:continue
  target=16.082 if v['id']=='coppermere:bridge' else 14.50
  gain=target/11.9832296371
  for p in v['parts']+v.get('surfaces',[]):
   p['center'][0]*=gain;p['size'][0]*=gain
   for key in ['end','tip']:
    if key in p:p[key][0]*=gain
   if 'rise_x' in p:p['rise_x']=[x/gain for x in p['rise_x']]
 for v in docs['worksites']['visuals']:
  if v['id']=='coppermere:stable':stretch_stable(v)
  if v['id']=='coppermere:farmhouse':
   v['parts'] += [box([-5.55,11.74,-2.52],[1.62,5.12,1.61],[.47,.46,.40],'masonry',solid=True,material='stone'),
                  box([-5.55,14.34,-2.52],[2.12,.28,2.07],[.58,.56,.48],'masonry'),
                  box([-5.55,14.58,-2.52],[1.25,.20,1.20],[.32,.33,.28],'masonry')]
 for name,d in docs.items():write(CONTENT/(name+'.json'),d)
 write(CONTENT/'uppers.json',dict(schema=1,visuals=uppers()))
 write(a.receipt,dict(build='2.5.6.69546',source='Visible source WMO triangle envelopes; exclude material255 helper faces',
  retired_upper_parts=removed,hall_modules=dict(watch=dict(shaft_lift=7.9,cap_lift=11.5),company=dict(shaft_lift=7.9,cap_lift=11.5)),
  hall_silhouette_adaptation='Compact house scale retained. Short tapered shaft 5.7 to 4.6 m, broad 7.4 m clock chamber and 9.8 m roof eaves; source-like ratios prioritized over matching the 55.662 m full-source height. Lower core only shortened above 7.9 m local, preserving its lower room boundaries.',
  mill_silhouette_adaptation='Compact left saw-room scale retained. Layered bent roof, front dormer and open ridge turret replace the superseded tall closed loft. Existing floor, room bounds and original roof collision remain.',
  bridge_base_widths_m=dict(high=16.082,low=14.50),
  bridge_instances=[dict(name=name,native_recipe_width_m=width,native_scale=scale,native_placed_width_m=width*scale,
      source_visible_recipe_width_m=16.082,comparison='Source WMO before source placed-instance scale; native scale is a fitted crossing adaptation')
      for name,width,scale in [('North island bridge',14.50,1.12),('South island bridge',14.50,1.10),
                               ('Stable bridge',16.082,.991),('Farm bridge',16.082,1.04)]],
  qualifications='Native floors, portal walls, six hall lights, bridge lengths/deck elevations and water beds retained. Upper volumes are closed exterior structures, not added walkable storeys. Full ground-floor room dimensions remain compact adaptations.'))
 print('Authored six upper modules, complete bridge widths, Stable roof and Farm chimney; retired',removed)
if __name__=='__main__':main()
