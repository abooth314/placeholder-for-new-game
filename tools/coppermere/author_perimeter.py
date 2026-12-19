"""Original ADT fans sampled into the existing native outer-terrain chart."""
from pathlib import Path
import argparse,gzip,hashlib,json,math,struct
ROOT=Path(__file__).resolve().parents[2]
from author_fidelity import author
L=256.;STEP=25/6;CHUNK=STEP*8;ORIGIN=CHUNK*512

def source(east,north):
 x,z=math.sinh(east/L),math.cosh(east/L)*math.sinh(north/L);r=math.hypot(x,z);f=L*math.asinh(r)/r if r else L
 we,wn=x*f,z*f;e,n=we,wn
 for _ in range(14):
  q=L*L;k=.96136474609375-.048154296875*(e*e+n*n)/q
  pe=e*k*1.00374755859375+e*n*n*.09676513671875/q
  pn=n*k/1.00374755859375+n*e*e*.10731201171875/q
  de,dn=pe-we,pn-wn
  if abs(de)+abs(dn)<1e-10:break
  a=1.00374755859375*(k-2*.048154296875*e*e/q)+.09676513671875*n*n/q
  b=2*e*n*(-1.00374755859375*.048154296875+.09676513671875)/q
  c=2*e*n*(-.048154296875/1.00374755859375+.10731201171875)/q
  d=(k-2*.048154296875*n*n/q)/1.00374755859375+.10731201171875*e*e/q
  det=a*d-b*c;e-=(d*de-b*dn)/det;n-=(a*dn-c*de)/det
 return 1000+n/.9144,1000-e/.9144

def main():
 p=argparse.ArgumentParser();p.add_argument('--archive',type=Path,default=Path('D:/Battleground Research/Arathi Basin'));p.add_argument('--receipt',type=Path,required=True);args=p.parse_args()
 path=args.archive/'documents/tbc-anniversary-69546/terrain-height-array.f32.gz'
 samples=struct.unpack('<593920f',gzip.decompress(path.read_bytes()))
 def height(x,y):
  cf,rf=(ORIGIN-y)/CHUNK,(ORIGIN-x)/CHUNK;c,r=math.floor(cf),math.floor(rf)
  if not(448<=c<512 and 448<=r<512):return None
  u,v=8*(cf-c),8*(rf-r);ci,ri=math.floor(u),math.floor(v);u-=ci;v-=ri
  k=((r-448)*64+c-448)*145+ri*17+ci
  tl,tr,bl,br,mid=[samples[i] for i in [k,k+1,k+17,k+18,k+9]]
  if v<=u and v<=1-u:h=tl*(1-u-v)+tr*(u-v)+mid*2*v
  elif u<=v and u<=1-v:h=tl*(1-v-u)+bl*(v-u)+mid*2*u
  elif u>=v and u>=1-v:h=tr*(u-v)+br*(u+v-1)+mid*2*(1-u)
  else:h=bl*(v-u)+br*(v+u-1)+mid*2*(1-v)
  return 2.18+.9144*(h+64.5)
 west,south,spacing,width,rows=-474.,-303.,3.,307,203
 def station(e,n):
  x,y=source(e,n)
  if not(0<x<2133.3333 and 0<y<2133.3333):return -32768
  check=author(x,y)
  if max(abs(check[0]-e),abs(check[1]-n))>1e-5:return -32768
  value=height(x,y)
  return round(10*value) if value is not None else -32768
 grid=[[station(west+c*spacing,south+r*spacing) for c in range(width)] for r in range(rows)]
 assert min(map(min,grid))>=-32768 and max(map(max,grid))<=32767
 lines=['// Original 2.5.6.69546 ADT fans, resampled in the existing L=256 Fermi authoring chart.',
        '// Only the outer terrain band consumes this table. Decimetre normal heights.',
        f'constexpr double outer_west = {west:g}, outer_south = {south:g}, outer_spacing = {spacing:g};',
        f'constexpr int outer_columns = {width}, outer_rows = {rows};',
        'constexpr std::int16_t outer_heights[outer_rows][outer_columns]{']
 for row in grid:lines.append('    {'+', '.join(map(str,row))+'},')
 lines.append('};')
 target=ROOT/'src/modes/coppermere/perimeter_survey.inc';target.write_text('\n'.join(lines)+'\n')
 receipt=dict(build='2.5.6.69546',source_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
  method='Four original ADT triangle fans per cell, source Z up, 0.9144 m conversion and existing nonlinear horizontal fit. Three-metre authoring chart spacing is not a constant physical edge length.',
  chart=dict(west=west,south=south,spacing=spacing,columns=width,rows=rows),quantization='0.1 m normal height',
  range_normal_height_m=[min(x for row in grid for x in row if x!=-32768)*.1,max(map(max,grid))*.1],
  invalid_station_sentinel=-32768,invalid_stations=sum(x==-32768 for row in grid for x in row),
  invalid_station_policy='Retain the existing native outer grade where the fit has no verified in-bounds inverse; no height is invented from an out-of-domain client coordinate.',
  runtime_sha256=hashlib.sha256(target.read_bytes()).hexdigest(),
  application='Blend only within 42 m chart distance of the perimeter and outside it, before roads/pads/foundations and final exact water bed. Retire the unmeasured additive perimeter ridge.')
 args.receipt.write_text(json.dumps(receipt,indent=2)+'\n');print('Generated',width*rows,'outer chart height stations',target.stat().st_size,'bytes')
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
