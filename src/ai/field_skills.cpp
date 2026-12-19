#include "ai/field_policy.hpp"
#include "ai/field_facts.hpp"
#include "ai/field_team.hpp"
#include "ai/typed_io.hpp"
#include <limits>
#include <stdexcept>

namespace curved::combat_ai::field {
namespace {
constexpr unsigned special(Intent intent) {
    auto i=std::ranges::find(typed_extra_intents,intent);
    return autonomous_triggers+static_cast<unsigned>(i-typed_extra_intents.begin());
}
constexpr unsigned wait=typed_requests,move_only=typed_requests+1;
constexpr std::array<unsigned,ordinary> bindings{AutoRightBumper,AutoLeftBumper,AutoBothBumpers,
    special(Intent::Rune),AutoRelease,special(Intent::Sneak),special(Intent::Vanish),wait,
    AutoSecondary,move_only,AutoPrimary};
float bit(bool value) {return value?1.f:0.f;}
float ratio(float v,float limit) {return std::clamp(v/std::max(1.f,limit),0.f,1.f);}
}

// A shared scorer over (visible actor, special action) pairs and one unbound
// option. Its zero baseline means "retain the ordinary controls". IDs stay
// outside of the scoring network. The learner rebinds a winning slot to its
// actor before delivering the same typed buttons as every other controller.
void choose_skill(const Weights &net,const AutonomousObservation &o,AutonomousOutput &out,Decision &diag) {
    const auto &s=o.self;
    const bool holding=s[AutoAbilityBegin+36]>0;
    const auto permitted=typed_request_mask(o);
    const auto can=[&](unsigned b) {
        if(b==wait)return holding;
        if(b==move_only)return !holding && s[AutoBaseWalkSpeed]>0;
        if(b==AutoRelease && !holding)return false;
        return bool(permitted&(1u<<b));
    };
    if(!std::ranges::any_of(bindings,can))return;
    const auto rejected=[&](unsigned b) {
        return bit((o.typed.self.requested&~o.typed.self.accepted)&(1u<<b));
    };
    const auto &v=diag.planning;
    float nearby=0,low_stamina=0,low_health=0;
    const auto visible=[&](unsigned i) {
        return typed_pointer_eligible(o,i,false) && o.typed.objects[i].direction_known &&
            o.objects[i][AutoVisible]>0 && o.objects[i][AutoRelation]!=0;
    };
    for(unsigned i=0;i<autonomous_actor_rows;++i)if(visible(i)) {
        const auto &a=o.objects[i];
        if(a[AutoRelation]>0 && a[AutoDistance]<7) {
            ++nearby;
            low_stamina=std::max(low_stamina,1-ratio(a[AutoStateBegin+4],100));
            low_health=std::max(low_health,1-a[AutoHealthFraction]);
        }
    }
    const float rune_range=std::hypot(s[RuneForward],s[RuneRight]);
    const float direction=std::atan2(s[RuneRight],s[RuneForward]);
    const float elevation=s[HasRune]*std::atan2(s[RuneUp]-1.41f,rune_range);
    float best=std::numeric_limits<float>::lowest();
    const auto evaluate=[&](unsigned i) {
        const bool self=i==autonomous_none;
        constexpr Vec<autonomous_object_values> empty{};
        const auto &a=self?empty:o.objects[i];
        const float d=a[AutoDistance],yaw=std::atan2(a[AutoRight],a[AutoForward]);
        const bool reply=!self && s[ReplySlot]==float(i+1) && s[ReplyStatus]>0;
        const float offset=std::hypot(a[AutoForward]-s[RuneForward],a[AutoRight]-s[RuneRight]);
        Vec<64> input{bit(!self),bit(a[AutoRelation]<0),bit(a[AutoRelation]>0),bit(self),
            std::min(3.f,d/12),1/(1+d),self?v[12]:a[AutoHealthFraction],std::cos(yaw),std::sin(yaw),yaw,
            std::cos(a[AutoFacingYaw]-yaw),bit(preparing_attack(a)),
            bit(a[AutoGuardRaised]>.4f),bit(a[AutoStateBegin+6]>0),bit(a[AutoStateBegin+9]>0),
            ratio(a[AutoStateBegin+4],100),bit(!self && i==diag.focus),v[13],v[14],std::min(1.f,v[20]*32/12),
            v[12],ratio(s[AutoStamina],s[AutoMaxStamina]),ratio(s[AutoResource],s[AutoMaxResource]),
            v[17],v[32],s[Sneaking],bit(can(special(Intent::Vanish))),v[15],
            bit(can(AutoRightBumper)),bit(can(AutoLeftBumper)),bit(can(AutoBothBumpers)),
            std::clamp(s[AutoAbilityBegin+36]/3.f,0.f,1.f),bit(can(special(Intent::Rune))),
            bit(reply)*s[Positive],bit(reply)*s[Negative],s[HasRune],std::min(2.f,rune_range/12),s[RuneArmed],
            rejected(AutoRightBumper),rejected(AutoLeftBumper),rejected(AutoBothBumpers),
            s[HasRune]*std::min(2.f,offset/12),s[AutoPitch],direction,
            elevation,bit(can(special(Intent::Sneak))),std::min(1.f,nearby/4),low_stamina,
            std::abs(yaw),std::sin(a[AutoFacingYaw]-yaw),std::min(1.f,s[CamouflageRemaining]/20),
            bit(can(AutoSecondary)),bit(can(AutoPrimary)),std::min(1.f,s[AutoAbilityBegin+31]/7),
            bit(holding),std::atan2(a[AutoUp],std::hypot(a[AutoForward],a[AutoRight])),
            bit(s[AutoGrounded]>0),rejected(AutoSecondary),std::min(1.f,offset/4)*s[HasRune],
            std::abs(direction),std::abs(elevation-s[AutoPitch])*s[HasRune],low_health,
            std::min(1.f,s[AutoAbilityBegin+24]),bit(s[AutoDraw]>0)};
        auto scores=net.skill(input);
        const auto context=team::utility(input,v);
        const auto adjustment=net.utility(context);
        for(unsigned k=0;k<adjustment.size();++k)scores[k]+=adjustment[k];
        if(!std::ranges::all_of(scores,[](float z){return std::isfinite(z);}))
            throw std::runtime_error("Invalid Field skill scores");
        for(unsigned k=0;k<bindings.size();++k) {
            // Aimed follow-ups and repositioning require an observed subject.
            // Ordinary unbound attacks still go through the combat head.
            if(self && (bindings[k]==move_only || bindings[k]==AutoPrimary || bindings[k]==AutoSecondary))continue;
            if(!can(bindings[k]) || scores[k]<=best)continue;
            best=scores[k];diag.considered=k;diag.candidate=i;
            diag.utility=context;
            diag.skill_input=input;diag.skill_output=scores;
        }
    };
    evaluate(autonomous_none);
    for(unsigned i=0;i<autonomous_actor_rows;++i)if(visible(i))evaluate(i);
    if(best<=0)return;
    diag.skill=diag.considered;diag.skill_target=diag.candidate;
    // These discrete actions compete with the first accepted weapon in
    // the native dispatcher. Keep locomotion, reserve this command for the
    // chosen skill, and never authorize an otherwise ineligible request.
    out.request_logits.fill(-8);
    const auto request=bindings[diag.skill];
    if(request==move_only)
        out.heads[1]={diag.skill_output[ordinary+2],diag.skill_output[ordinary+3]};
    else if(request!=wait)out.request_logits[request]=best;
    out.heads[0]={diag.skill_output[ordinary],diag.skill_output[ordinary+1]};
    // A live mark and a nearby actor are distinct aim references. The
    // learned readout can correct an earlier biased command, including
    // while turning back to an already armed rune after a rejected cast.
    if(s[HasRune]>0 && (request==move_only || request==AutoBothBumpers)) {
        const float tilt=elevation-s[AutoPitch];
        const Vec<16> context{direction,tilt,std::clamp(direction,-.63f,.63f),
            std::clamp(tilt,-.63f,.63f),out.heads[0].real(),out.heads[0].imag(),rune_range/12,
            std::sin(direction),std::sin(tilt),elevation,s[AutoPitch],bit(request==AutoBothBumpers),
            s[RuneArmed],rejected(AutoBothBumpers),std::abs(direction),std::abs(tilt)};
        diag.rune_adjustment=net.incantation(context);
        out.heads[0]+=std::complex<float>{diag.rune_adjustment[0],diag.rune_adjustment[1]};
    }
    out.focus_logits.fill(-100);out.focus_logits.back()=0;
    out.focus_logits[diag.skill_target]=best;
    diag.focus=diag.skill_target;
}
} // namespace curved::combat_ai::field
