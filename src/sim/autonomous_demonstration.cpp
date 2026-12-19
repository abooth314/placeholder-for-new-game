#include "sim/autonomous_demonstration.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace curved {
combat_ai::AutonomousAction autonomous_demonstration(const combat_ai::AutonomousObservation &observation,
        const h3::Space &space, h3::Vec feet, const AttackDef &attack, AutonomousExercise exercise,bool experimental_siege) {
    using namespace combat_ai;
    const auto &self=observation.self;
    AutonomousAction action;
    const auto press=[&](AutonomousTrigger button) { action.triggers|=1U<<button; };
    const auto weapon=[&](Intent intent) {
        const auto index=static_cast<unsigned>(intent);
        if(observation.weapon_mask&(1U<<index)) action.weapon=index;
    };
    const auto steer=[&](float yaw,float pitch) {
        const float limit=std::max(0.f,self[AutoLookRateLimit])*.85f;
        action.look={std::clamp(3.f*yaw,-limit,limit),std::clamp(3.f*pitch,-limit,limit)};
        if(std::abs(action.look)>limit && limit>0) action.look*=limit/std::abs(action.look);
    };
    if(exercise!=AutonomousExercise::Combat) {
        float nearest=std::numeric_limits<float>::max();unsigned goal=autonomous_none;
        for(unsigned i=autonomous_actor_rows;i<autonomous_objects;++i) {
            const auto &row=observation.objects[i];
            if(row[AutoPresent]>0 && row[AutoGoalEligible]>0 && row[AutoDistance]<nearest) {nearest=row[AutoDistance];goal=i;}
        }
        action.goal_index=goal;
        if(goal==autonomous_none) return action;
        const auto &row=observation.objects[goal];
        const float length=std::hypot(row[AutoForward],row[AutoRight]);
        const float yaw=std::atan2(row[AutoRight],row[AutoForward]);
        steer(yaw,-self[AutoPitch]);
        if(exercise==AutonomousExercise::Riding) {
            if(self[AutoMountCasting]>0) {action.look={};return action;}
            if(self[AutoMounted]>0 && nearest<3.5f) {press(AutoDismount);return action;}
            if(self[AutoMounted]==0 && nearest>18.f && self[AutoMountAvailable]>0) {
                if(std::hypot(self[AutoVelocityForward],self[AutoVelocityRight])<.03f) press(AutoMount);
                return action;
            }
        }
        if(nearest<1.4f) {
            action.look={};action.focus_index=goal;
            if(observation.trigger_mask&(1U<<AutoUse)) press(AutoUse);
            return action;
        }
        if(exercise==AutonomousExercise::Swimming) {
            // This body has Jump ascent and pitch steering, not a Descend head.
            const bool dive=row[AutoUp]<-.1f && self[AutoBreath]>45.f;
            if(dive) steer(yaw,-.7f-self[AutoPitch]);
            else if(self[AutoWaterDepth]>1.7f || self[AutoBreath]<45.f) press(AutoJump);
            if(length>.01f) action.move={.85f*row[AutoForward]/length,.85f*row[AutoRight]/length};
        } else if(self[AutoAbilityBegin+37]==0 && (observation.trigger_mask&(1U<<AutoFollowRoute))) {
            press(AutoFollowRoute);
            if(exercise==AutonomousExercise::Navigation && nearest>12 && self[AutoSprintCapacity]>0 &&
                self[AutoStamina]>.65f*self[AutoMaxStamina]) press(AutoSprint);
        } else if(length>.01f) {
            if(observation.trigger_mask&(1U<<AutoFollowRoute)) press(AutoFollowRoute);
            action.move={.8f*row[AutoForward]/length,.8f*row[AutoRight]/length};
            // A blocked neighborhood permits a small measured detour while
            // native navigation owns route requests and all physical movement.
            if(self[AutoAbilityBegin+37]>0 && self[AutoTerrainBegin+1]==0) action.move={0.f,.65f};
        }
        return action;
    }
    const auto style=static_cast<WeaponStyle>(static_cast<unsigned>(self[AutoAbilityBegin+26]));
    if(observation.weapon_mask&(1U<<static_cast<unsigned>(Intent::Vanish))) weapon(Intent::Vanish);
    unsigned focus=autonomous_none;float best=std::numeric_limits<float>::max();bool healing=false;
    for(unsigned i=0;i<autonomous_actor_rows;++i) {
        const auto &row=observation.objects[i];
        if(row[AutoPresent]<=0 || row[AutoVisible]<=0 || row[AutoFocusEligible]<=0) continue;
        const bool patient=style==WeaponStyle::Staff && row[AutoRelation]>0 && row[AutoHealthFraction]<.8f &&
            (observation.weapon_mask&(1U<<static_cast<unsigned>(Intent::Heal)));
        if(!patient && row[AutoRelation]>=0) continue;
        const float score=row[AutoDistance]-(patient?1000.f:0.f);
        if(score<best) {best=score;focus=i;healing=patient;}
    }
    action.focus_index=focus;
    if(focus==autonomous_none) {
        // Learner rollouts often leave the view that successful demonstrations
        // stay inside. Zero controls here would teach that failure state to
        // persist. Reacquire using only permitted cached observations; a stale
        // actor remains ineligible as an attack/focus target.
        unsigned remembered=autonomous_none;float nearest=std::numeric_limits<float>::max();
        for(unsigned i=0;i<autonomous_actor_rows;++i) {
            const auto &row=observation.objects[i];
            if(row[AutoPresent]<=0 || row[AutoRelation]>=0 || row[AutoAge]>3.f ||
                !observation.typed.objects[i].direction_known) continue;
            if(row[AutoDistance]<nearest) {nearest=row[AutoDistance];remembered=i;}
        }
        if(remembered!=autonomous_none) {
            const auto &row=observation.objects[remembered];
            steer(std::atan2(row[AutoRight],row[AutoForward]),
                  std::atan2(row[AutoUp],std::hypot(row[AutoForward],row[AutoRight]))-self[AutoPitch]);
        } else steer(.35f,-self[AutoPitch]);
        return action;
    }
    const auto &row=observation.objects[focus];
    const auto frame=space.frame(feet,self[AutoYaw]);
    auto point=space.exp(feet,frame.north*row[AutoForward]+frame.east*row[AutoRight]+frame.up*row[AutoUp]);
    if(style!=WeaponStyle::Blade && attack.flight_speed>0) {
        const auto velocity=frame.north*row[AutoObjectVelocityForward]+frame.east*row[AutoObjectVelocityRight]+frame.up*row[AutoObjectVelocityUp];
        point=space.exp(point,space.transport(feet,point,velocity)*(row[AutoDistance]/attack.flight_speed));
    }
    const bool siege=experimental_siege&&style==WeaponStyle::Siege;
    const auto from=space.offset(feet,0,style==WeaponStyle::Blade?1.25:siege?2.4:1.45,0);
    point=space.offset(point,0,style==WeaponStyle::Staff?1.2:1.1,0);
    const auto aim_frame=space.frame(from,self[AutoYaw]);
    const auto direction=space.log(from,point);
    const double right=space.dot(direction,aim_frame.east),forward=space.dot(direction,aim_frame.north);
    const float yaw=static_cast<float>(std::atan2(right,forward));
    double pitch=std::atan2(space.dot(direction,aim_frame.up),std::hypot(right,forward));
    if(style==WeaponStyle::Bow||siege) {
        const double horizontal=space.dist(space.ground(from),space.ground(point))*space.normal_scale(from);
        const double rise=space.height(point)-space.height(from),reach=std::max(.01,attack.range);
        const double drop=4*std::max(siege?.6:.04,reach*attack.arc)*std::pow(horizontal/reach,2);
        pitch=std::atan2(2*(rise+drop),horizontal+std::sqrt(std::max(0.,horizontal*horizontal-4*drop*(rise+drop))));
    }
    const float error_pitch=static_cast<float>(pitch)-self[AutoPitch];
    steer(yaw,error_pitch);
    const float reach=self[AutoAbilityBegin+27];
    if(row[AutoDistance]>reach*.85f && row[AutoDistance]>1.f) {
        const float length=std::hypot(row[AutoForward],row[AutoRight]);
        if(length>0) action.move={.7f*row[AutoForward]/length,.7f*row[AutoRight]/length};
    }
    const float tolerance=style==WeaponStyle::Blade?.18f:.035f;
    if(std::abs(yaw)>tolerance || std::abs(error_pitch)>tolerance) return action;
    const auto phase=static_cast<WeaponPhase>(static_cast<unsigned>(self[AutoAbilityBegin+25]));
    if(phase==WeaponPhase::Draw || phase==WeaponPhase::Charge || phase==WeaponPhase::Load) {
        const double full=phase==WeaponPhase::Draw?bow_draw_time:phase==WeaponPhase::Load?siege_load_time:magic_charge_time;
        if(self[AutoDraw]>=full-.001) weapon(Intent::Release);
    } else if(siege) weapon(Intent::Bombard);
    else if(healing) weapon(Intent::Heal);
    else if(style==WeaponStyle::Focus) weapon(Intent::Quick);
    else if(observation.weapon_mask&(1U<<static_cast<unsigned>(Intent::Primary))) weapon(Intent::Primary);
    else weapon(Intent::Secondary);
    action.triggers &= observation.trigger_mask;
    return action;
}
}
