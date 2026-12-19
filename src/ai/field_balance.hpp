#pragma once
#include "ai/field_dispatch.hpp"

namespace curved::combat_ai::field {
inline Vec<16> consult_features(const PublicPosts &posts,const AutonomousObservation &o,float nearest,
                                float hp,float allies,float foes) {
    float answered=0,age=0,alarm=0,current=0,peers=0,near=0;
    for(unsigned i=autonomous_actor_rows;i<autonomous_objects;++i)if(posts.mapped(o,i)) {
        const auto &r=o.objects[i];
        const auto &m=o.typed.objects[i];
        answered=std::max(answered,r[TeamReply]);
        age=std::max(age,r[ReplyAge]);
        peers=std::max(peers,r[Peers]);
        alarm=std::max(alarm,float(m.scene_seconds>0));
        current=std::max(current,float(m.current_goal));
        near=std::max(near,float(r[AutoDistance]<18));
    }
    const auto &s=o.self;
    const float danger=std::clamp(1-nearest/30,0.f,1.f);
    return {std::min(1.f,posts.count/6.f),s[GateOpen],answered,age,alarm,current,near,
            std::min(1.f,peers/14.f),danger,float(nearest<10),hp,allies,foes,s[AutoMounted],
            s[AutoAbilityBegin+37],1};
}
inline Vec<48> balance_features(const AutonomousObservation &o,unsigned i,const Vec<64> &f) {
    const auto &r=o.objects[i];
    const float x=f[6],first=f[2],last=f[3],side=f[4],near=f[15],close=f[16],use=f[17];
    const float own=f[18],contested=f[20],open=f[21],alarm=f[23],current=f[24],hard=f[53];
    const float count=r[Claimed],ahead=r[Ahead],peers=r[Peers],before=r[Earlier];
    const float empty=float(count==0),pair=float(count>=2),excess=std::clamp((count-3)/3,0.f,1.5f);
    const float junior=std::clamp((ahead-2)/3,0.f,1.5f);
    const float lead=float(before==0),second=float(before==1 && peers>=9);
    const float support=float(r[Arrived]>0),at=float(r[AutoDistance]<5);
    const float side_abs=std::abs(side),same=float(r[SameRole]>0),quiet=own*(1-contested)*(1-alarm);
    return {first,last,side,side_abs,x,first*x,first*lead,first*second,
            empty,pair,excess,junior,lead,second,support,same,
            own,open,contested,alarm,near,close,current,quiet,
            quiet*pair,quiet*current,current*excess,current*junior,first*empty,first*pair,first*quiet,first*current,
            same*pair,empty*side_abs,open*support,alarm*empty,alarm*near,hard,hard*close,f[25],
            at,at*quiet,close*support,at*open,use,f[30],f[31],1};
}
} // namespace curved::combat_ai::field
