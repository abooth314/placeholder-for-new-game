#pragma once
#include "ai/autonomous_policy.hpp"

namespace curved::combat_ai {
// Typed request indices are part of the stored model and replay layout.
// The first 14 are native buttons. Only these last seven use the intent
// eligibility mask directly. Multiple names for a button share one bit.
inline constexpr std::array typed_extra_intents{
    Intent::Heal, Intent::Ward, Intent::Rune, Intent::Sneak,
    Intent::Vanish, Intent::Bombard, Intent::Thrust
};
static_assert(autonomous_triggers+typed_extra_intents.size()==typed_requests);
static_assert(typed_requests<32 && typed_object_count==autonomous_objects);
inline constexpr unsigned typed_scene_state=AutoStateBegin+13;
inline bool typed_measurement_known(const AutonomousObservation &o) {
    // Legacy recordings could start accumulating motion before the first
    // command. Such an interval cannot be attributed to a model decision.
    return o.typed.self.valid && o.typed.self.measurement_known && o.self[AutoCommandAccepted]>0;
}
static_assert([] { for(auto i:typed_extra_intents) if(static_cast<unsigned>(i)>=autonomous_weapons) return false; return true; }());

inline bool typed_pointer_eligible(const AutonomousObservation &o,unsigned row,bool goal) {
    return row==autonomous_none || (row<autonomous_objects && o.objects[row][AutoPresent]>0 &&
        o.objects[row][goal?AutoGoalEligible:AutoFocusEligible]>0);
}
inline unsigned typed_pointer_or_none(const AutonomousObservation &o,unsigned row,bool goal) {
    return typed_pointer_eligible(o,row,goal)?row:autonomous_none;
}

bool finite_typed_observation(const AutonomousObservation &);
// Live and recorded native observations include a pilot role and lifetime
// identities. Synthetic network probes may use partial feature tensors.
bool valid_typed_native_observation(const AutonomousObservation &,unsigned pilot_role);
// Diagnostic decoding only. Preserve the stored complex value and the
// signed phase of directional quantities.
double typed_feature_phase(TypedFeatureKind,std::complex<float>);
bool finite_typed_output(const AutonomousOutput &);
bool valid_typed_behavior(const AutonomousObservation &,const AutonomousBehavior &);
} // namespace curved::combat_ai
