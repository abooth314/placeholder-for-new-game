"""Sparse opportunities for independently targeted support and weapon actions.

Each row represents one physically observed candidate or no target. Negative
utilities defer to the ordinary policy. Class knowledge lives in the labels.
The runtime compares the learned scores and the ordinary admission masks.
"""
import math
import torch


PRACTICES = ("original","steady","ambush","patient","reset","sidestep","opening","escape","hillside",
             "flank","commit","fuse","spark")


def skill(n, role, device, practice="original"):
    if practice not in PRACTICES:
        raise ValueError("Unknown skill practice")
    a = torch.rand(80,n,device=device)
    ignition=role==3 and practice in ("fuse","spark")
    if ignition:
        # Observe several correlated follow-up decisions after a successful
        # placement. The caster has already spent mana, its primary is
        # ready, and the placement cooldown is still counting down.
        q=torch.rand(24,n,device=device)
        aligned=q[0]<.34
        for index,value in ((0,.87),(2,.81),(4,.25),(6,.18),(8,.21),(10,.69),
                            (11,.45),(12,.78),(13,.43),(14,0.),(15,.15),(16,.26),
                            (17,.03),(19,.13),(21,.43),(22,.14+.6*q[1]),(23,.63),
                            (24,.77),(27,.71),(28,.19),(29,.13),(30,.07),(31,.15),
                            (35,.84),(36,.45),(37,.45),(38,q[2]),(45,.35),(46,.66),
                            (47,.05+q[3]*.93),(51,.1),(52,.25),(55,.87),(56,.24),
                            (57,.64),(58,.27+.31*q[4]),(60,.89),(61,.05)):
            a[index]=torch.where(aligned,value,a[index])
        a[1]=torch.where(aligned,((4.+13.*q[5])/24)**(1/1.48),a[1])
        a[3]=torch.where(aligned,.5+.55*(q[6]-.5),a[3])
        a[59]=torch.where(aligned,q[7],a[59])
    hillside = role==3 and practice in ("hillside","commit")
    if hillside:
        # A caster can be looking directly at an unhurt opponent beyond
        # placement range with an unused rune and all abilities ready.
        # Teach that conjunction at several grades, alone and in a group.
        b = torch.rand(8,n,device=device)
        line = b[0]<.34
        for index,value in ((0,.85),(1,(.20+.80*b[1])**(1/1.48)),(2,.8),
                            (3,.5+.36*(b[2]-.5)),(4,.3),(6,.2),(8,.04),(10,.66),
                            (11,.28),(12,.64),(13,.7),(15,.15),(19,.2),
                            (27,.8),(31,.7),(32,torch.where(b[3]<.28,.14,.56)),
                            (35,.16),(36,.8),(37,.8),(43,.5+.65*(b[4]-.5)),(44,.3)):
            a[index]=torch.where(line,value,a[index])
        lone=line & (b[5]<.68)
        a[16]=torch.where(lone,.26,a[16])
        a[17]=torch.where(lone,.04,a[17])
    # Sample short windows densely, including the last metres before contact.
    self = a[0] < .15
    ally = (a[0] >= .15) & (a[0] < (.68 if role in (0,2,5) else .31))
    foe = ~(self | ally)
    actor = ~self
    d = actor * (a[1]**1.48 * torch.where(a[2]<.48,7.,24.))
    quick_lane=role==1 and practice in ("sidestep","opening","escape","flank","commit")
    if quick_lane:
        # Include the entire visible range of the existing skill input.
        d = torch.where(actor & (a[73]<.26),12.+24.*a[74],d)
    yaw = actor * (2*a[3]-1)*torch.where(a[4]<.58,.5,math.pi)
    aspect = torch.where(self,0.,torch.where(a[51]<.2,math.pi+(2*a[5]-1)*.18,a[5]*math.tau))
    facing = torch.cos(aspect)
    hp = torch.where(a[6]<.48,1.,a[7])
    other = torch.where(self,hp,torch.where(a[8]<.34,1.,a[9]))
    windup = actor & (a[10]<.34)
    guard = actor & (a[11]<.12)
    busy = actor & (a[12]<.44)
    disabled = actor & (a[13]<.07)
    energy = actor * a[14]
    focus = actor & (a[15]<.53)
    foes = torch.maximum(foe.float(),(a[16]*5).floor())
    friends = torch.maximum(ally.float(),(a[17]*5).floor())
    closest = torch.where(foes>0,(1.4*a[18]).clamp(max=1),1.)
    closest = torch.where(foe,torch.minimum(closest,d/12),closest)
    closest = torch.where((foes==1)&foe,(d/12).clamp(max=1),closest)
    stamina = torch.where(a[19]<.38,1.,a[20])
    resource = torch.where(a[21]<.25,1.,a[22])
    hurt = a[23]<.22
    fighting = hurt | (a[24]<.42)
    sneaking = (a[25]<.31) & (role in (1,6))
    vanish = (a[26]<.12) & ~sneaking & (role==6)
    mounted = a[27]<.04
    rb,lb,both = [~mounted & (a[j]<.56) for j in (28,29,30)]
    if role==6:
        lb = lb & ~sneaking
        both = both & sneaking
    if role==1:
        both = both & ~fighting & ~sneaking
    mark = (a[31]<.38) & (role==3)
    placing = ~mark & (a[32]<.32) & (role==3)
    hold = placing*torch.where(a[33]<.77,.7+.3*a[34],a[34])
    rune = ~placing & ~mark & (a[35]<.54) & (role==3)
    good = actor & (a[36]<.14)
    bad = actor & (a[37]<.11)
    armed = mark & (a[38]<.75)
    nearby = mark & foe & (a[52]<.7)
    radius = mark*torch.where(nearby,(d+9*(a[39]-.5)).clamp(1.,18.),1.+17*a[39])
    bearing = mark*torch.where(nearby,yaw+.36*(2*a[40]-1),(2*a[40]-1)*torch.where(a[41]<.66,.5,math.pi))
    bearing = torch.atan2(bearing.sin(),bearing.cos())
    elevation = mark*torch.atan2(-1.41+.9*(2*a[42]-1),radius)
    if role==3 and practice!="original":
        # Practice the narrow window between placement, arming, looking at
        # the rune and requesting detonation. Include high and low banks.
        line = mark & foe & (a[73]<.62)
        radius = torch.where(line,(d-4.6*a[74]).clamp(1.,15.8),radius)
        bearing = torch.where(line,yaw+.24*(a[75]-.5),bearing)
        bearing = torch.atan2(bearing.sin(),bearing.cos())
        elevation = torch.where(line,torch.atan2(-1.41+3.*(a[76]-.5),radius),elevation)
        both = both | (line & ~mounted & (a[77]<.72))
    if ignition:
        # Vary distance across the edge of the blast. Pointing can be
        # accurate on a slope even when the enemy is beyond the rune.
        radius=torch.where(aligned,(d-2.25-2.55*q[8]).clamp_min(1.4),radius)
        spread=torch.where(q[9]<.78,.17,.85)
        bearing=torch.where(aligned,(q[10]-.5)*spread,bearing)
        high=radius*(q[7]-.5)*.8
        elevation=torch.where(aligned,torch.atan2(high-1.41,radius),elevation)
    gap = mark*torch.sqrt((d*d+radius*radius-2*d*radius*torch.cos(yaw-bearing)).clamp(min=0))
    pitch = (2*a[43]-1)*torch.where(a[44]<.77,.4,1.44)
    if role==3 and practice!="original":
        pitch = torch.where(line & (a[78]<.65),(elevation+.58*(a[79]-.5)).clamp(-1.44,1.44),pitch)
    if ignition:
        pitch=torch.where(aligned,(elevation+spread*(q[11]-.5)).clamp(-1.44,1.44),pitch)
    rejected = [b & (a[j]<.075) for j,b in zip((45,46,47),(rb,lb,both))]
    sneak = (role==6) & ~vanish & (sneaking | (~fighting & (a[48]<.9)))
    support = torch.minimum(friends,(a[49]*(friends+1)).floor())
    support = torch.maximum((ally & (d<7)).float(),support)
    fatigue = torch.where(support>0,a[50],0.)
    fatigue = torch.where(ally & (d<7),torch.maximum(fatigue,1-energy),fatigue)
    # Timers and readiness come from the ordinary body. In a quiet opening
    # there may be no previous order, hit or secondary cooldown yet.
    cloak = ((role==1) & sneaking) * torch.where(a[53]<.63,1.-.14*a[54],a[54])
    if role==1 and practice in ("flank","commit"):
        # A quiet approach is a correlated sequence. Include the first
        # second of concealment with an undrawn bow and a single threat.
        fresh = foe & ~mounted & sneaking & (a[79]<.58)
        cloak = torch.where(fresh,1.-.067*a[54],cloak)
        foes = torch.where(fresh,1.,foes)
        closest = torch.where(fresh,(d/12).clamp(max=1),closest)
        focus |= fresh
        fighting &= ~fresh
        hurt &= ~fresh
    secondary = ~mounted & (a[55]<.56) & (role in (2,3,5))
    primary = ~mounted & (a[56]<.61)
    cooldown = torch.where(secondary | (a[57]<.4),0.,a[58])
    if role==5:
        # An aimed Judgment opens a short follow-up window. These examples
        # are rare in an independent draw of the cooldown and primary mask.
        combo = foe & ~mounted & (a[68]<.36)
        secondary &= ~combo
        primary |= combo
        cooldown = torch.where(combo,.51+.49*a[69],cooldown)
        d = torch.where(combo,1.+2.35*a[70],d)
        yaw = torch.where(combo,2.3*(a[71]-.5),yaw)
        closest = torch.where(combo,torch.minimum(closest,d/12),closest)
        closest = torch.where(combo & (foes==1),d/12,closest)
        focus |= combo & (a[72]<.65)
    altitude = actor*(2*a[59]-1)*torch.where(a[60]<.71,.08,.42)
    if hillside:
        altitude = torch.where(foe & (b[6]<.55),.52*(b[7]-.5),altitude)
    ground = a[61]<.94
    second_failed = secondary & (a[62]<.045)
    injury = torch.where(support>0,torch.where(a[63]<.45,0.,a[64]),0.)
    injury = torch.where(ally & (d<7),torch.maximum(injury,1-other),injury)
    delay = (~primary & (a[65]<.63))*a[66]
    draw = ~primary & (a[67]<.27)
    if role==1 and practice in ("flank","commit"):
        draw &= ~fresh
    x=torch.stack((actor,foe,ally,self,(d/12).clamp(max=3),1/(1+d),other,yaw.cos(),yaw.sin(),yaw,
                   facing,windup,guard,busy,disabled,energy,focus,foes/4,friends/4,closest,hp,
                   stamina,resource,hurt,fighting,sneaking,vanish,mounted,rb,lb,both,hold,rune,
                   good,bad,mark,radius/12,armed,*rejected,(gap/12).clamp(max=2),pitch,bearing,
                   elevation,sneak,support/4,fatigue,
                   yaw.abs(),aspect.sin(),cloak,secondary,primary,cooldown,placing,altitude,ground,second_failed,
                   (gap/4).clamp(max=1),bearing.abs(),mark*(elevation-pitch).abs(),injury,delay,draw),-1).float()
    scores = torch.full((n,11),-3.,device=device)
    def useful(index,eligible,benefit):
        if index<3:
            eligible = eligible & (rb,lb,both)[index] & ~rejected[index]
        # The same motor action can serve more than one purpose. A second
        # lesson must never erase a valid offer from an earlier one.
        offer=torch.where(eligible & ~mounted,benefit,-3.)
        scores[:,index]=torch.maximum(scores[:,index],offer)
    urgent = (1-other)*2.+.35*focus+.45*busy
    engaged = foe & (d<2.56)
    turn = yaw
    raise_by = -pitch
    forward,lateral = torch.zeros_like(d),torch.zeros_like(d)
    if role==0:
        # Interrupt windups and cover wounded teammates. Cry also restores
        # the caster, so self exhaustion in a formation matters.
        useful(0,engaged & windup & ~disabled,7.5+urgent)
        useful(1,ally & (d>2.74) & (d<6.7) & (other<.89) & (hp>.36) & (stamina>.24),4.+urgent)
        useful(2,ally & (d<6.82) & ((energy<.62) | (stamina<.46)),4.1+1.2*(1-energy))
    if role==1:
        useful(0,foe & (d>3.2) & (d<23.) & (stamina>.26),3.3+.7*focus)
        useful(1,foe & (d<3.9) & (stamina>.31),6.-d*.28)
        useful(2,foe & ~fighting & (d>10.) & ~sneaking & ground,4.4+.3*focus)
        # Shift the firing lane while concealed. Jumping or attacking
        # immediately after the cast would reveal us at the same position.
        silent = foe & (cloak>.935) & (d>5.) & (foes<2)
        if quick_lane:
            # Evaluate the utility of a short reposition while concealed.
            # A passive training target needs no evasive delay. An observed
            # attack or injury can still make lateral movement worthwhile.
            if practice=="sidestep":
                silent=foe & (cloak>.979) & (d>5.) & (foes<2) & (windup | hurt)
            elif practice=="opening":
                silent=foe & (cloak>.971) & (d>6.) & (foes<2) & (windup | (hurt & (hp<.55)))
            elif practice in ("flank","commit"):
                # Spend a short part of a fresh cloak changing lanes inside
                # fighting range. Keep distant opening shots available.
                window = .963 if practice=="flank" else .955
                silent=foe & (cloak>window) & (d>5.) & (foes<2) & ((d<18.) | windup | hurt)
            else:
                silent=foe & (cloak>.960) & (d>4.) & (hurt | ((hp<.5) & windup))
            silent &= ~draw
        useful(9,silent,7.2+.5*focus)
        if practice in ("flank","commit"):
            # A cast ends concealment just like an ordinary shot.
            scores[:,:3]=torch.where(silent[:,None],-3.,scores[:,:3])
        lateral = torch.where(silent,1.85,lateral)
        forward = torch.where(silent,-.42,forward)
    if role==2:
        patient = ally & (d<14.75)
        useful(0,patient & (other<.91) & ~good,4.+urgent)
        useful(1,patient & ((other<.84)|busy) & (friends>=1),4.6+urgent)
        useful(2,patient & bad,8.+urgent)
    if role==3:
        # A held rune has its own pitch and release timing. The target can
        # be lost after placement. Only observation of the caster's own
        # rune and a presently visible enemy can justify a detonation.
        useful(0,foe & ~placing & (d<3.32),5.5+windup)
        # Blink follows our look. Turn across the approaching foe until the
        # forward landing path is clear of their body, then spend the cast.
        retreat = foe & ~placing & lb & (d<3.82) & ground & ~rejected[1]
        pivot = retreat & (yaw.abs()<1.13) & (~rb | (hp<.44) | (yaw.abs()>.64))
        blink = retreat & (yaw.abs()>=1.13)
        useful(9,pivot,6.9+.2*windup)
        useful(1,blink,7.2+.4*windup)
        turn = torch.where(pivot | blink,torch.where(yaw>=0,-1.4,1.4),turn)
        forward = torch.where(pivot,-1.38,forward)
        # Aim just short of a stationary target. A step towards the caster
        # should cross the trigger ring, and standing still stays in reach
        # of a deliberate detonation when the ability is ready.
        point = (d-3.28).clamp(1.85,10.)
        slope = torch.atan2(torch.full_like(point,-1.55),point)
        plant = foe & rune & (d>6.) & (d<13.) & (resource>.30) & (yaw.abs()<.45) & ~hurt
        if hillside:
            # Elevation is the measured direction to the opponent's feet.
            # On a downhill shot the ground can drop faster than a rune
            # cast with the old flat-floor label. Aim along the observed
            # grade from eye height and leave margin below the far edge.
            slope = torch.atan2(point*altitude.sin()-1.67,point*altitude.cos())
            plant &= (d<12.25) & (altitude.abs()<.31)
        aim = foe & placing
        launch = aim & ((yaw.abs()<.16) & ((pitch-slope).abs()<.107) | (hold<.79))
        useful(3,plant,3.1+.8*focus)
        useful(4,launch,7.5+.8*focus)
        useful(7,aim & ~launch,6.4+.8*focus)
        # A rune beyond blast reach may remain in the world for a long
        # time. Line up a detonation while it arms, then give ordinary fire
        # back to the combat controls if no target is in the blast.
        sight = foe & mark & ~armed & (radius<15.8) & (gap<3.96) & (d>3.25)
        trigger = foe & armed & (radius<15.8) & (gap<3.96)
        if practice!="original":
            # Arming can finish while the caster is still turning. Hold the
            # aim through a rejected attempt instead of firing across it.
            aim_error = torch.hypot(bearing,elevation-pitch)
            tolerance = (.64/(radius+1.)).clamp(.04,.155)
            keep_aim = trigger & both & (rejected[2] | (aim_error>tolerance))
            if practice in ("patient","reset","flank","commit"):
                # An actor can make a legal first attempt near alignment.
                # A rejected cast needs another look before retrying.
                keep_aim = trigger & both & rejected[2]
                if practice=="patient":
                    keep_aim |= trigger & both & (aim_error>.37)
                if practice=="commit":
                    # The native action tests a 0.95 m cylinder. Teach
                    # alignment in metres at the rune, with a margin.
                    keep_aim |= trigger & both & (aim_error*radius>.78)
            if ignition:
                error_m=aim_error*torch.sqrt(radius.square()+1.41**2)
                keep_aim=trigger & both & (rejected[2] | (error_m>(.81 if practice=="fuse" else 1.25)))
            sight |= keep_aim
            trigger &= ~keep_aim
        useful(2,trigger,9.1-.18*gap)
        useful(9,sight,6.1+.35*focus)
        forward = torch.where(sight,0.,forward)
        raise_by = torch.where(plant | aim,slope-pitch,raise_by)
        turn = torch.where(trigger | sight,bearing,turn)
        raise_by = torch.where(trigger | sight,elevation-pitch,raise_by)
    if role==5:
        useful(0,foe & (d<3.6) & (resource>.19),5.1+.4*focus)
        useful(1,ally & (d<7.7) & (other<.88) & (hp>.45) & ((d>2.7) | busy),4.+urgent)
        useful(2,(ally|self) & (d<2.96) & (other<.91),8.2+urgent)
        # Earn a healing charge through an aimed Judgment and a melee hit.
        # The second attack has its own cooldown and may be interrupted.
        ready = foe & secondary & (d<9.6) & (resource>.16) & ~second_failed
        align = (yaw.abs()<.23) & ((pitch-altitude).abs()<.29)
        useful(8,ready & align,6.9+.6*focus)
        useful(10,foe & primary & (d<2.35) & (cooldown>.57) & (yaw.abs()<.82),7.4+.5*focus)
        raise_by = torch.where(ready,altitude-pitch-.10,raise_by)
    if role==6:
        # A rear approach makes a quiet opener more valuable than revealing
        # ourselves early with poison. Prefer an earned reset in a crowd.
        enter = foe & sneak & ~sneaking & ~fighting & (d>1.2) & (facing>-.3) & (d<19.)
        useful(0,foe & (d<3.) & ~sneaking & ~enter,3.8+.4*focus)
        close = foe & (d>2.42) & (d<5.15) & ~sneaking & lb & (resource>.33)
        flank = close & (facing<-.75) & (foes<2)
        useful(9,flank,6.8+.7*focus)
        useful(1,close & ~flank,6.5+.5*focus)
        forward = torch.where(flank,.22,forward)
        lateral = torch.where(flank,1.86,lateral)
        useful(2,foe & sneaking & (facing>-.24) & (d<2.16) & ~disabled,7.2+.2*focus)
        useful(5,enter,6.+.5*focus)
        useful(6,foe & vanish & (hp<.82) & (d<8.),8.+.2*focus)
        if practice!="original":
            # Protect an approach from an accidental sprint. A blade has
            # to start its windup before two closing actors pass each other.
            opening = foe & sneaking & (d<7.) & focus & ground & ~hurt
            windup_range = 4.03 if practice in ("ambush","reset") else 3.67
            strike = opening & (d<windup_range) & (yaw.abs()<.69) & primary
            preserve_sap = (practice in ("patient","reset")) & both & (facing>-.33) & ~disabled
            strike &= ~preserve_sap
            approach = opening & ~strike & primary & (d>2.24)
            approach |= opening & primary & preserve_sap & (d>2.)
            useful(10,strike,6.45+.25*focus)
            useful(9,approach,6.15+.25*focus)
            forward = torch.where(approach,1.47*yaw.cos(),forward)
            lateral = torch.where(approach,1.47*yaw.sin(),lateral)
    # Signed physical rates. No target-bearing correction is run at inference.
    rates = torch.stack((turn,raise_by),-1)*1.38
    return x,torch.cat((scores,torch.atanh(rates.clamp(-.94,.94)),torch.stack((forward,lateral),-1)),-1)
