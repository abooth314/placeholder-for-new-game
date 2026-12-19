"""Local approach and marked-ground lessons using observable quantities only."""
import math

import torch


def incantation(n,role,device):
    # Corrections to the previous skill head. Include biased attempts after
    # rejection, measurements from a slope and the full wrap of a yaw error.
    u=torch.rand((16,n),device=device).unbind()
    r=.4+16*u[0]
    yaw=(2*u[1]-1)*torch.where(u[2]<.73,.23,math.pi)
    elevation=torch.atan2((u[3]-.5)*.83*r-1.41,r)
    pitch=(elevation+(2*u[4]-1)*torch.where(u[5]<.8,.33,2.8)).clamp(-1.44,1.44)
    dy=elevation-pitch
    start=torch.stack((yaw,dy),-1)
    drift=torch.stack((u[6]-.5,u[7]-.5),-1)*(.08+u[8][:,None]*.87)
    old=(start*1.36+drift).clamp(-2.1,2.1)
    retry=u[9]<.4
    trigger=u[10]<.45
    armed=(u[11]<.5)|trigger
    x=torch.stack([yaw,dy,yaw.clamp(-.63,.63),dy.clamp(-.63,.63),old[:,0],old[:,1],r/12,
                   yaw.sin(),dy.sin(),elevation,pitch,trigger,armed,retry,yaw.abs(),dy.abs()],1)
    target=torch.atanh((1.43*start).clamp(-.94,.94))
    return x,target-old


def support(n,role,device):
    # Evaluate each flank in the frame pointing into the visible pack.
    # The same learned policy is used on either side of the approach.
    u=list(torch.rand((35,n),device=device).unbind())
    # Oversample viable joins and near misses. Held-out tactical tests
    # measure the actual prevalence, including cases with no friendly wing.
    drill=u[34]<.46
    def bias(i,start,stop):
        u[i]=torch.where(drill,start+(stop-start)*u[i],u[i])
    bias(0,.25,1.)
    bias(1,.25,1.)
    bias(3,0.,.78)
    bias(4,.18,1.)
    bias(6,.11,.86)
    bias(7,0.,.8)
    bias(8,.345,1.)
    bias(9,.10,.80)
    bias(12,.12,.83)
    bias(13,.095,1.)
    bias(14,.22,.95)
    bias(15,.28,.98)
    bias(18,0.,.75)
    bias(19,.18,.74)
    bias(20,.16,1.)
    bias(27,.52,1.)
    count=(u[0]*4).floor()+1
    allies=(u[1]*4).floor()+1
    opposite=(u[2]*3).floor()*(u[3]>.76)
    close=u[4]<.19
    distance=torch.where(close,2.+6*u[5],8.+u[5]*29)
    lead=(u[6]-.59)*torch.where(u[7]<.79,12.,32.)
    side=torch.where(u[8]<.35,.25+4.*u[9],3.6+u[9]*14.5)
    d=torch.hypot(lead,side)
    spread=.55*allies*u[10]
    nearest=(d-spread).clamp_min(.55)
    any_friend=torch.where(opposite>0,torch.minimum(nearest,.8+u[11]*12),nearest)
    stationary=u[12]<.19
    backing=(u[12]>.78)
    known=torch.where(u[13]<.1,0.,1.)
    speed=(1.+7*u[14])*(~stationary)*known
    vx=speed*(1-2*backing.float())
    vy=(u[15]-.72)*1.1*speed
    if role in (1,3):
        ranged=u[16]<.92
    else:
        ranged=u[16]<.07
    to_pack=(vx*(distance-lead)-vy*side)/torch.hypot(distance-lead,side).clamp_min(.1)
    aligned=(to_pack>.85).float()
    retreat=(to_pack<-.85).float()
    fraction=torch.where((allies>1)&(u[17]<.22),1./allies,0.)
    aligned=aligned*(1-fraction)
    retreat=retreat*(1-fraction)
    pressing=u[18]<.79
    angle=(u[19]-.5)*torch.where(pressing,1.9,2*math.pi)
    length=torch.where(u[20]<.17,u[21]*.48,.5+u[21]*3.4)
    own=(u[22]>.24)*u[23]*7.
    fx,fy=angle.cos(),angle.sin()
    own_f,own_s=own*fx,own*fy
    lateral=side+vy*1.15
    projected=(torch.hypot(lead+1.15*(vx-own_f),lateral-1.15*own_s)-spread).clamp_min(0.)
    hp=torch.where(u[24]<.47,1.,u[25])
    closing=(u[26]-.15)*9.
    danger=(distance<8).float()*count
    draw=ranged & (u[27]<.57)
    hurt=u[28]<.2
    near_goal=(distance-lead)/30
    density=(count/(allies+1)).clamp_max(2)
    sprint=u[29]<.37
    threat=u[30]
    exposed=(u[31]<.26).float()
    age=torch.where(known>0,u[32],0.)
    in_front=(lead>0).float()
    # Include crossing friends and approaching friends who will already
    # intercept without our help. Merely seeing teammates is insufficient.
    x=torch.stack([count/4,allies/4,opposite/4,distance/30,lead/15,side/15,d/15,any_friend/15,
                   vx/8,vy/8,aligned,retreat,known,to_pack/8,lateral/15,own_f/8,own_s/8,
                   fx,fy,length/3,projected/15,spread/10,hp,closing/8,danger/4,
                   ranged,draw,nearest/15,hurt,near_goal,density,sprint,threat,exposed,age,
                   in_front,side/d,lead/d,any_friend/6,projected/6],1).clamp(-2,2)
    approach=(known>.5)&(aligned>.49)&(to_pack>1.1)&(vx>.7)&(retreat<.25)
    group=(count>=2)&(allies>=2)
    gap=(any_friend>4.25)&(projected>3.7)&(side>2.5)&(lateral>2.5)&(d<17.)
    suitable=(distance>8.2)&(distance<36)&(lead>-9.)&(lead<8.)&group&approach&gap
    intent=(length>.4)&(fx>.47)&~draw
    join=suitable&intent
    # A diagonal advance receives higher utility than a sideways sprint.
    # Pace down a little if ahead of slower allies. Preserve forward motion.
    toward=((lateral-2.2)*.085).clamp(.12,.7)
    pace=(.041*(-lead)+.035*(own_f-vx)).clamp(0.,.28)
    weight=torch.where(ranged,.72,1.)
    desired=(toward*weight-fy).clamp(0.,1.18)
    join=join & (desired>.055)
    score=torch.where(join,.9,-.55)
    return x,torch.stack((score,join*desired,-join.float()*pace),1)
