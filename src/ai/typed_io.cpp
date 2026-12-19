#include "ai/typed_io.hpp"
#include "ai/combat_observation.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace curved::combat_ai {
namespace {
bool finite_values(const auto &values) {
    return std::ranges::all_of(values,[](float x){return std::isfinite(x);});
}
}

std::uint32_t typed_request_mask(const AutonomousObservation &o) {
    auto mask=o.trigger_mask&((1U<<autonomous_triggers)-1);
    // Old recordings exposed the secondary button for the entire Rune
    // hold. No secondary alias is legal when all three native intents are off.
    constexpr auto secondary=(1U<<unsigned(Intent::Secondary))|(1U<<unsigned(Intent::Ward))|(1U<<unsigned(Intent::Rune));
    if(o.typed.self.valid && !(o.weapon_mask&secondary)) mask&=~(1U<<AutoSecondary);
    for(unsigned i=0;i<typed_extra_intents.size();++i)
        if(o.weapon_mask&(1U<<static_cast<unsigned>(typed_extra_intents[i]))) mask|=1U<<(autonomous_triggers+i);
    return mask;
}

std::uint32_t typed_action_requests(const AutonomousAction &action) {
    auto result=(action.semantic_requests&((1U<<typed_requests)-1))|(action.triggers&((1U<<autonomous_triggers)-1));
    constexpr std::array aliases{
        std::pair{Intent::Primary,AutoPrimary},std::pair{Intent::Quick,AutoQuick},
        std::pair{Intent::Release,AutoRelease},std::pair{Intent::Secondary,AutoSecondary},
        std::pair{Intent::RightBumper,AutoRightBumper},std::pair{Intent::LeftBumper,AutoLeftBumper},
        std::pair{Intent::BothBumpers,AutoBothBumpers}
    };
    for(const auto &[intent,button]:aliases) if(action.weapon==static_cast<unsigned>(intent)) result|=1U<<button;
    for(unsigned i=0;i<typed_extra_intents.size();++i)
        if(action.weapon==static_cast<unsigned>(typed_extra_intents[i])) result|=1U<<(autonomous_triggers+i);
    return result;
}

bool finite_typed_observation(const AutonomousObservation &o) {
    const auto &self=o.typed.self;
    if(!finite_values(o.self) || !finite_values(std::array{self.breath_capacity,self.measurement_seconds,
            self.combat_seconds,self.idle_seconds})) return false;
    for(const auto &t:self.timers) if(!std::isfinite(t.remaining) || !std::isfinite(t.duration)) return false;
    // Some individually finite values can overflow when combined. Reject
    // them before a derived infinity could be encoded as a plausible zero.
    if(!std::isfinite(o.self[AutoBaseWalkSpeed]+o.self[AutoEffectiveForwardSpeed]))return false;
    const auto cap=o.self[AutoContextBegin+6];
    if(cap>0 && (!std::isfinite(o.self[AutoContextBegin+2]*cap) || !std::isfinite(o.self[AutoContextBegin+3]*cap))) return false;
    for(const auto &a:self.abilities) {
        if(!finite_values(std::array{a.cost,a.current,a.capacity,a.cooldown})) return false;
        if(a.cost_known && a.capacity>0 && !std::isfinite(a.cost/a.capacity)) return false;
    }
    for(unsigned i=0;i<autonomous_objects;++i) {
        const auto &row=o.objects[i];
        if(!std::isfinite(row[AutoPresent])) return false;
        if(row[AutoPresent]<=0) continue;
        const auto &f=o.typed.objects[i];
        if(!finite_values(row) || !finite_values(std::array{f.stamina_capacity,f.windup_duration,f.recovery_duration,
            f.phase_duration,f.scene_seconds,f.combat_seconds,f.idle_seconds})) return false;
        if(f.valid && f.state_known) {
            constexpr float pi=std::numbers::pi_v<float>;
            if(!std::isfinite(row[AutoHealthFraction]*(row[AutoHealthCapacity]>0?row[AutoHealthCapacity]:pi)))return false;
            if(!f.actor && !std::isfinite(row[typed_scene_state+6]*pi))return false;
        }
    }
    return true;
}
bool valid_typed_native_observation(const AutonomousObservation &o,unsigned role) {
    if(role>=classes || o.typed.self.valid!=1 || o.self[AutoClass]!=float(role) || !finite_typed_observation(o))return false;
    for(unsigned i=0;i<autonomous_objects;++i) {
        const auto &r=o.objects[i];
        if(r[AutoPresent]<=0)continue;
        const auto &f=o.typed.objects[i];
        const bool actor=i<autonomous_actor_rows;
        if(f.valid!=1 || f.actor!=unsigned(actor) || !f.identity)return false;
        if(actor && r[AutoVisible]<=0 && (r[AutoFocusEligible]>0 || r[AutoGoalEligible]>0))return false;
        for(unsigned j=0;j<i;++j)
            if(o.objects[j][AutoPresent]>0 && o.typed.objects[j].identity==f.identity)return false;
    }
    return true;
}
double typed_feature_phase(TypedFeatureKind kind,std::complex<float> z) {
    // sin(float(pi)) is slightly negative. On the closed half-circle only,
    // the full/elapsed endpoint must decode as +pi, never minus one pool.
    if((kind==TypedFeatureKind::Pool || kind==TypedFeatureKind::Timer) &&
       z.real()<0 && std::abs(z.imag())<=-z.real()*std::numeric_limits<float>::epsilon())
        return std::numbers::pi;
    return std::arg(z);
}
bool finite_typed_output(const AutonomousOutput &out) {
    for(const auto &z:out.heads) if(!std::isfinite(z.real()) || !std::isfinite(z.imag())) return false;
    return finite_values(out.request_logits) && finite_values(out.focus_logits) && finite_values(out.goal_logits) &&
        finite_values(out.clock_periods) && finite_values(out.clock_openness) && finite_values(out.memory);
}
bool valid_typed_behavior(const AutonomousObservation &o,const AutonomousBehavior &b) {
    return b.goal_active<=1 && typed_pointer_eligible(o,b.focus,false) && typed_pointer_eligible(o,b.goal,true) &&
        !(b.semantic_requests&~typed_request_mask(o)) && finite_values(b.controls) &&
        std::isfinite(b.value) && std::isfinite(b.log_probability);
}
} // namespace curved::combat_ai
