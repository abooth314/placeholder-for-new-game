#pragma once
#include "ai/field_team.hpp"

namespace curved::combat_ai::field::team {
// The target's observed equipment and abilities modulate the same continuous
// features. No actor ID, class index, faction, session type or AI order
// reaches this layer. A hybrid can activate multiple columns.
inline Vec<6> evidence(const Row &a,unsigned capabilities) {
    const auto can=[&](Capability k){return yes((capabilities&unsigned(k))!=0);};
    return {can(Capability::Shield),yes(a[AutoWeaponKind]==float(WeaponStyle::Bow)),
            can(Capability::Heal),can(Capability::Rune),can(Capability::Judgment),can(Capability::Sneak)};
}

inline Vec<32> exchange_facts(const Decision &d) {
    const auto &f=d.fighting;
    const auto &m=d.maneuver;
    const auto &r=d.pressure;
    const float close=m[4],middle=m[5],far=m[6],ready=m[36];
    const float aligned=m[11],draw=f[12];
    const float side=std::clamp(f[25],-1.f,1.f);
    const float off=std::clamp(f[27],-1.f,1.f);
    const float angle_error=unit(2.f*(f[5]+f[6]));
    const float near_reach=unit(3-3*std::abs(f[0]-1.f));
    return {1,close,middle,far,                                                // 0
        m[3],m[8],near_reach,aligned,                                          // 4
        f[16],m[9],f[43],m[10],                                               // 8
        m[29],m[30],m[35],f[15],                                              // 12
        f[3],off,side,side*close,                                              // 16
        f[44],f[22],m[31],angle_error,                                         // 20
        r[48],r[49],r[50],r[51],                                              // 24
        ready,ready*close,draw,draw*f[13]};                                    // 28
}

inline Vec<192> exchange(const Vec<6> &cues,const Vec<32> &facts) {
    Vec<192> result{};
    float total=0;
    for(float cue:cues)total+=cue;
    for(unsigned i=0;i<cues.size();++i)if(cues[i]>0) {
        const float weight=cues[i]/std::max(1.f,total);
        for(unsigned j=0;j<facts.size();++j)result[i*facts.size()+j]=facts[j]*weight;
    }
    return result;
}
} // namespace curved::combat_ai::field::team
