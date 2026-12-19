"""Gilnean interior framing from the dated cottage footage and room surveys.

The structure carries these parts in its own frame: no floating dressing,
separate ceiling prop or imported image is needed to close the room.
"""
import math
from author_buildings import FIT, box, beam, part, face, soffit, TIMBER, WOOD, STONE, IRON, GLASS


def arch(parts, x, z, half, spring, peak, radius=.16):
    path=[[x-half,0,z],[x-half,spring,z],[x-half*.70,spring+(peak-spring)*.48,z],
          [x,peak,z],[x+half*.70,spring+(peak-spring)*.48,z],[x+half,spring,z],[x+half,0,z]]
    for a,b in zip(path,path[1:]):parts.append(beam(a,b,radius,TIMBER))


def pendant(parts, x, ceiling, z):
    parts.extend([beam([x,ceiling,z],[x,ceiling-.55,z],.045,IRON),
                  part('ellipsoid',[x,ceiling-.91,z],[.20,.36,.20],GLASS,sides=8,latitude_bands=6),
                  box([x,ceiling-.53,z],[.44,.13,.44],IRON),
                  box([x,ceiling-1.29,z],[.33,.12,.33],IRON)])


def room(recipe,w,d,door=2.15,body_z=0.,height=4.25,small=True):
    p=recipe['parts'];front=d/2+body_z;back=-d/2+body_z
    # The visible floor is the top of the existing physical floor slab.
    for item in p:
        if item['primitive']=='box' and item.get('walkable') and item['center'][1]<0 and item['size'][0]>w*.8:
            item['finish']='setts';item['color']=[.265,.275,.255]
    # A continuous timber lower lining stops below every glazed aperture.
    for side in [-1,1]:p.append(box([side*(w/2-.23),.48,body_z],[.08,.94,d-.5],TIMBER))
    p.append(box([0,.48,back+.23],[w-.5,.94,.08],TIMBER))
    for a,b in [(-w/2+.22,door-1.22),(door+1.22,w/2-.22)]:
        if b>a:p.append(box([(a+b)/2,.48,front-.23],[b-a,.94,.08],TIMBER))
    # Pointed doorway and substantial knee-braced roof timbers, visible inside.
    arch(p,door,front-.27,1.19,2.55,3.48)
    top=min(height-.13,4.12)
    for z in [back+.35,body_z,front-.35]:
        p.append(box([0,top,z],[w-.4,.26,.32],TIMBER))
        for sign in [-1,1]:
            p.append(beam([sign*(w/2-.26),top-.85,z],[sign*(w/2-1.3),top-.04,z],.17,TIMBER))
    # The cottage footage shows a compact stone hearth with a real dark
    # opening, rather than a solid chest painted like a fireplace.
    if small:
        hx,hz=-3.3,back+.9
        p[:]=[v for v in p if not (v['primitive']=='box' and v['center']==[hx,.8,hz] and v.get('solid'))]
        for x in [hx-1.12,hx+1.12]:p.append(box([x,1.03,hz],[.44,2.06,1.35],STONE,True,finish='masonry'))
        p.extend([box([hx,2.15,hz],[2.8,.35,1.6],STONE,True,finish='masonry'),
                  box([hx,.12,hz+.14],[2.9,.24,1.75],STONE,True,finish='masonry'),
                  box([hx,1.,hz-.55],[1.85,1.8,.12],IRON),
                  part('flame',[hx,.26,hz+.15],[1.35,1.35,.48],[.96,.39,.09],motion=6)])
    pendant(p,-1.0,top-.08,body_z+1.2)
    recipe.setdefault('lights',[]).append(dict(center=[-1.,top-1.1,body_z+1.2],color=[1.,.62,.29],radius=7,intensity=.63,flicker=.08,emitter='lantern'))
    # Wall documents and a pointed framed notice are procedural paper/wood.
    p.append(box([-w/2+.29,2.,body_z+1.7],[.025,.95,.64],[.56,.48,.33],finish='plain'))
    # Decorative roof boards meet the top wall behind the knee braces. This
    # remains outside the doorway and the entire measured walking aisle.
    for side in [-1,1]:p.append(box([side*(w/2-.18),top,body_z],[.23,.35,d+.12],TIMBER))


def polish(visuals):
    by_id={v['id']:v for v in visuals}
    room(by_id['tideglass:cottage'],FIT['house_a_width'],FIT['house_a_depth'])
    room(by_id['tideglass:house_e'],FIT['house_e_width'],FIT['house_e_depth'],height=4.2)
    house=by_id['tideglass:house_c'];w,d=FIT['house_c_width'],FIT['house_c_depth'];body=FIT['house_c_body_z']
    room(house,w,d,0.,body,8.0,False)
    # Close the rear supported wing's roof-to-wall seam and line the gallery.
    soffit(house['parts'],(10.6,10.6),(9.0,9.15),8.47,(0.,-10.8))
    for side in [-1,1]:
        house['parts'].append(box([side*(w/2-.22),7.62,body],[.20,.78,d+.12],TIMBER))
    # The upper gallery is timber, with rafters following the roof rather than
    # floating straight beams across its air volume.
    for z in [-5.6,1.8,8.5]:
        for sign in [-1,1]:
            house['parts'].append(beam([sign*6.45,9.6,z],[0,21.55,z],.16,TIMBER))
    # The roof stack's old conservative collider extends below the roof into
    # the gallery. Its visible brick begins within the roof, rather than
    # hanging unsupported in the room. Preserve the collider and stair aisle.
    for item in list(house['parts']):
        if item['primitive']=='box' and item['center'][0]==4.7 and item['size'][1]>12.:
            top=item['center'][1]+item['size'][1]/2
            item['collision_only']=True
            house['parts'].append(box([4.7,(top+14.)/2,item['center'][2]],
                                      [item['size'][0],top-14.,item['size'][2]],STONE,finish='masonry'))
    hall=by_id['tideglass:stronghold_hall']
    room(hall,18.9,29.7,0.,0.,8.,False)
    # The hall's existing pitched roof has closed native gables; its projecting
    # eaves still need a real underside meeting the load-bearing wall.
    soffit(hall['parts'],(21.3,31.6),(18.65,29.45),7.96)
    hall['parts'].append(box([-5.8,4.4,-29.7/2+1.7],[1.45,5.4,1.4],STONE,True,finish='masonry'))
    for recipe in (house,hall,by_id['tideglass:cottage'],by_id['tideglass:house_e']):
        assert len(recipe['parts'])<=640,(recipe['id'],len(recipe['parts']))
