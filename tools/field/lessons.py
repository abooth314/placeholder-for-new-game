"""Randomized, observation-only imitation lessons. These labels never run in the game."""
import math
import torch
from skill_lessons import skill

TURN = math.pi * 1.5
REACH = (2.8, 24., 15., 22., 0., 2.52, 2.38)
JUMP, SPRINT, GUARD, USE, RELEASE, MOUNT, PRIMARY, SECONDARY, QUICK, RB, LB, BOTH, DISMOUNT, ROUTE = range(14)
HEAL, WARD, RUNE, SNEAK, VANISH, BOMBARD, THRUST = range(14, 21)


def stack(*args):
    return torch.stack(args, -1).float()


def soft_control(rate):
    return torch.atanh((rate / TURN).clamp(-.94, .94))


def footing(n, role, device):
    """Draw independent blocked walks, including retries and fresh samples.

    Each row describes a single candidate relative to the previous view.
    The readout ranks all eight directions with shared weights. On subsequent
    decisions the input direction has already accounted for the turn rate.
    """
    r=torch.rand(24,n,device=device)
    angle=2*math.pi*r[0]
    x,y=angle.cos(),angle.sin()
    side=torch.where(r[1]<.5,-1.,1.)
    known=(r[2]>.46).float()
    short=known*(r[3]>.34)
    long=short*(r[4]>.42)
    left,right=known*(r[5]>.45),known*(r[6]>.45)
    retry=(r[7]>.52).float()
    failed=(r[8]>.56).float()
    ground=(r[9]>.2).float()
    mounted=(r[10]<.44).float()
    wet=(r[11]>.81).float()
    ready=(r[12]>.48).float()
    jump=(r[13]>.43).float()
    start=known
    late=torch.maximum(known,(r[14]<.42).float())
    missing=(r[15]>.68).float()
    travel=(r[16]>.29).float()
    u,v=(r[17:19]-.5)*4.
    bids=(r[19:24]-.5)*7.
    dot=(x*u+y*v)/(u.square()+v.square()).sqrt().clamp(min=.001)
    positive=dot.clamp(min=0.)
    features=stack(x,y,side,known,short,long,left,right,
                   dot,positive,side*y,retry,failed,ground,mounted,wet,
                   ready,jump,start,late,x*retry,side*y*retry,short*dot,long*dot,
                   jump*start,jump*wet,jump*long,mounted*retry,ready*failed,ready*known,missing,travel,
                   u,v,*bids,torch.ones_like(x))
    query=1.6*ready+.19*ready*failed-1.8*ready*known-.8
    # Enough room to leave the obstacle matters more than going straight.
    # Leave a small bid for retreat if all local tests fail at a ledge.
    score=.55+2.6*short+1.8*long+.19*(left+right)+.72*side*y-.15*x-.32*x*retry-1.3*positive+.19*long*dot
    leap=1.9*jump*start-1.31*jump*long-1.26*jump*wet-.87
    dismount=1.72*mounted*retry-.82
    return features,stack(query,score,1.45*x-u,1.45*y-v,leap-bids[0],-.94-bids[1],
                          -.85-bids[2],dismount-bids[3],-.89-bids[4])


def detour(n, role, device):
    """Reaction to a failed walking attempt on a long deployment.

    Vary the current signed stick and raw button bids independently. The
    target is a correction to that particular command. The availability of
    a terrain reply and the evidence of a ledge are separate observations.
    """
    r=torch.rand(25,n,device=device)
    move=(r[:2]-.5)*3.
    bids=(r[2:7]-.5)*5.
    ready=(r[7]>.52).float()
    side=torch.where(r[8]>.5,1.,-1.)
    first=(r[9]>.57).float()
    late=(r[10]<.5).float()
    start=(r[10]>.75).float()
    mounted=(r[11]>.75).float()
    wet=(r[12]<.21).float()
    ground=(r[13]>.2).float()
    jumping=(r[14]>.55).float()
    clear=(r[15]>.56).float()
    support=(r[16]>.4).float()
    lost=(r[17]>.79).float()
    failed=(r[18]>.5).float()
    travel=(r[19]>.3).float()
    near=r[20]
    x,y=r[21]*2-1,r[22]*2-1
    stranded=(r[23]>.77).float()
    features=stack(*move,*bids,ready,side,first,late,start,mounted,wet,ground,jumping,
                   clear,support,lost,failed,travel,near,x,y,
                   side*first,side*late,side*wet,side*lost,side*clear,side*failed,side*travel,side*near,
                   jumping*start,jumping*clear,jumping*wet,jumping*lost,mounted*first,ground*lost,wet*late,clear*late,
                   ready*start,ready*lost,ready*clear,ready*wet,ready*failed,travel*failed,stranded,
                   torch.ones_like(side))
    forward=.08+.47*late+.15*clear-.48*lost-.26*start-.13*wet
    lateral=side*(1.28-.39*late+.17*lost+.16*wet)
    jump=1.6*jumping*start-.52*jumping*clear-1.1*jumping*lost-.8
    dismount=mounted*(1.65-first)-.91
    query=ready*(1.1+.29*start+.35*failed-.82*lost-.7*clear)-.67
    return features,stack(forward-move[0],lateral-move[1],jump-bids[0],-.89-bids[1],
                          -.88-bids[2],dismount-bids[3],-.78-bids[4],query)


def departure(n, role, device):
    """A staged departure on a random heading, with variable road depth."""
    a=torch.rand(11,n,device=device)
    opened=(a[0]<.58).float()
    depth=torch.where(a[1]<.72,70*a[2]-35,150*a[2]-50)
    side=torch.where(a[3]<.8,10*a[4]-5,72*a[4]-36)
    yaw=(a[5]*2-1)*math.pi
    pitch=(a[6]*2-1)*1.44
    stamina=a[7]
    mounted=(a[8]<.11).float()
    waiting=(a[9]<.14).float()
    crowd=a[10]
    c=yaw.cos()
    s=yaw.sin()
    z=(depth/32).clamp(-1,1)
    edge=(side/8).clamp(-1,1)
    margin=(-depth/8).clamp(0,1)
    lateral=(side/5).clamp(-1,1)
    outer=(edge-lateral*.625)*2
    wide=((side.abs()-6)/12).clamp(0,1)
    # Stop behind a closed gate. Move through an open gate with enough
    # clearance for the rows behind. Preserve lateral separation in the lane.
    x=stack(opened,z,edge,opened*z,yaw/math.pi,s,c,pitch,stamina,mounted,waiting,crowd,
            margin,margin*c,margin*s,opened*c,opened*s,opened*margin,
            opened*margin*c,opened*margin*s,outer,outer*c,outer*s,wide,
            wide*c,wide*s,opened*wide,opened*wide*c,opened*wide*s,
            edge.abs(),z.abs(),(depth.abs()/6).clamp(0,1))
    forward=torch.where(opened>0,1.15,1.1*((-depth-2.4)/4.2).clamp(0,1))
    sideways=-((side-side.clamp(-4.4,4.4))*.36).clamp(-1.,1.)
    use_road=(opened>0) & (side.abs()>13.) & (depth<7.)
    # In the side yard the contact must request a real route. Never
    # substitute an unrestricted target position for an admitted path.
    move=(~use_road).float()
    priority=((18.-depth)/15.).clamp(-1.6,1.5)
    turn=(.7*yaw).clamp(-1.6,1.6)
    run=torch.where((opened>0) & (stamina>.25) & ~use_road,1.,-1.)
    road=torch.where(use_road,1.,-1.)
    # Include releases as well as approaches. A unit already clear of the
    # entrance is free to choose combat or a more distant objective.
    travel=torch.where(depth<20.,1.,-1.)
    y=stack(priority,travel,turn,-pitch*.7,
            (forward*c-sideways*s)*move,(forward*s+sideways*c)*move,run,road)
    return x,y


def consult(n, role, device):
    """A pilot can request a fresh roll call while fighting or riding."""
    a=torch.rand(16,n,device=device)
    opened=(a[1]>.17).float()
    answered=(a[2]>.35).float()
    age=answered*a[3]
    alarm=(a[4]>.65).float()
    current=(a[5]>.32).float()
    near=(a[6]>.72).float()
    danger=torch.where(a[8]<.56,0.,a[9])
    hard=(danger>2/3).float()
    mounted=(a[13]>.5).float()
    failed=(a[14]>.94).float()
    inputs=stack(.5+.5*a[0],opened,answered,age,alarm,current,near,answered*a[7],
                 danger,hard,a[10],a[11],a[12],mounted,failed,torch.ones_like(age))
    benefit=.7+age*.53+.14*alarm+.09*failed-.21*danger-.15*current-.96*hard-.98*(1-opened)
    return inputs,stack(benefit)


def balance(n, role, device):
    """Rank public destinations from answered, volunteered intentions."""
    a=torch.rand(23,n,device=device)
    first=(a[0]<.22).float()
    last=(a[0]>.81).float()
    side=(2*a[1]-1)*(1-last)
    x=2*a[2]-1
    peers=torch.floor(1+a[3]*19)
    before=torch.floor((peers+1)*a[4])
    count=torch.minimum(peers,torch.floor(9*a[5].square()))
    ahead=torch.minimum(before,torch.floor(a[6]*(count+1)))
    empty=(count==0).float()
    pair=(count>=2).float()
    excess=((count-3)/3).clamp(0,1.5)
    junior=((ahead-2)/3).clamp(0,1.5)
    lead=(before==0).float()
    second=((before==1)&(peers>=9)).float()
    support=(a[7]*count>.38).float()
    same=(a[8]*count>.8).float()
    own=(a[9]<.34).float()
    contested=(a[10]<.27).float()
    opened=torch.where(contested>0,(a[11]>.5).float(),1-own)
    alarm=(a[12]<.17).float()
    d=torch.where(a[13]<.33,a[14]*22,a[14]*760)
    near=80/(80+d)
    close=(d<18).float()
    current=(a[15]<.46).float()
    quiet=own*(1-contested)*(1-alarm)
    hard=(a[16]>.75).float()
    threat=torch.where(hard>0,(2+a[17])/3,torch.where(a[18]<.65,0.,a[17]*2/3))
    at=(d<5).float()
    use=opened*(d<2+a[19]*5).float()
    wait=(a[20]<.13).float()
    failed=(a[20]>.95).float()
    inputs=stack(first,last,side,side.abs(),x,first*x,first*lead,first*second,
                 empty,pair,excess,junior,lead,second,support,same,
                 own,opened,contested,alarm,near,close,current,quiet,
                 quiet*pair,quiet*current,current*excess,current*junior,first*empty,first*pair,first*quiet,first*current,
                 same*pair,empty*side.abs(),opened*support,alarm*empty,alarm*near,hard,hard*close,threat,
                 at,at*quiet,close*support,at*opened,use,wait,failed,torch.ones_like(x))
    # Preserve a small first watch, avoid repeatedly peeling off defenders
    # who have arrived, and let later volunteers rotate out of crowded posts.
    watch=first*(8*x+.8+9.8*lead+7.5*second+2.2*empty-.85*pair+1.45*current)
    crowd=-2.1*excess-3.3*junior-quiet*(pair*2.3-.8*current)-.45*same*pair
    reinforce=1.45*side-.35*side.abs()+.52*current+.65*alarm*near+.65*opened*support
    score=watch+crowd+reinforce
    travel=.4-.25*threat-.95*hard*close+.74*use
    follow=.18-2.6*at*quiet-.46*at*opened
    mount=.2-1.9*close-.7*hard
    return inputs,stack(score/12,travel,follow,mount)


def dispatch(n, role, device):
    """Public control posts on variable maps. Labels only exist during training."""
    a=torch.rand(23,n,device=device)
    first=(a[0]<.22).float()
    last=(a[0]>.81).float()
    depth=(1-first-last)*a[1]+last
    side=(2*a[2]-1)*(1-last)
    x=2*a[3]-1
    y=2*a[4]-1
    d=torch.where(a[5]<.28,a[6]*22,a[6]*760)
    distance=d/500
    near=80/(80+d)
    close=(d<18).float()
    own=(a[7]<.34).float()
    enemy=(a[7]>.68).float()
    contested=(a[8]<.32).float()
    opened=torch.where(contested>0,(a[9]<.46).float(),1-own)
    use=opened*(d<2+a[10]*5).float()
    occupied=(a[11]<.13).float()
    alarm=(a[12]<.16).float()
    current=(a[13]<.43).float()
    closest=torch.where(a[14]<.46,32*a[15],200*a[15])
    threat=(1-closest/30).clamp(0,1)
    allies=a[16]
    foes=a[17]
    hp=a[18]
    mounted=(a[19]<.53).float()
    wait=(a[20]<.18).float()
    failed=(a[20]>.94).float()
    baseline=36*a[21]-14
    hard=(closest<10).float()
    far=(d>32).float()
    inputs=stack(baseline/12,depth,first,last,side,side*side,x,y,
                 x*x,y*y,first*x,side*y,last*x,depth*depth,distance,near,
                 close,use,own,enemy,contested,opened,occupied,alarm,
                 current,threat,allies,foes,hp,mounted,wait,failed,
                 first*side,first*side*side,first*side*y,opened*current,alarm*near,alarm*close,own*contested,opened*contested,
                 own*current,current*close,own*near,near*opened,near*contested,occupied*current,enemy*current,first*own,
                 first*opened,failed*current,wait*current,threat*close,threat*use,hard,hard*use,hard*close,
                 far,far*threat,far*current,far*wait,far*opened,near*current,current*contested,torch.ones_like(x))
    # Divide the first push between a small home guard and rotating
    # groups on both flanks. Preserve a trip during pathfinding, then
    # move reinforcements off a secured post or answer a local warning.
    flank=2.2*(2*side*y-side*side)-2.2*(depth-.53).square()-4.2*last
    assignment=torch.where(first>0,-6.7-8*x,flank)
    retain=current*(2.65+wait*1.9+near*.92-failed*5.6)
    respond=alarm*(near*6+close)+contested*(near*1.3+opened*2.6+own*2)
    ease=3.1*own+1.8*(1-opened)-1.5*first*own+occupied*.95
    priority=6.1+assignment+retain+respond-ease-distance*.8+near*1.7+use*3.6
    # A live close fight can interrupt a trip. Starting a channel is a
    # separate decision from picking and traveling toward the post.
    travel=1.15+current*.45+use*1.3-threat*2-hard*.9+far*.2+hard*use*.6
    channel=use*1.7-.75-occupied*.85
    route=far*.52+.17-close*.46
    return inputs,stack((priority-baseline)/12,travel,channel,route)


def signals(n, role, device):
    r = torch.rand(24, n, device=device)
    cue = (r[0] * 3).long().float() - 1
    foe = (r[1] * 5).floor()
    ally = (r[2] * 4).floor()
    return r, cue, foe, ally


def rank(n, role, device):
    # One utility function for every original slot. None always scores zero.
    a, cue, foes, allies = signals(n, role, device)
    b = torch.rand(12,n,device=device)
    kind = (a[3] * 10).long()
    actor, site, gate, supply, other = kind < 5, kind == 5, kind == 6, kind == 7, kind == 8
    hostile = a[4] < .43
    friend = a[4] > .56
    hp = torch.where(b[0]<.39,1.,a[5])
    d = 0.4 + a[6] ** 1.5 * torch.where(b[1]<.56, 28., 85.)
    ready, contested, occupied, use, current = a[7] > .15, a[8] < .4, a[9] < .15, a[10] < .1, a[11] < .18
    own = torch.where(b[2]<.42,1.,a[12])
    healer = (a[13] < .92) & (role == 2)
    east = 2*a[14]-1
    carry = (a[15] < .1) & ~actor
    known = (a[16] < .9) | actor
    ready, contested, use = ready & ~actor, contested & ~actor, use & ~actor
    foes=foes*~actor
    cue=torch.where(b[3]<.8,0.,cue)
    bow, staff, mage = actor & (b[4]<.19), actor & (b[4]>=.19) & (b[4]<.37), actor & (b[4]>=.37) & (b[4]<.56)
    capacity = torch.where(bow | staff | mage, 62+28*b[5],80+65*b[5])*actor
    capacity = torch.where(actor & (b[6]<.1),1200.,capacity)
    reach = torch.where(bow,24.,torch.where(staff,15.,torch.where(mage,22.,2.4+.4*b[7])))*actor
    guarding = actor & (b[8]<.12)
    protected = actor & (b[9]<.08)
    threatening = actor & (b[10]<.28)
    distance = (d/32).clamp(max=3)
    x = stack(actor, hostile, friend, hp, distance, d/(d+5), (d / REACH[role]).clamp(max=3),
              site, gate, supply, other, ready, contested, occupied, use, current, allies/4, foes/4,
              own, healer, cue, east, carry, known, (capacity/140).clamp(max=1.5), reach/24, bow, mage, staff,
              guarding, protected, threatening)
    # Prefer enemies within a few strides. When several are within
    # reach, concentrate fire on wounded or vulnerable opponents.
    pressure = (allies>=2) | threatening
    threat = (.53*bow + .38*mage + .23*staff)*pressure + .25*threatening
    residual = (capacity*hp/110).clamp(max=1.)
    exposed = 2.7*(1-hp) + .66*(1-residual)*pressure - .86*guarding - .7*protected
    ranged = role in (1,2,3)
    beyond = ((d-REACH[role]).clamp(min=0)/5).clamp(max=1.7)
    cost = (3.4*distance+.8*beyond+1.9*d/(d+5)) if ranged else (4.*distance+2.1*beyond+3.*d/(d+5))
    if role in (1,3):
        # A ranged ally can reach the enemy back line without walking
        # through the opposing melee screen.
        threat = threat + (2.6*bow + 1.35*mage + 1.05*staff)*pressure
    focus = 10 + threat + exposed + .36*current - cost
    focus = torch.where(hostile & actor, focus.clamp(min=1), -5.)
    focus = torch.where(friend & actor & (hp < .92) & healer,
                        18-3.5*distance + (1-hp)*8 + .6*current, focus)
    # A site under attack outranks a free site. Nearby defenders reduce
    # priority unless attackers already match or outnumber those defenders.
    pressure = (foes - allies).clamp(-3, 3)
    alloc = 5.5 + 3.*contested + 1.4*pressure - 1.2*distance - .7*allies + .35*current
    goal = torch.where(site & ready & (~friend | contested), alloc.clamp(min=.8), -3.)
    exit_score = 3.5 - .85*distance + 5.5*cue*east + 5*current
    goal = torch.where(gate & ready, exit_score, goal)
    goal = torch.where(supply & ready & ~occupied & (own < .45), 4.5-distance, goal)
    goal = torch.where(other & ready & ~occupied & ~friend, 3.5-distance, goal)
    return x, stack(focus, goal)


def track(n, role, device, *, bow="original"):
    # Input is current local polar position, observed velocity and physical
    # facing. The intercept solver is used to produce training labels only.
    r = torch.rand(16, n, device=device)
    reach = REACH[role]
    short = role in (0, 5, 6)
    distance = .9 + (r[0] ** 1.3) * (max(10., reach * 1.5))
    if role==1 and bow!="original":
        distance=.9+(r[0]**1.18)*54.
    bearing = (2*r[1]-1) * torch.where(r[2] < .21, math.pi, torch.where(r[2]<.54, .55, .17))
    elevation = (2*r[3]-1) * torch.where(r[4]<.28, .48, .06)
    pitch = elevation + (2*r[5]-1)*torch.where(r[6]<.34, 1.35, .19)
    pitch = pitch.clamp(-1.45, 1.45)
    speed = torch.where(r[7]<.3, 0., torch.where(r[7]<.9, 4., 7.))
    vf, vr = (2*r[8]-1)*speed, (2*r[9]-1)*speed
    vu = (2*r[10]-1)*torch.where(r[11]<.8, 0., 3.)
    h = distance * elevation.tan()
    norm = (distance.square()+h.square()).sqrt()
    x = stack(bearing, bearing.sin(), bearing.cos(), elevation, pitch, norm/24., 1/(1+norm),
              vf/8, vr/8, vu/8, pitch.sin(), pitch.cos())
    # The launch position is body-relative. Include the travel during one
    # tracking update, and refine time of flight for a departing target.
    f, s = distance*bearing.cos(), distance*bearing.sin()
    t = torch.zeros_like(f)
    if not short:
        t = norm/38.
        for _ in range(3):
            t = torch.sqrt((f+vf*t)**2 + (s+vr*t)**2 + (h+vu*t)**2) / 38.
        t = t + .060
    elif short:
        t = t + .065
    f, s = f+vf*t, s+vr*t
    horizontal = torch.hypot(f, s).clamp(min=.2)
    rise = h + vu*t - (.10 if short else .26)
    yaw = torch.atan2(s, f)
    if role == 1:
        drop = (4 * .0162 / 24.) * horizontal.square()
        high = torch.sqrt((horizontal.square() - 4*drop*(rise+drop)).clamp(min=0.))
        aim_pitch = torch.atan2(2*(rise+drop), horizontal+high)
    else:
        aim_pitch = torch.atan2(rise, horizontal)
    # At the antipode either turn exposes the same target. Pick the side
    # of the observed contact to avoid fitting a noisy discontinuity.
    yaw = torch.where(bearing.abs() > 2.45, bearing, yaw)
    return x, stack(soft_control(yaw*8.2), soft_control((aim_pitch-pitch)*8.2))


def plan(n, role, device, formation=False):
    a, cue, foes, allies = signals(n, role, device)
    contact = a[3] > .27
    patient = contact & (a[4] > .68) & (role==2)
    distance = a[5]**1.4*42*contact
    goal = a[6] > .35
    site = goal & (a[7] < .41)
    gate = goal & (a[7] > .50)
    contested, current = site & (a[8] < .52), goal & (a[9] < .54)
    # Densely sample the last metres. A run can spend more consecutive
    # decisions here than on its entire approach.
    gd = a[10]**2 * torch.where(a[21] < .45, 4., 58.) * goal
    use = goal & (gd < (1.35+1.1*a[22])) & (a[23] > .12)
    mounted = a[11] < .12
    casting = ~mounted & (a[11] < .17)
    low = a[12]
    hurt = a[13] < .25
    alert = a[14]
    foes = torch.maximum(foes, (contact & ~patient).float())
    allies = torch.maximum(allies, patient.float())
    support = allies > foes
    hp = a[17]*contact
    ratio = (distance/REACH[role]).clamp(max=4.)
    b=torch.rand(22,n,device=device)
    armed = contact & (b[0]>.15)
    hostile = contact & ~patient
    near_d = torch.where(hostile,torch.minimum(distance,torch.where(foes>1,24*b[1],60.)),
                         torch.where(foes>0,32*b[1],60.))
    near = (near_d/32).clamp(max=1.)
    allies_at = torch.minimum(allies,(b[2]*(allies+1)).floor())*goal
    foes_at = torch.minimum(foes,(b[3]*(foes+1)).floor())*goal
    own_site = site & contested & (b[4]<.55)
    enemy_site = site & ~own_site & (b[4]>.68)
    progress = contested*b[5]
    enemy_reach = torch.where(b[6]<.4,15.+9*b[7],1.6+b[7])*armed
    attacking = hostile & armed & (b[8]<.31)
    speed = contact*torch.where(b[9]<.42,0.,b[10])
    danger = near_d<8
    nearby_foes = torch.minimum(foes,(b[11]*foes).floor()+1)*danger
    nearby_friends = torch.minimum(allies,(b[12]*(allies+1)).floor())
    gap = torch.sqrt((gd**2+distance**2-2*gd*distance*(2*b[13]-1)).clamp(min=0.))*contact*goal
    combat = hurt | (b[14]<.54)
    their_combat = contact & ((b[15]<.6) | attacking)
    evidence = b[16]<.52
    if formation:
        # Include sparse one-against-one and full-team conditions with
        # internally consistent observations near an objective. The original
        # independent sampler still supplies off-distribution combinations.
        site = site | (goal & ~gate & (b[17]<.85))
        single = hostile & (b[18]<.37)
        crowded = (b[18]>.77) & contact
        foes = torch.where(single,1.,torch.where(crowded,4.,foes))
        allies = torch.where(single,0.,torch.where(crowded,4.,allies))
        near_d = torch.where(single,distance,near_d)
        threat = near_d<8
        near = (near_d/32).clamp(max=1.)
        support = allies>foes
        # The normalized group counts saturate at four observed actors.
        allies_at = torch.minimum(allies,(b[2]*(allies+1)).floor())*goal
        foes_at = torch.minimum(foes,(b[3]*(foes+1)).floor())*goal
        foes_at = torch.where(single,(gap<10).float()*goal,foes_at)
        nearby_foes = torch.minimum(foes,(b[11]*foes).floor()+1)*threat
        nearby_friends = torch.minimum(allies,(b[12]*(allies+1)).floor())
        quiet = single & (b[19]<.48)
        enemy_reach = torch.where(quiet,0.,enemy_reach)
        attacking &= ~quiet
        hurt &= ~quiet
        speed = torch.where(quiet & (b[20]<.75),0.,speed)
        hp = torch.where((b[21]<.48) & contact,1.,hp)
    x = stack(contact, ratio, distance/32, patient, hp, goal, site, gate, contested, gd/(gd+2),
              current, use, low, foes/4, allies/4, mounted, casting, hurt, alert, support,
              near,allies_at/4,foes_at/4,own_site,enemy_site,progress,enemy_reach/24,attacking,speed,
              nearby_foes/4,nearby_friends/4,(gap/32).clamp(max=1.),combat,their_combat,evidence,
              (gd/32).clamp(max=1.))
    # Rejoin an assigned public route, otherwise engage a local threat.
    # Once inside the gate's arrival area, keep pursuing a reacquired
    # opponent. Triage a visible wounded teammate before taking an exit.
    way = (current & (gd>1.23) & (distance>3.3)) | ((ratio>1.22) & (distance>12) & ~hurt & (gd>1.23))
    # An open post is valuable, but running six people past an opposing
    # line to channel leaves everyone defenseless. Clear the approach,
    # triage, and then resume the capture. Retain the opportunity to stop
    # an unguarded assault before its timer completes.
    defender = contested & own_site & (foes <= 1) & ~patient & ~hurt & ~attacking
    finish = use & ~patient & ~hurt & ~attacking & ~danger & (allies_at<=1)
    approach = (near_d>29.) & (gd<10.) & ~patient & ~hurt
    # When another pair can pin the last defender, send someone to use
    # the site instead of waiting to finish every opponent first.
    passive = ~armed & ~attacking & ~patient & ~hurt
    relief = ((foes<=1) & (allies>=2) & ~patient & ~hurt & ~attacking &
              ((near_d>10.) | (gap>13.) | passive))
    distant = (near_d>16.) & (gap>16.) & (gd<near_d*.74) & (allies_at<=1) & ~patient
    take_site = site & (defender | finish | approach | relief | distant | (passive & (foes<=1)))
    travel = goal & (~contact | take_site | (~site & way & ~patient))
    fight = contact & ~travel
    return x, torch.where(travel, 2, torch.where(fight, 1, 0)).long()


def travel(n, role, device):
    a, cue, foes, allies = signals(n, role, device)
    present = a[3] > .12
    d = present*(a[4]**2*torch.where(a[20]<.38, 4., 61.))
    bearing = (a[5]*2-1)*math.pi
    pitch = (a[6]*2-1)*1.44
    radius = torch.where(a[7]<.3,1.5,torch.where(a[7]<.7,2.,.8+2.*a[22]))
    usable = present & (d <= radius) & (a[21]>.1)
    mounted = a[8] < .26
    cast = (a[8] >= .26) & (a[8] < .45)
    available = ~cast & ~mounted & (a[9]<.78)
    speed = torch.where(a[10]<.50, 0., a[11]*8)
    stamina = a[12]
    failed = a[13]<.07
    pending = a[14]<.1
    obstruction = a[15]<.11
    retry = a[16]<.12
    hidden = ~present & (a[17]<.45)
    memory = (2*a[18]-1)*math.pi*hidden
    heard = ~present & (a[23]<.56)
    clue = hidden | heard
    c = torch.rand(4,n,device=device)
    far = 38*c[0]**2*clue
    turn = torch.where(heard,(2*c[1]-1)*math.pi,memory)
    age = c[2]*clue
    near_enemy = a[19]<.11
    b = torch.rand(7,n,device=device)
    probed = present & (b[0]<.28)
    route = probed * (d + 26*b[1]**2)
    detour = probed & (b[1]>.36)
    no_path = present & ~probed & (b[2]<.045)
    missing = (b[3]<.075)
    exposed = (b[4]<.11)
    x = stack(present, d/32, 1/(1+d), bearing*present, bearing.sin()*present, bearing.cos()*present, pitch,
              usable, mounted, cast, available, speed/8, stamina, failed, pending, obstruction, retry, hidden, memory,
              near_enemy, route/48, detour, no_path, missing, exposed, (d/radius).clamp(max=2.),
              clue,far/32,turn,age,heard,heard*c[3])
    y = torch.zeros((n,25),device=device)
    dismount = mounted & present & (d<3.65)
    prepare = present & available & ((d>29.8) | ((route>33) & detour & (d>13))) & ~near_enemy & ~no_path & ~exposed
    rest = (cast | prepare | dismount) & present
    interact = present & usable & (d < .81*radius) & ~rest & ~mounted
    walk = present & ~(rest|interact)
    y[:,0] = torch.where(present,soft_control(4.5*bearing)*walk,
                         torch.where(clue,soft_control(turn*4.1),.49))
    y[:,1] = soft_control(-4.*pitch)*~rest
    # FollowRoute uses native path planning. These are separate raw controls
    # for a rejected route. Idle latents keep mounting stationary.
    recover = (failed | no_path) & walk
    y[:,2] = .82 * recover * bearing.cos() * ~missing
    y[:,3] = .82 * recover * torch.where(missing | obstruction, 1., bearing.sin())
    # Close on a recent sighting or a sound. There is no aim target,
    # firing solution, hidden transform or authority to attack a sound.
    investigate = clue & (far>1.15) & ~missing
    pace = (1.-.35*age)*investigate
    y[:,2] += pace * turn.cos()
    y[:,3] += pace * turn.sin()
    pursue = investigate & (far>7.) & (turn.abs()<1.2) & (stamina>.33) & ~mounted
    y[:,4+MOUNT] = prepare & (speed<.28)
    y[:,4+DISMOUNT] = dismount
    # Use is a rising edge. Release a rejected press before trying again.
    y[:,4+USE] = interact & ~retry & (speed<.5)
    y[:,4+ROUTE] = walk
    y[:,4+SPRINT] = pursue | (walk & ~mounted & ((d>9) | (exposed & (d>4))) & (stamina>.38) & ~missing)
    y[:,4+JUMP] = recover & obstruction & ~pending & ~missing
    return x,y


def fight(n, role, device, *, bow="original"):
    a = torch.rand(56,n,device=device)
    reach = REACH[role]
    d = .25 + a[0]**1.45 * max(11.,reach*1.8)
    if role==1 and bow!="original":
        d=.25+a[0]**1.28*59.
    ratio = d/reach
    yaw = (a[1]*2-1) * torch.where(a[2]<.33,math.pi,.45)
    yspeed = (a[3]*2-1) * torch.where(a[4]<.67,.24,1.)
    pspeed = (a[5]*2-1) * torch.where(a[6]<.77,.2,1.)
    hp, stamina, resource = a[7], a[8], a[9]
    friend = (role==2) & (a[10]<.45)
    target_hp = torch.where(a[52]<.34,1.,a[11])
    preparing = a[12]<(.43 if role in (1,3) else .02)
    draw = preparing * a[13]*1.38
    if role==1 and bow!="original":
        # AutoDraw is elapsed seconds, clipped one tick after full draw.
        # Include the actual decision instants as well as interstitial time.
        draw=preparing*torch.where(a[53]<.62,((a[13]*6).floor()*3+2).clamp(max=13)/30,a[13]*13/30)
    mounted = a[14]<.08
    hurt = a[15]<.22
    attacking = a[16]<.29
    sneaking = a[17]<.36
    extra = a[18]<.32
    count, allies = (a[19]*4).floor(),(a[20]*4).floor()
    facing = torch.where(a[22]<.6,math.pi+(a[21]-.5)*.5,(a[21]*2-1)*math.pi)
    behind = facing.cos()
    flank = facing.sin()
    grounded = a[23]<.92
    warded = a[24] < .2
    velocity = a[25]*2-1
    danger = a[26] < .27
    cover = (a[27]<.22)
    left = cover * (2*a[28]-1)
    right = cover * (2*a[29]-1)
    here = cover * a[30]
    visible = a[31]<.09
    cleansable = (a[32]<.14)
    boosted = (a[33]<.12)
    sprinting = a[34]<.18
    in_combat = hurt | (a[35]<.5)
    rb = ~preparing & (a[36]<.42)
    lb = ~preparing & (a[37]<.45)
    both = ~preparing & (a[38]<.35)
    ready = ~preparing & (a[39]<.60)
    cooldown = torch.where(ready, 0., 1.2*a[40])
    enemy_cd = torch.where(a[41]<.5,0.,1.5*a[42])
    ranged = a[43]<.42
    enemy_reach = torch.where(ranged, 15.+a[44]*9, 2.38+a[44]*.42)
    guard = (a[45]<.17)
    closing = torch.where(a[46]<.4,0.,a[47]*2-1)
    nearest = torch.minimum(d,torch.where((count>1)|(friend & (count>0)), a[48]**1.35*22,64.))
    from_side = torch.where(nearest<d,(a[49]*2-1)*math.pi,yaw)
    nearest = torch.where(friend & (count==0),64.,nearest)
    can_sneak = (a[50]<.75) & (role==6)
    x = stack(ratio.clamp(max=5.), d/24, 1/(1+d), yaw.sin(), yaw.cos(), yspeed.abs(), pspeed.abs(),
              hp, stamina, resource, friend, target_hp, preparing, draw, mounted, hurt, attacking,
              sneaking, extra, count/4, allies/4, behind, flank, grounded, warded, velocity, danger, yaw,
              left, right, here, visible, cleansable, boosted, sprinting, in_combat,
              rb,lb,both,ready,cooldown,enemy_cd,enemy_reach/24,guard,closing,nearest.clamp(max=24)/24,
              from_side.sin(),can_sneak)
    z = torch.zeros((n,23),device=device)
    r = z[:,2:]
    melee = role in (0,5,6)
    lined = (yspeed.abs()<(.52 if melee else .17)) & (pspeed.abs()<(.62 if melee else .15))
    in_range = ratio < (1.03 if melee else .985)
    close = ratio < (.70 if melee else .25)
    attack = lined & in_range & ~mounted
    threatened = ~friend & (behind<-.53) & (d<enemy_reach+1.5) & (attacking | (enemy_cd<.34))
    strike = attack & ~preparing
    r[:,DISMOUNT] = mounted
    r[:,SPRINT] = (ratio>1.16) & (yaw.abs()<1.) & (stamina>.32) & ~mounted
    r[:,JUMP] = (ratio>1.2) & grounded & danger & (yaw.abs()>.9) & ~mounted
    if role==1:
        evade = lb & (nearest<3.8) & ~mounted & (stamina>.32)
        prime = rb & ~evade & (d>3.2) & (ratio<1.12) & (stamina>.25) & ~mounted
        r[:,PRIMARY] = (yspeed.abs()<.74) & (pspeed.abs()<.70) & (ratio<1.12) & ~mounted & ~preparing & ~prime & ~evade
        r[:,RELEASE] = preparing & (draw>.32) & attack
        r[:,RB] = prime
        r[:,LB] = evade
        r[:,BOTH] = both & ~in_combat & ~preparing & (d>24.) & ~sprinting
        if bow!="original":
            # The authored reach sets a reference point on an arc, not a
            # projectile despawn boundary. Teach an aligned release and
            # distinguish urgent close shots from a full-distance volley.
            limit,full,angle={"volley":(44.,.39,.16),"quick":(38.,.32,.20),
                              "steady":(49.,.39,.12),"near":(31.,.39,.16)}[bow]
            viable=(d<limit)&~mounted
            tolerance=torch.where(d<11.,.19,angle)
            charged=draw>torch.where(d<8.,.245,torch.where(d<18.,.32,full))
            r[:,PRIMARY]=viable & (yspeed.abs()<.76) & (pspeed.abs()<.72) & ~preparing & ~prime & ~evade
            r[:,RELEASE]=viable & preparing & charged & (yspeed.abs()<tolerance) & (pspeed.abs()<tolerance)
            r[:,SPRINT]=~viable & (yaw.abs()<1.) & (stamina>.32) & ~mounted & ~preparing
            r[:,BOTH]=both & ~in_combat & ~preparing & (d>limit) & ~sprinting
    if role==2:
        purge = both & friend & cleansable & attack
        prayer = lb & friend & (target_hp<.78) & attack & (allies>=1) & ~purge
        renew = rb & friend & (target_hp<.84) & attack & ~boosted & ~purge & ~prayer
        ward = (hurt | (threatened & (count>=1)) | (hp<.70)) & ~warded & ~mounted & (resource>.27)
        r[:,PRIMARY] = strike & ~friend & (resource>.13) & ((allies<2) | (hp<.55))
        r[:,HEAL] = strike & friend & ~renew & ~purge & ~prayer & (target_hp<.98)
        r[:,WARD] = ward
        r[:,RB] = renew
        r[:,LB] = prayer
        r[:,BOTH] = purge
    if role==3:
        freeze = rb & (nearest<3.65) & (resource>.22)
        charge = (d>6) & (resource>.44) & (target_hp>.32) & ((count>=2) | ranged) & ~hurt
        r[:,QUICK] = strike & ~charge & ~freeze
        r[:,PRIMARY] = ~preparing & charge & ~freeze & ~mounted & (ratio<1.08) & (yspeed.abs()<.65)
        r[:,RELEASE] = preparing & (draw>.83) & attack
        r[:,RUNE] = (count>=2) & hurt & (d<4) & strike & (resource>.6) & ~freeze & ~ready
        r[:,RB] = freeze
        r[:,LB] = lb & (hp<.45) & hurt & close & grounded
        r[:,BOTH] = both & (d<5.) & (resource>.27) & ~freeze & (count>=2)
    if melee:
        r[:,PRIMARY] = strike
        r[:,THRUST] = (ratio>1.01) & (ratio<1.15) & lined & (stamina>.30) & ~mounted
        if role==0:
            interrupt = rb & attacking & (d<2.68) & lined & (stamina>.20)
            r[:,PRIMARY] = strike & ~interrupt
            r[:,GUARD] = (stamina>.26) & ~interrupt & ((threatened & (d<3.6) & (cooldown>.28)) | (ranged & (d>3.8) & (d<15.) & attacking))
            r[:,RB] = interrupt
            r[:,BOTH] = both & (allies>=1) & in_combat & (stamina>.45) & ~interrupt
        if role==5:
            heal = both & (hp<.81) & (d<3.) & (resource>.17)
            fire = rb & (d<3.55) & (resource>.30) & ~mounted & ~heal
            r[:,PRIMARY] = strike & ~fire
            r[:,SECONDARY] = (d<9.7) & lined & (d>2.55) & (resource>.15) & ~mounted
            r[:,RB] = fire
            r[:,BOTH] = heal
        if role==6:
            enter = can_sneak & ~sneaking & ~in_combat & (d>1.8) & ~mounted & ~extra
            poison = rb & (d<2.7) & (resource>.25) & ~sneaking & ~enter & ~extra
            step = lb & (d>2.6) & (d<5.4) & lined & (resource>.41)
            sap = both & sneaking & (count>=2) & (d<2.15) & lined
            r[:,SNEAK] = enter
            r[:,VANISH] = extra & ~mounted & ~sneaking
            r[:,SPRINT] = (d>6) & in_combat & ~sneaking & ~extra & ~mounted
            r[:,PRIMARY] = strike & ~poison & ~sap & ~extra & ~enter
            r[:,RB] = poison
            r[:,LB] = step
            r[:,BOTH] = sap
    approach = (ratio>(.63 if melee else .91)) & ~mounted
    retreat = (nearest < 6.) & (hurt | in_combat) & ~mounted & (not melee) & ~preparing
    if role == 2:
        group = (allies>=2) & ~friend
        approach = approach & ~group
        retreat = retreat | (group & (nearest<15.) & ~mounted)
    if role in (1,3):
        retreat = retreat | ((nearest<8.5) & ((count>=2) | hurt | attacking) & ~mounted)
    run = approach.float()*1.62-retreat.float()*1.32
    z[:,0]=run*yaw.cos()
    z[:,1]=run*yaw.sin()
    # Move toward measured cover under pressure. Invalid offsets return -1.
    shield = ((right-left)*2).clamp(-1.,1.) * (torch.maximum(left,right)>here+.1)
    z[:,1] += shield*(hurt | attacking | visible) * ~mounted * (.25 if melee else .85)
    if not melee:
        z[:,0] -= .8 * visible * close * ~mounted * ~preparing
        z[:,1] -= (nearest<7)*from_side.sin()*(count>=2)*1.15
    return x,z


def survey(n, role, device):
    # Learned value of inspecting THIS visible subject instead of continuing
    # the regular probe policy. The unknown result is never an input. Roll an
    # independent illness, save opportunity and exposure to cover for each
    # lesson. Regression learns the expectation of the information benefit.
    a,_,foes,allies=signals(n,role,device)
    friend = a[3]<.53
    target_hp = .15 + .85*a[4]
    distance = 32*a[5]**1.55
    within = distance<=REACH[role]
    focused = a[6]<.32
    effects = a[7]*(a[8]<.4)
    cover = a[9]*(a[10]<.38)
    ready = a[11]<.68
    preparing = a[12]<.32
    busy = a[13]<.18
    hurt = a[14]<.25
    traveling = a[15]<.28
    hp = a[16]
    x=stack(friend,~friend,target_hp,distance/16,within,focused,effects,cover,
            ready,preparing,busy,foes/4,allies/4,hurt,traveling,hp)
    cost = .35 + .4*traveling + .24*(distance/16)
    treatable = (role==2) & friend & within & ready
    affected = a[17]<(.54-.25*target_hp)
    # A fresh negative observation greatly reduces the expected benefit
    # of asking about the same patient again.
    status = (treatable & affected)*(4.+.25*focused) - cost - 2.15*effects
    # Cover measurements help the focused combatant when threatened.
    exposed = a[18]<(.28+.28*preparing+.22*hurt)
    shelter = (focused & ~friend & exposed)*1.7 - cost - 1.6*cover
    return x,stack(status,shelter)


def probe(n, role, device):
    # Kind order is the native SenseKind order. A query costs a decision
    # opportunity. None is useful when a reply is pending or nothing is new.
    a,cue,foes,allies=signals(n,role,device)
    actor = a[3]<.57
    friendly = actor & (a[4]<.35) & (role==2)
    foe = actor & ~friendly
    gd = a[5]**1.6 * 55
    goal = a[6]<.58
    current = goal & (a[7]<.75)
    going = goal & (a[8]<.75)
    obstacle = a[9]<.27
    failed = a[10]<.10
    hurt = a[11]<.23
    preparing = actor & (a[12]<.34)
    terrain = a[13]<.89
    route = terrain & current & (a[14]<.9)
    view = terrain & (foe | (a[15]<.17))
    prior = (a[16]*6).floor()
    d = (a[17]**1.8)*49*actor
    target_hp = a[18]*actor
    hp,alert = a[19],a[20]
    x=stack(actor, friendly, d/32, target_hp, current, gd*goal/32, going, obstacle,
            failed, hurt, preparing, terrain, route, view, prior/5, foes/4, allies/4, hp, alert, goal)
    y=torch.zeros_like(prior,dtype=torch.long)
    y=torch.where(actor & (d<27) & (prior!=1), 1, y)
    y=torch.where(terrain & (obstacle | failed) & (prior!=3), 3, y)
    y=torch.where(view & (going | (foe & (d>12)) | hurt) & (prior!=5), 5, y)
    y=torch.where(route & going & (failed | (gd>14)) & (prior!=4), 4, y)
    y=torch.where(foe & (d<30) & (hurt | preparing | (foes>=2)) & (prior!=2), 2, y)
    y=torch.where(friendly & (target_hp<.8) & (prior!=1), 1, y)
    return x,y


def scan(n, role, device):
    a,cue,foes,allies=signals(n,role,device)
    focus = a[3]>.5
    d = (a[4]**2 * 78) * focus
    goal = a[5]>.55
    radius = a[6]
    new = (a[7]*5).floor()/5
    seen = (a[8]*6).floor()/6
    alert, hurt = a[9], a[10]<.22
    turn = a[11]*2-1
    cost = a[12]
    x = stack(focus, d/32, foes/4, allies/4, goal, radius, new, seen, alert, hurt, turn, cost)
    # Charge for searched footprint and widen after empty or stale replies.
    # All choices still require native line of sight and slot admission.
    tight = focus & (d<13) & ~hurt & (foes<3)
    mid = focus & (d<43)
    wide = (~focus & ((alert>.43) | goal | (new>0)) & (radius<.55)) | (focus & ~mid & (d<88.))
    widest = (~focus & ~wide) | (focus & (d>=88.))
    y = torch.where(tight,0,torch.where(mid,1,torch.where(widest,3,2)))
    return x,y.long()


def patrol(n, role, device, *, practice="screen"):
    """Compete for a guard, runner, intercept or escort assignment.

    A pilot learns a prior from its two independent life samples. A reply
    reveals how many teammates volunteered and which have arrived. The
    network can change its mind when the other end of a trip is uncovered.
    """
    r=torch.rand(24,n,device=device)
    cat=(5*r[0]).floor()
    home,away,take,escort,thief=[(cat==i).float() for i in range(5)]
    lost=((r[1]<.40)|(cat==4)).float()
    held=(((r[2]<.52)&(cat!=2))|(cat==3)).float()
    seen=(((lost>0)&(r[3]<.18))|(cat==4)).float()
    x,y=2*r[4]-1,2*r[5]-1
    hp=r[6]
    friends,foes=[(r[j]*5).floor()/4 for j in (7,8)]
    danger=(r[9]<.32).float()
    busy=(foes>friends).float()
    d=torch.where(cat==4,55.,680.)*r[10].square()
    distance=(d/500).clamp(max=1.6)
    near,far=(d<10).float(),(d>36).float()
    current=(r[11]<.25).float()
    reply=(r[12]<.72).float()
    peers=(9*r[13]).floor()+1
    earlier=(peers+1)*r[14]
    earlier=earlier.floor()
    claimed=(r[15]*(peers+1)).floor()*reply
    ahead=torch.minimum(claimed,earlier)*r[16]
    arrived=(r[17]*(claimed+1)).floor()
    rank=torch.where(reply>0,(earlier+.5)/(peers+1),(x+1)/2)
    load=claimed/10
    onpost=arrived/10
    stale=reply*r[18]
    u=stack(home,away,take,escort,thief, lost,held,seen,
            x,y,hp,friends,foes,danger,busy,current,
            distance,near,far,80/(80+d),rank,reply,reply*peers/10,stale,
            load,ahead.floor()/10,onpost,home*rank,away*rank,take*rank,escort*rank,
            home*lost,away*lost,take*lost,escort*lost,home*held,away*held,
            home*seen,away*seen,take*seen,escort*seen,home*distance,
            escort*distance,take*distance,home*load,home*onpost,home*current,
            escort*current,home*near,escort*near,take*near,thief*near,
            take*far,escort*far,thief*far,home*danger)
    hold,screen,pace={"screen":(.31,24.,7.),"wall":(.49,18.,10.),
                      "flank":(.18,22.,12.),"column":(.10,34.,16.),
                      "sentry":(.39,17.,6.),"rear":(.56,16.,5.),
                      "support":(.43,26.,6.),"runner":(.56,16.,5.),
                      "rally":(.39,17.,6.),"press":(.49,19.,6.),
                      "counter":(.56,16.,6.),"rescue":(.45,14.,8.),"sortie":(.34,18.,10.),
                      "cover":(.45,14.,8.),"relief":(.45,14.,8.)}[practice]
    # Expenses cancel the relay and common pointer distance penalties
    # only for the pilots whose contribution is worth the extra trip.
    goal=home*(27.+56*(hold-rank)+6*held-16*lost-23*seen-6*distance
               -10*load-8*onpost+5*current)
    goal+=away*(8*lost-12*seen-2*held+4*rank-7.)
    goal+=take*(2+7*rank+3*distance-3*lost-14*seen)
    goal+=escort*(screen+7*rank-14*lost-24*seen-6*distance+5*current)
    goal+=thief*24+1.4*current
    if practice in ("sentry","rear","support","runner","rally","press"):
        # Losing the flag should not empty the guard post. Even when
        # someone recovers it, an opponent can steal it again at once.
        # Keep some volunteers on the spot, reducing the bid as other
        # responders check in. Chase an actual sighting in preference.
        goal+=home*(14*lost+6*near-7*load+2*held-11*seen)
        goal+=escort*(-4*lost-3*held)+thief*8
    if practice in ("runner","rally","press"):
        # A short trip to an available flag can be worth leaving a post.
        # A long trip leaves the team exposed for much longer. Near a
        # dropped home flag, keep the recovery objective competitive.
        strength=52. if practice=="press" else 38.
        goal+=take*(strength*(1-distance)-22*lost-34*seen+8*near)
        if practice=="press":
            goal+=escort*(-5.-4*lost)+thief*10
    move=4*far+pace*take*far+6*escort*far+4*thief*far
    move+=2*current-9*danger-6*busy-11*near-4*home*danger
    if practice in ("runner","rally","press"):
        move+=4*take-2*take*far-3*take*near
    if practice in ("counter","rescue","sortie","cover","relief"):
        # The opposing socket and its flag share a position. Reaching
        # the former does not issue Use on the latter. With the home
        # flag missing, a counter-steal buys time for a recovery.
        # A carrier sighting or a short trip to a free flag should
        # outweigh a stale assignment to watch an empty socket.
        strength={"counter":34.,"rescue":37.,"sortie":40.,"cover":37.,"relief":37.}[practice]
        goal+=take*(strength*(1-distance)+41*near+13*lost-24*seen)
        goal+=home*(10*lost+6*near-7*load+3*held-12*seen)
        goal+=thief*19-escort*(3+4*lost+6*held)
        move+=take*(6+7*near-3*far)+2*thief-4*thief*near
    if practice in ("cover","relief"):
        # A group already by the stolen flag can cover the first part of
        # the route. Keep a sighting of the thief urgent. Close escorts
        # should engage pursuers and leave the carrier's path clear.
        goal+=escort*(31.-24*distance+9*current+6*rank-23*seen)
        move+=escort*(5*far-9*near)
        if practice=="relief":
            # Retain some defenders while the stand is empty, especially
            # when few teammates have reported in. Distant defenders can
            # leave the chase to responders closer to a carrier.
            goal+=home*(15*lost+6*current-12*onpost-8*load-16*seen)
            goal+=escort*(8*lost-11*distance)
            goal+=thief*8
    # The query is read at the home stand. Learn to defer under immediate
    # attack or with a fresh reply, then renew on a quiet decision.
    ask=1.-1.5*danger-1.5*seen-1.6*reply+1.3*stale
    return u,stack(goal/32,move/12,ask)


def recovery(n, role, device, *, practice="split"):
    """A public theft, with or without a second runner.

    Cover the opponent's scoring lane or stay back with the friendly
    carrier. A fresh sighting of the thief overrides the search. Inputs
    never contain the unseen carrier's coordinates or a squad assignment.
    """
    r=torch.rand(16,n,device=device)
    cat=(4*r[0]).long()
    attack,guard,thief,escort=[(cat==i).float() for i in range(4)]
    both=((r[1]<.65)|(cat==3)).float()
    seen=((r[2]<.26)|(cat==2)).float()
    cargo=((r[3]<.18)&(both>0)&(cat!=3)).float()
    # World::combat_ai supplies two independent uniform samples per life.
    x,y=2*r[4]-1,2*r[11]-1
    health=r[5]
    allies,foes=[(5*r[i]).floor()/4 for i in (6,7)]
    d=torch.where(cat==2,50.,700.)*r[8]**2
    distance=(d/500).clamp(max=1.6)
    near=80/(80+d)
    close=(d<12).float()
    current=(r[9]<.34).float()
    pressure=(foes>allies).float()
    far=(d>36).float()
    danger=(r[10]<.28).float()
    risk=(health<.35).float()
    u=stack(attack,guard,thief,escort, both,seen,cargo,x,
            y,health,allies,foes, distance,near,close,current,
            pressure,far,danger,risk, attack*both,guard*both,attack*x,guard*x,
            attack*y,guard*y,attack*cargo,guard*cargo,thief*cargo,escort*x,escort*y,
            attack*seen,guard*seen,escort*seen,attack*distance,guard*distance,
            escort*distance,escort*both,thief*danger,thief*close)
    # The random pair is stable for a life. Different samples see
    # different coverage and choose complementary assignments.
    urge,screen={"split":(23.,8.),"rush":(27.,2.),"guard":(20.,12.),
                 "raid":(27.,2.),"breakout":(27.,2.),"intercept":(30.,2.),"deny":(23.,4.)}[practice]
    wing=8*x+3*y
    # The extra scoring-lane pressure applies when both flags are away.
    # Cancel it for a carrier. Even the most aggressive carrier's away
    # bid remains negative (30+11+2+1.5 < 47).
    push={"raid":12.,"breakout":24.,"intercept":15.,"deny":22.}.get(practice,0.)
    penalty=47. if practice=="intercept" else 44.
    goal=attack*(urge+wing+2*both-4*distance-18*seen-penalty*cargo)
    goal+=push*attack*(both-cargo-seen)-.32*push*escort*both
    goal+=guard*(screen-wing+3*both-5*distance-12*seen+10*cargo)
    goal+=thief*(23.-22*cargo)+escort*(screen-6.-.85*wing-4*distance-8*seen)
    goal+=1.5*current
    # Close contact warrants switching from travel to fighting. Keep
    # flag delivery in the hands of the existing relay when carrying.
    move=3.*far-5.*danger-3.*pressure-3.*close+2.*current+4.*thief-6.*thief*close
    if practice=="intercept":
        # Close to engagement distance before being distracted by decoys.
        move+=7.*attack-5.*close+3.*thief-4.*thief*close
        goal+=7.*thief*(1.-cargo)
    if practice=="deny":
        # A public stand is evidence for a search, not an interaction
        # target. If the other flag is still available and we are close,
        # prefer it. A confirmed thief remains an urgent intercept.
        goal-=attack*close*(1-both)*29.
        goal+=thief*(1.-cargo)*13.
        move+=2.*attack*far+thief*(3.-7.*close)
    return u, stack(goal/20,move/8)


def relay(n, role, device, *, long_trips=False, courier="normal"):
    # One row, independent of the game mode, slot and arena orientation.
    # Teach the pilot when to retrieve, recover, escort and deliver without
    # a mount. A carried flag can be interactable but using it drops it.
    a=torch.rand(14,n,device=device)
    flag,stand,carrier,site=a[0]<.5,(a[0]>=.5)&(a[0]<.76),(a[0]>=.76)&(a[0]<.9),a[0]>=.9
    ally=a[1]<.5
    hostile=~ally
    known=a[2]>.09
    cargo=(a[3]<.34)|site
    carried=known & (carrier | (flag & (a[4]<.29)))
    dropped=known & flag & ~carried & (a[4]>.61)
    available=known & ((a[5]>.09)|dropped) & (~carried | (a[6]>.53))
    use=known & flag & (a[7]<.32) & ((carried & cargo & hostile) | dropped | (available & hostile & ~carried))
    # Include long public-map trips, retaining the deployed distance cap.
    span=10. if long_trips else 2.
    distance=torch.where(use,a[8]*.025,(span*a[8]**2).clamp(max=2.))
    current=a[9]<.27
    health=a[10]
    foes,allies=(5*a[11]).floor()/4,(5*a[12]).floor()/4
    free=flag & available & ~carried
    home=ally & stand
    lost=ally & flag & dropped
    take=hostile & free
    x=stack(flag,stand,carrier,site, ally,hostile,known,available,
            dropped,carried,cargo,distance, current,use,health,foes,
            allies,free & ally & ~dropped,take,lost,
            dropped & hostile,home,stand & hostile,home & cargo,
            free & ally & ~dropped & cargo,flag & carried,take & cargo,site & ally & cargo,
            carrier & ally,carrier & hostile,use & free,use & carried)
    # Additions are expressed in the native logit scale of each head.
    goal=-6.-1.4*distance+.65*current
    goal+=13.*(take & ~cargo)+24.*lost+23.*(home & cargo)+14.*(site & ally & cargo)
    goal+=11.*(carrier & ally)+14.*(carrier & hostile)-8.*(flag & carried)
    if long_trips:
        # The general rank and escort heads also charge for distance.
        # Keep an available flag competitive on a long trip, but leave
        # recovery and delivery more valuable. This is a training target.
        goal+=5.*(take & ~cargo)
    plan=4.*take+10.*lost+12.*(home & cargo)+7.*(site & ally & cargo)-5.*foes
    # Increase commitment to the delivery only on a carrier's own stand.
    # A teammate competing for a dropped flag still gets the old labels.
    plan+={"normal":0.,"run":10.,"break":21.}[courier]*(home & cargo)
    mount=-30.*cargo
    interact=22.*(use & free)-24.*(use & carried)
    return x,stack(goal/12,plan/12,mount/30,interact/24)


def history(n, role, device, length=24):
    t = torch.arange(length,device=device).view(-1,1)
    r = torch.rand(8,n,device=device)
    onset = (r[0]*5).floor()
    pulse = (t>=onset) & (t<onset+(r[1]*4).floor()+2)
    polarity = (r[2]*3).long()-1
    cue = pulse * polarity
    sign = (t>=onset)*polarity
    seen = (t >= (r[3]*10).floor()) & (t < (r[3]*10+r[4]*12+1).floor()) & (r[5]>.20)
    direction = 2*r[6]-1
    age = torch.where(seen,t+1,0).cummax(0).values
    alert = torch.where(age>0,torch.exp(-(t+1-age)/9.),0.)
    noise = torch.rand(3,length,n,device=device)
    x = stack(cue<0, cue>0, seen, direction*seen, noise[0]>.7, noise[1]>.80, noise[2], torch.ones_like(t+onset))
    return x,stack(sign*.95, alert*.95, alert*direction)
