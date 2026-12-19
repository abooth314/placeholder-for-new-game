#pragma once
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <stdexcept>

namespace curved::activation_lab_native {
// Inference-only hard attention experiment. Selection comes from the network's
// original candidate scores. Original slot identities stay with the bridge;
// only the second, control-producing evaluation sees this temporary packet.
enum class FocusRouting { None, Peek, Canonical };
inline bool constant_focus_query(std::span<const float> weights,const combat_ai::TypedGraph &graph) {
    namespace ai=combat_ai;
    if(weights.size()!=2*graph.parameters)return false;
    const auto &pointer=graph.matrices[graph.pointer_matrix];
    for(unsigned row=0;row<=ai::typed_object_columns;++row) {
        const auto incoming=weights.subspan(2*(pointer.weights+row*(pointer.columns+1)),2*pointer.columns);
        if(std::ranges::any_of(incoming,[](float value){return value!=0;}))return false;
    }
    return true;
}
inline combat_ai::AutonomousObservation focus_context_observation(
    const combat_ai::AutonomousObservation &source,unsigned selected,bool canonical) {
    namespace ai=combat_ai;
    if(selected>ai::autonomous_none)throw std::invalid_argument("Invalid learned focus slot");
    auto routed=source;routed.objects={};routed.typed.objects={};
    if(selected<ai::autonomous_none) {
        if(source.objects[selected][ai::AutoPresent]<=0||source.objects[selected][ai::AutoFocusEligible]<=0)
            throw std::invalid_argument("Learned focus selected an ineligible object");
        const auto destination=canonical?0:selected;
        routed.objects[destination]=source.objects[selected];routed.typed.objects[destination]=source.typed.objects[selected];
    }
    return routed;
}
inline combat_ai::AutonomousObservation focus_canonical_observation(const combat_ai::AutonomousObservation &source,unsigned selected) {
    return focus_context_observation(source,selected,true);
}
inline std::uint64_t output_signature(const combat_ai::AutonomousOutput &out) {
    std::uint64_t hash=14695981039346656037ULL;
    const auto append=[&](const auto &values){for(const auto byte:std::as_bytes(std::span(values))){hash^=std::to_integer<unsigned char>(byte);hash*=1099511628211ULL;}};
    append(out.heads);append(out.request_logits);append(out.focus_logits);append(out.goal_logits);append(out.memory);append(out.clock_periods);append(out.clock_openness);
    hash^=out.typed_clocked?1:0;hash*=1099511628211ULL;return hash;
}
}
