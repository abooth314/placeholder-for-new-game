#pragma once
#include "ai/field_policy.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::combat_ai::field {
// Motion relative to a public departure lane. The sole slot comparison
// binds a row, neither slot ordinals nor entity identifiers enter the layer.
inline Vec<32> departure_features(const AutonomousObservation &o,float stamina,float allies) {
    const auto &x=o.self;
    const float open=x[GateOpen],depth=x[GateDepth],side=x[GateLateral];
    const float c=x[GateForward],s=x[GateRight];
    const float z=std::clamp(depth/32,-1.f,1.f),edge=std::clamp(side/8,-1.f,1.f);
    const float margin=std::clamp(-depth/8,0.f,1.f),lateral=std::clamp(side/5,-1.f,1.f);
    const float outer=(edge-lateral*.625f)*2;
    const float wide=std::clamp((std::abs(side)-6)/12,0.f,1.f);
    return {open,z,edge,open*z,std::atan2(s,c)/std::numbers::pi_v<float>,s,c,x[AutoPitch],
            stamina,x[AutoMounted],x[AutoAbilityBegin+38],allies,
            margin,margin*c,margin*s,open*c,open*s,open*margin,
            open*margin*c,open*margin*s,outer,outer*c,outer*s,wide,
            wide*c,wide*s,open*wide,open*wide*c,open*wide*s,
            std::abs(edge),std::abs(z),std::min(1.f,std::abs(depth)/6)};
}
} // namespace curved::combat_ai::field
