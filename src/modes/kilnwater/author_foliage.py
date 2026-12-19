"""New procedural branching and crowns fitted to source bounding measurements."""
import math
from recipe_kit import WOOD

def add(b,family,bounds=None,seed=0):
    pine='pine' in family
    height=16. if pine else 8.
    if bounds:
        lo,hi=bounds;span=hi[2]-lo[2]
        width=(hi[0]-lo[0])*height/span;depth=(hi[1]-lo[1])*height/span;root=lo[2]*height/span
    else:
        width=height*(.52 if pine else .65);depth=width;root=-.10
    trunk=.015*height if pine else .026*height
    b.cone(0,0,root,trunk,height*(.91 if pine else .65),trunk*.31,WOOD,'bark',8)
    if pine:
        index=int(family[-1]) if family[-1].isdigit() else 0
        colors=([.52,.48,.19],[.43,.48,.23],[.66,.54,.23],[.36,.44,.23])
        color=[.25,.38,.25] if family=='silver_pine' else colors[index]
        # Narrow separated sprays leave open trunk/branch space; these are
        # individual authored leaves, rather than opaque conical skirts.
        for tier in range(5):
            level=root+height*(.40+tier*.115);factor=1.-tier*.18
            for arm in range(8):
                a=arm*math.pi/4+tier*.47+seed*.013
                x=math.cos(a)*width*.5*factor;y=math.sin(a)*depth*.5*factor
                bend=.88+.12*math.sin(arm*1.7+tier+seed)
                tip=(x*bend,y*bend,level-height*(.055+.012*(arm%3)))
                base=(x*.12,y*.12,level+height*.09)
                b.row['parts'].append(dict(primitive='leaf',center=b.p(*base),end=b.p(*tip),
                    size=[min(width,depth)*factor*.105,.13,.07],
                    color=[min(1,v*(.94+.03*(arm%4))) for v in color],finish='foliage'))
                if arm%2==0:b.beam((0,0,level+.08*height),tip,.035,WOOD,'bark')
        b.cone(0,0,root+height*.91,height*.024,height*.09,.005,color,'foliage',7,False)
    else:
        centers=[(-.20*width,-.15*depth,.70,.30,.35,.18),(.20*width,.15*depth,.82,.30,.35,.18),(0,0,.88,.34,.37,.12)]
        for i,(x,y,z,rx,ry,rz) in enumerate(centers):
            b.row['parts'].append(dict(primitive='canopy',center=b.p(x,y,root+height*z),
                size=[depth*ry,height*rz,width*rx],color=[.32+.025*i,.41+.015*i,.19],finish='foliage'))
            b.beam((0,0,root+height*.38),(x,y,root+height*z),height*.018,WOOD,'bark')

