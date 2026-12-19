"""Project-authored primitive construction in measured model coordinates.

Source X/Y/Z are authoring coordinates only. The output is a new editable
primitive recipe, with native supports, aperture walls and enclosure volumes.
"""
import math

UNIT = .35
NATIVE = .55
STONE = [.43,.44,.38]
PLASTER = [.67,.64,.48]
WOOD = [.29,.23,.15]
BOARDS = [.46,.36,.23]
ROOF = [.48,.44,.29]
MOSS = [.32,.38,.27]
IRON = [.20,.23,.22]


def vec(v): return [round(float(x),6) for x in v]


class Kit:
    def __init__(self, name, center=(0,0), unit=UNIT):
        self.row = {'id':'kilnwater:'+name,'material':'wood','parts':[]}
        self.center = center
        self.unit = unit
        self.apertures = []

    def p(self,x,y,z):
        return vec((-(y-self.center[1])*self.unit,z*self.unit,-(x-self.center[0])*self.unit))

    def box(self,x,y,z,dx,dy,dz,color=BOARDS,finish='boards',solid=True,walk=False,**style):
        if min(dx,dy,dz)<.02: return
        if walk: style['walkable']=True
        if solid:style.setdefault('material','stone' if finish in ('masonry','mineral','setts') else 'wood')
        self.row['parts'].append(dict(primitive='box',center=self.p(x,y,z),size=vec((dy*self.unit,dz*self.unit,dx*self.unit)),
                                      color=color,finish=finish,solid=solid,**style))

    def slab(self,x0,x1,y0,y1,z,color=BOARDS,finish='boards',thickness=.45):
        self.box((x0+x1)/2,(y0+y1)/2,z-thickness/2,x1-x0,y1-y0,thickness,color,finish,walk=True)

    def beam(self,a,b,r=.18,color=WOOD,finish='boards'):
        self.row['parts'].append(dict(primitive='beam',center=self.p(*a),end=self.p(*b),size=vec((r*self.unit,)*3),
                                      color=color,finish=finish))

    def cone(self,x,y,z,r,h,top=0,color=STONE,finish='masonry',sides=8,solid=True):
        self.row['parts'].append(dict(primitive='cone',center=self.p(x,y,z),size=vec((r*self.unit,h*self.unit,max(.005,top*self.unit))),
                                      color=color,finish=finish,sides=sides,solid=solid))

    def triangle(self,a,b,c,color,finish='boards',opacity=1):
        self.row['parts'].append(dict(primitive='triangle',center=self.p(*a),end=self.p(*b),tip=self.p(*c),
                                      size=[.01,.01,.01],color=color,finish=finish,opacity=opacity))

    def wall(self,axis,fixed,lo,hi,z0,z1,color=PLASTER,doors=(),windows=(),thick=.65,finish=None):
        # Openings are real absent wall geometry. Window panes retain collision.
        finish=finish or ('boards' if color in (WOOD,BOARDS) else 'masonry' if color==STONE else 'mineral')
        windows=[row for row in windows if lo<=row[0]-row[1]/2 and row[0]+row[1]/2<=hi]
        holes=[(c-w/2,c+w/2,z0,z0+max(h,4.25)) for c,w,h in doors]
        self.apertures += [(axis,fixed,c,w,z0,z0+max(h,4.25)) for c,w,h in doors]
        holes += [(c-w/2,c+w/2,z,z+h) for c,w,z,h in windows]
        cuts=sorted({lo,hi}|{max(lo,min(hi,a)) for h in holes for a in h[:2]})
        for a,b in zip(cuts,cuts[1:]):
            spans=[(z0,z1)]
            for l,r,bottom,top in holes:
                if a>=r-.001 or b<=l+.001: continue
                spans=[part for u,v in spans for part in ((u,min(v,bottom)),(max(u,top),v)) if part[1]>part[0]+.02]
            for u,v in spans:
                if axis=='x': self.box(fixed,(a+b)/2,(u+v)/2,thick,b-a,v-u,color,finish)
                else: self.box((a+b)/2,fixed,(u+v)/2,b-a,thick,v-u,color,finish)
        for c,w,z,h in windows:
            pane=[.23,.31,.29]
            if axis=='x':
                self.box(fixed,c,z+h/2,.13,w,h,pane,'plain',True,opacity=.42)
                for sign in (-1,1): self.box(fixed,c+sign*(w/2+.13),z+h/2,.85,.23,h+.45,WOOD)
                for zz in (z-.12,z+h+.12): self.box(fixed,c,zz,.85,w+.46,.24,WOOD)
                self.box(fixed,c,z+h/2,.88,.12,h,WOOD)
                self.box(fixed,c,z+h/2,.88,w,.12,WOOD)
            else:
                self.box(c,fixed,z+h/2,w,.13,h,pane,'plain',True,opacity=.42)
                for sign in (-1,1): self.box(c+sign*(w/2+.13),fixed,z+h/2,.23,.85,h+.45,WOOD)
                for zz in (z-.12,z+h+.12): self.box(c,fixed,zz,w+.46,.85,.24,WOOD)
                self.box(c,fixed,z+h/2,.12,.88,h,WOOD)
                self.box(c,fixed,z+h/2,w,.88,.12,WOOD)

    def frame(self,x0,x1,y0,y1,z0,z1,pitch=6,color=WOOD):
        for axis,fixed,lo,hi in [('x',x0,y0,y1),('x',x1,y0,y1),('y',y0,x0,x1),('y',y1,x0,x1)]:
            n=max(1,round((hi-lo)/pitch))
            for i in range(n+1):
                a=lo+(hi-lo)*i/n
                if any(axis==side and abs(fixed-edge)<1.0 and abs(a-c)<w/2+.45 and z0<top and z1>bottom
                       for side,edge,c,w,bottom,top in self.apertures):continue
                if axis=='x': self.box(fixed,a,(z0+z1)/2,.42,.42,z1-z0,color)
                else: self.box(a,fixed,(z0+z1)/2,.42,.42,z1-z0,color)
            for z in (z0,z1):
                # The sole plate is decorative across open doors. Wall and
                # foundation pieces retain their explicit aperture collision.
                if axis=='x': self.box(fixed,(lo+hi)/2,z,.5,hi-lo+.7,.45,color,solid=z==z1)
                else: self.box((lo+hi)/2,fixed,z,hi-lo+.7,.5,.45,color,solid=z==z1)

    def roof(self,x0,x1,y0,y1,eaves,rise,color=ROOF,axis='x',gable=PLASTER,finish='shingles'):
        if axis=='x':
            self.row['parts'].append(dict(primitive='roof',center=self.p((x0+x1)/2,(y0+y1)/2,eaves),
                size=vec(((y1-y0)*self.unit,rise*self.unit,(x1-x0)*self.unit)),color=color,finish=finish,solid=True,
                lining_color=WOOD,gable_color=gable,gable_finish='boards'))
        else:
            xm=(x0+x1)/2
            for a,b in ((x0,xm),(xm,x1)):
                za=eaves+(rise if a==xm else 0);zb=eaves+(rise if b==xm else 0)
                self.triangle((a,y0,za),(a,y1,za),(b,y1,zb),color,finish)
                self.triangle((a,y0,za),(b,y1,zb),(b,y0,zb),color,finish)
            for y in (y0,y1): self.triangle((x0,y,eaves),(x1,y,eaves),(xm,y,eaves+rise),gable)
            self.box(xm,(y0+y1)/2,eaves-.1,x1-x0,y1-y0,.25,WOOD)
        # A little irregularity in the ridge and heavy weathered eaves survives at distance.
        if axis=='x':
            self.beam((x0,(y0+y1)/2,eaves+rise),(x1,(y0+y1)/2,eaves+rise),.23,color)
            for y in (y0,y1): self.beam((x0,y,eaves),(x1,y,eaves),.25,WOOD)
        else:
            self.beam(((x0+x1)/2,y0,eaves+rise),((x0+x1)/2,y1,eaves+rise),.23,color)
        if finish=='weave':
            # Weathered straw bundles follow the actual pitch and continue
            # past irregular eaves; the surface is still a procedural recipe.
            start,end=(x0,x1) if axis=='x' else (y0,y1)
            count=max(4,int((end-start)/1.3))
            for i in range(count+1):
                along=start+(end-start)*i/count
                straw=[max(0,min(1,c*(.82+.15*math.sin(i*2.41)))) for c in color]
                for side in (-1,1):
                    if axis=='x':
                        a=(along,(y0+y1)/2,eaves+rise+.06)
                        z=(along+.18*math.sin(i),y0 if side<0 else y1,eaves+.04)
                    else:
                        a=((x0+x1)/2,along,eaves+rise+.06)
                        z=(x0 if side<0 else x1,along+.18*math.sin(i),eaves+.04)
                    self.beam(a,z,.055,straw,'weave')

    def ramp(self,a,b,width=3.5):
        dx,dy,dz=(b[i]-a[i] for i in range(3));length=math.hypot(dx,dy)
        mx,my,mz=((a[i]+b[i])/2 for i in range(3))
        self.row.setdefault('surfaces',[]).append(dict(center=self.p(mx,my,mz),
            size=vec(((abs(dy)+width)*self.unit,.01,(abs(dx)+width)*self.unit)),
            rise_x=round(-dy*dz/(length*length),7),rise_z=round(-dx*dz/(length*length),7),material='stairs'))
        # Native support is the continuous inclined plane. Small non-solid
        # treads show its curve without adding overlapping diagonal riser boxes.
        count=max(1,math.ceil(abs(dz)*NATIVE/.16))
        for i in range(count):
            t=(i+.5)/count
            self.box(a[0]+dx*t,a[1]+dy*t,a[2]+dz*t-.18,
                abs(dx)/count+width*.64,abs(dy)/count+width*.64,.27,BOARDS,'boards',False)
        self.beam((a[0],a[1],a[2]+1.6),(b[0],b[1],b[2]+1.6),.12)
        self.point(*a);self.point(*b)

    def stairs(self,axis,fixed,width,start,end,z0,z1,rails=True,color=BOARDS,finish='boards'):
        run=end-start;rise=(z1-z0)/run
        cx,cy=(fixed,(start+end)/2) if axis=='y' else ((start+end)/2,fixed)
        surface=dict(center=self.p(cx,cy,(z0+z1)/2),size=vec((abs(run)*self.unit if axis=='y' else width*self.unit,.01,
            width*self.unit if axis=='y' else abs(run)*self.unit)),material='stairs')
        surface['rise_x' if axis=='y' else 'rise_z']=-rise
        self.row.setdefault('surfaces',[]).append(surface)
        count=max(1,math.ceil(abs(z1-z0)*NATIVE/.16))
        for i in range(count):
            t=(i+.5)/count; along=start+t*run;z=z0+t*(z1-z0)
            x,y=(fixed,along) if axis=='y' else (along,fixed)
            self.box(x,y,z-.25,width if axis=='y' else abs(run)/count+.04,
                     abs(run)/count+.04 if axis=='y' else width,.38,color,finish,False)
            # Open treads observe the continuous native support. Recess the
            # solid understructure by .275 native m so the full-sized native
            # capsule can approach the short reference risers without striking
            # a later tread before its feet reach that support.
            self.box(x,y,z-.95,width if axis=='y' else abs(run)/count+.04,
                     abs(run)/count+.04 if axis=='y' else width,.90,color,finish)
        for sign in (-1,1):
            a=(fixed+sign*(width/2+.15),start,z0) if axis=='y' else (start,fixed+sign*(width/2+.15),z0)
            b=(a[0],end,z1) if axis=='y' else (end,a[1],z1)
            self.beam(a,b,.21)
            if rails: self.beam((a[0],a[1],a[2]+1.7),(b[0],b[1],b[2]+1.7),.16)
        for t in (0,.5,1):
            a=start+t*run;x,y=(fixed,a) if axis=='y' else (a,fixed)
            self.point(x,y,z0+t*(z1-z0))

    def enclosure(self,x0,x1,y0,y1,z0,z1):
        self.row.setdefault('interiors',[]).append(dict(center=self.p((x0+x1)/2,(y0+y1)/2,(z0+z1)/2),
            size=vec(((y1-y0)*self.unit,(z1-z0)*self.unit,(x1-x0)*self.unit))))

    def point(self,x,y,z):
        points=self.row.setdefault('route_points',[])
        p=self.p(x,y,z)
        if p not in points and len(points)<24: points.append(p)

    def light(self,x,y,z,color=(1,.71,.38),radius=9,intensity=.65):
        if len(self.row.setdefault('lights',[]))<8:
            self.row['lights'].append(dict(center=self.p(x,y,z),color=color,radius=radius*self.unit,
                intensity=intensity,flicker=.09,emitter='lantern'))

    def validate(self):
        assert 0<len(self.row['parts'])<=640,(self.row['id'],len(self.row['parts']))
        for p in self.row['parts']:
            for key in ('center','end','tip'):
                assert all(abs(v)<=20.00001 for v in p.get(key,[])),(self.row['id'],key,p)
            assert all(.005<=v<=30 for v in p['size']), (self.row['id'],p)
        assert len(self.row.get('surfaces',[]))<=32
        return self.row
