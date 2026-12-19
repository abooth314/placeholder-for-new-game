"""Offline curricula for limited attention. No world state at inference.

The inputs mirror field_attention.hpp. These are synthetic *observations*.
The pilot never sees the locations or even the number of occluded actors.
Closed-loop crowd trials measure whether these priors were useful.
"""
import math

import torch

DIRECTED = ("perimeter", "peripheral", "interval", "watchful", "rotation")
PRACTICES = ("scout", "watch", "guard", *DIRECTED)


def draw(n, device, columns):
    return torch.rand((columns, n), device=device).unbind(0)


def bearing_input(x):
    # The chooser only needs relative alignment, presence and scalar
    # context. No branch cut at pi, and the nine bearings co-rotate.
    dot=x[:,21]*x[:,30]+x[:,22]*x[:,31]
    return torch.stack([x[:,j] for j in (
        11,12,13,14,15,16,17,18,19,20,23,25,28,29,32,34,35,38,39,42,44,45,46,47)]+
        [dot, (x[:,23]>0).float(), (x[:,28]>0).float(), (x[:,32]>0).float(),
         (x[:,38]>0).float(), (x[:,42]>0).float(),x[:,9],x[:,10]],1)


def bearing(n,role,device,practice="perimeter"):
    if practice not in DIRECTED:
        raise ValueError("Choose a directed attention practice for bearing")
    return attention(n,role,device,practice,select_only=True)


def attention(n, role, device, practice="scout", *, select_only=False):
    if practice not in PRACTICES:
        raise ValueError(practice)
    # The four old scan choices are a coarse scale, not teacher labels.
    u = draw(n, device, 57)
    base = (4*u[0]).long()
    presets = [(base == i).float() for i in range(4)]
    radius = 18*presets[0]+48*presets[1]+94*presets[2]+160*presets[3]
    half = math.pi+(1.65-math.pi)*presets[1]
    height = radius.clamp_max(60)
    fresh = u[1]<.18
    phase = torch.where(fresh,0.,(u[2]*4).floor())
    sine,cosine = (phase==1).float()-(phase==3).float(),(phase==0).float()-(phase==2).float()
    previous = torch.where(fresh,6.,u[3]*188)
    inner = torch.where(fresh | (u[4]<.72),0.,u[5]*previous*.6)
    yaw = torch.where(fresh,0.,(u[6]-.5)*(2*math.pi))
    width = torch.where(fresh | (u[7]<.5),1.,.1+.9*u[8])
    # Empty, sparse, full, and over-subscribed intervals. Occupation
    # counts remembered contacts too. Excess means *visible* excess.
    def occupancy(i):
        count = torch.where(fresh | (u[i]<.33),0.,(12*u[i+1]).floor().clamp_max(10))
        stale = torch.where(u[i+2]<.6,0.,(u[i+3]*(1+count)).floor())
        extra = ((count==10)&(u[i+4]<.45)).float()
        return count, stale, extra
    allies, old_a, more_a = occupancy(9)
    foes, old_e, more_e = occupancy(14)
    neutrals = torch.where(fresh | (u[19]<.74),0.,(u[20]*6).floor())
    wounded = torch.where((allies>old_a)&(u[21]<.6),u[22],0.)
    shown = allies+foes+neutrals-old_a-old_e
    confirmed = (1.1*shown*u[23]).floor()+more_a+more_e
    admitted = torch.where(u[24]<.6,0.,(u[25]*(confirmed+1)).floor())
    # A bearing is always a pair to keep straight back continuous.
    def direction(i, valid):
        a=(u[i]-.5)*(2*math.pi)
        return (a.cos()*valid, a.sin()*valid)
    enemy = (foes>old_e)&(u[26]<.92)
    patient = (allies>old_a)&(wounded>.05)&((~enemy)|(u[27]<(.62 if role==2 else .07)))
    enemy = enemy & ~patient
    focus = enemy | patient
    f,r = direction(28,focus)
    distance = focus*(1.1+u[29].square()*69)
    elevation = torch.where(u[30]<.65,0.,(u[31]-.5)*.85*distance).clamp(-43,43)
    goal = u[32]<.61
    gf,gr = direction(33,goal)
    gd = goal*(3.+u[34]*210)
    travel = goal & ((u[35]<.42)|~focus)
    heard = u[36]<.27
    ef,er = direction(37,heard)
    ed = heard*(1.+u[38].square()*101)
    eh = torch.where(u[39]<.60,0.,(u[40]-.5)*ed).clamp(-45,45)
    age = heard*u[41].square()*6
    suspicion = heard*torch.where(u[42]>.7,1.,u[43])
    alert=practice in ("watchful","rotation")
    lost = old_e>0
    if alert:
        lost=lost & (u[21]>.24)
    lf,lr = direction(44,lost)
    ld = lost*(u[45]*82+1)
    la = lost*((1.+u[46]*5) if alert else u[46]*6)
    group = (allies>old_a)&(u[47]<.88)
    af,ar = direction(48,group)
    ad = group*(.2+u[49]*59)
    ah = (u[50]-.5)*ad*.45
    motion = torch.where(u[51]<.28,0.,u[52]*1.26)
    health = torch.where(u[53]<.48,1.,u[54])
    hurt = u[55]<.16
    alarm = u[56]
    x = torch.stack([*presets,previous/160,inner/64,width,yaw.cos(),yaw.sin(),admitted/5,confirmed/10,
                     sine,cosine,allies/10,foes/10,neutrals/5,wounded,old_a/10,old_e/10,more_a,more_e,
                     f,r,distance/60,elevation/24,patient.float()-enemy.float(),gf,gr,gd/120,travel.float(),
                     ef,er,ed/60,eh/24,age/6,suspicion,lf,lr,ld/60,la/6,
                     af,ar,ad/40,ah/24,motion,health,hurt.float(),alarm],1).clamp(-2,2)
    # Most decisions keep broad peripheral coverage. Focus the search when
    # there is evidence to follow, an approach to screen, or crowding. Revisit
    # the sides and rear, even with a perfectly good target straight ahead.
    crowded = (foes>=8) | (allies>=9) | (more_e>0) | (more_a>0)
    far = distance > (22 if role in (1,3) else 34)
    close = enemy & (distance<9)
    browse = (cosine<0) | (hurt&close)
    cue = heard & (age<2.2) & (suspicion>.15) & ((~focus)|crowded|(ef*f+er*r<.72))
    recover = ~cue & lost & (la<2.4) & (~focus | crowded)
    if practice in DIRECTED:
        # Repeated hints must not suppress the periodic peripheral survey.
        cue=cue & ~((cosine<0)&crowded)
        recover=recover & ~((cosine<0)&crowded)
    objective = ~cue & ~recover & travel & (gd>16) & ((foes>=6) | (more_e>0)) & ~browse
    aid = ~cue & ~recover & ~objective & group & (wounded>.2) & (allies>=7) & ~browse
    follow = ~cue & ~recover & ~objective & ~aid & focus & far & ~browse
    purposeful = cue | recover | objective | aid | follow
    # A side survey has no privileged cue. The side comes from local time
    # and the bearing of the existing fight.
    side = crowded & ~purposeful & (sine!=0) & ~hurt & focus
    if practice=="guard":
        side = side & ~close
    rear = (cosine<0) & crowded & ~purposeful & focus
    if practice in DIRECTED:
        selection=(follow.long()+2*objective.long()+3*cue.long()+4*recover.long()+5*aid.long()+
                   (6+(sine>0).long())*side.long()+8*rear.long())
        if select_only:
            return bearing_input(x),selection
        # Supply the selected source, not its ideal aperture. At inference
        # the source comes from the separately trained bearing network.
        x[:,4:13]=torch.stack([(selection==k).float() for k in range(9)],1)
    def select(voice,memory,site,helped,tracked,flank,default):
        v=torch.where(side,flank,default)
        for mask,term in ((follow,tracked),(aid,helped),(objective,site),(recover,memory),(cue,voice)):
            v=torch.where(mask,term,v)
        return v
    dx=select(ef,lf,gf,af,f,-sine*r,1.)
    dy=select(er,lr,gr,ar,r,sine*f,0.)
    # Off-axis searches over a directional hint should include substantial
    # error and plausible motion over the whole one-second cadence.
    deep=select(ed,ld,gd.clamp_max(144),ad,distance,0.,0.)
    high=select(eh,0.,0.,ah,elevation,0.,0.)
    cover=select(20.+8.*age,24.+8.*la,39.,27.,29.,25.,30.)
    outer=select((ed+cover).clamp_min(32),(ld+cover).clamp_min(42),
                 (gd+32).clamp(65,186),(ad+25).clamp_min(38),
                 (distance+32).clamp_min(56),60.,
                 torch.where(focus,torch.where(close,29.,(distance+38).clamp_min(44)),
                             torch.maximum(radius,torch.where(goal,158.,112.))))
    if practice=="watch":
        outer=torch.maximum(outer,torch.where(browse,108.,torch.where(focus,56.,130.)))
    if practice=="guard":
        outer=torch.where(purposeful | side,outer,radius)
    # Negative labels provide slack for the exact-zero inner and full-circle
    # clamps. Preserve room for sudden close threats on every peripheral look.
    start=torch.where(purposeful & crowded & ~hurt,((deep-cover)*.65).clamp(-4,58),-5.)
    arc=select((.72+.22*age+8/(ed+8)).clamp_max(1.95),1.15+.25*la,
               1.03,1.38,torch.where(crowded,1.28,1.95),1.7,math.pi+.30)
    if practice=="watch":
        arc=torch.minimum(arc+.32,torch.full_like(arc,math.pi+.3))
    if practice in DIRECTED:
        # The direction is selected by the preceding head in this variant.
        # Regress width, depth, height and both order controls around it.
        dx,dy=torch.ones_like(dx),torch.zeros_like(dy)
        outer=torch.where(side | rear,72.,outer)
        arc=torch.where(rear,2.52,torch.where(side,1.70,arc))
        if practice=="peripheral" or alert:
            arc=torch.where(rear,math.pi+.34,torch.minimum(arc+.3,torch.full_like(arc,math.pi+.3)))
            outer=torch.maximum(outer,torch.where(rear,96.,torch.where(focus,52.,115.)))
        if alert:
            # A full card already supplies the main target. Shift attention
            # to the periphery, especially when taking damage from a flank.
            peripheral=(crowded & (~purposeful | hurt)) | (hurt & ~cue)
            minimum=2.55 if practice=="watchful" else 2.91
            arc=torch.where(peripheral,arc.clamp_min(minimum),arc)
            outer=torch.where(peripheral,outer.clamp_min(68.),outer)
        if practice=="interval":
            broad=~crowded & ~cue & ~recover & ~follow
            outer=torch.where(broad,radius,outer)
            arc=torch.where(broad,half,arc)
    near_arc=torch.where(purposeful,arc+.29,arc)
    pad=torch.where(purposeful,(13.+.19*deep).clamp_max(48),(outer*.52+5).clamp(15,65))
    low=torch.minimum(high-pad,torch.full_like(pad,-4.)).clamp_min(-62.)
    top=torch.maximum(high+pad,torch.full_like(pad,4.)).clamp_max(62.)
    prefer_far=purposeful & crowded & (deep>25) & ~hurt
    prefer_high=purposeful & (high>2)
    y=torch.stack([dx-1,dy,start/40,(outer-radius)/80,near_arc/math.pi-1,(arc-half)/math.pi,
                   (low+height)/60,(top-height)/60,prefer_far.float()-.5,prefer_high.float()-.5],1)
    return x,y


def retention(n, role, device, practice="scout"):
    if practice not in PRACTICES:
        raise ValueError(practice)
    u=draw(n,device,34)
    ally=u[0]<.43
    neutral=u[0]>.91
    foe=~ally & ~neutral
    visible=u[1]<.76
    age=torch.where(visible,0.,.018+.982*u[2])
    distance=.5+94*u[3].square()
    hp=torch.where(u[4]<.54,1.,u[5])
    reach=torch.where(neutral,0.,torch.where(u[6]>.5,2.4,12+42*u[7]))
    preparing=~neutral & (u[8]<.21)
    engaged=~neutral & (u[9]<.58)
    hit=~neutral & (u[10]<.14)
    mounted=u[11]<.18
    acquired=torch.maximum(age*2,torch.where(u[12]<.53,1.,u[13])).clamp_max(1.)
    def alignment(i):
        return torch.where(u[i]<.32,0.,((u[i+1]-.5)*2*math.pi).cos())
    excess=u[20]<.32
    stale=(u[21]*6).floor()*.1+.1*(~visible)
    cue=torch.where(u[22]<.65,0.,u[23])
    traveling=u[24]<.35
    hurt=u[25]<.22
    inspection=torch.where(visible & (u[26]<.1),u[27],0.)
    in_range=(reach>0)&(distance<=reach+1)
    refresh=u[28]<.25
    focus=alignment(14)
    objective=alignment(16)
    voice=torch.where(cue>0,alignment(18),0.)
    x=torch.stack([ally,foe,neutral,visible,age,distance/48,hp,reach/40,preparing,engaged,hit,mounted,
                   acquired,focus,objective,voice,excess,stale,cue,traveling,hurt,inspection,in_range,refresh],1).float()
    # Estimate the net value of opening a slot. All competitors in the same
    # group share the pressure term, but differ in immediacy and usefulness.
    pressure=1.35*excess+.93*refresh+.85*cue+.32*traveling+.21*hurt+.32*stale
    if practice=="watch":
        pressure=pressure+.36
    if practice=="guard":
        pressure=pressure-.39
    if practice in DIRECTED:
        # Leave room for unseen patients / flankers on the peripheral
        # sweep. Protect a near threat, injured patient or active attacker.
        pressure=pressure+(.98 if practice=="peripheral" else .78)*refresh+.14*~refresh
    if practice in ("watchful","rotation"):
        # Willingness to resample on the beats between surveys. Harder to
        # justify forgetting an active attacker or an injured teammate.
        pressure=pressure+foe*(.76 if practice=="watchful" else 1.31)+.52*hurt+.38*excess
        pressure=pressure-.55*preparing-.52*engaged
    value=pressure+2.6*age+.74*(distance/48).clamp_max(1.55)-1.43
    value=value+.28*neutral-.32*engaged-.40*voice.clamp_min(0)*cue-.16*focus-.15*objective
    risk=1.65*(distance<8)+1.54*preparing+1.1*in_range+.40*hit+.85*inspection
    risk=risk+(2.45 if role==2 else 1.48)*ally*(1-hp)+.58*foe*(1-hp)
    value=value-risk*(1-age)-1.25*(acquired<.33)
    return x,value[:,None].clamp(-3.,3.)
