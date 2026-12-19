#include "sim/typed_observation.hpp"
#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include "ai/typed_policy.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
float number(double x) { return std::isfinite(x)?static_cast<float>(x):0.f; }
double phase_duration(const Actor &a,const UnitDef &u,const AttackDef &attack) {
    switch(a.weapon.phase) {
    case WeaponPhase::Blade: return a.weapon.ready_at;
    case WeaponPhase::Draw: return bow_draw_time;
    case WeaponPhase::Load: return siege_load_time;
    case WeaponPhase::Charge: return magic_charge_time;
    case WeaponPhase::Recover: return weapon_recovery(u,attack);
    default: return 0;
    }
}
std::uint64_t identity(std::string_view name) {
    std::uint64_t hash=14695981039346656037ULL;for(unsigned char c:name) hash=(hash^c)*1099511628211ULL;return hash;
}
}
combat_ai::TypedObjectFacts observe_typed_actor(const Actor &a,const UnitDef &u,const AttackDef &attack,std::uint64_t tick) {
    combat_ai::TypedObjectFacts f;f.valid=f.actor=f.state_known=f.orientation_known=f.velocity_known=1;
    f.identity=a.handle.ref;f.stamina_capacity=number(a.values.effective(Value::MaxStamina));
    f.capabilities=u.capabilities;
    f.windup_duration=a.weapon.phase==WeaponPhase::Blade?number(blade_windup(a.weapon)):0;
    f.recovery_duration=a.weapon.phase==WeaponPhase::Recover?number(weapon_recovery(u,attack)):0;
    f.phase_duration=number(phase_duration(a,u,attack));
    f.windup_known=f.windup_duration>0;f.recovery_known=f.recovery_duration>0;f.phase_known=f.phase_duration>0;
    f.in_combat=a.combat_state.active(tick);
    if(f.in_combat) f.combat_seconds=number(a.combat_state.seconds(tick));else f.idle_seconds=number(a.combat_state.idle_seconds(tick));
    return f;
}
void World::observe_typed_body(Actor &pilot,Actor &body,combat_ai::Sample &sample) {
    using namespace combat_ai;
    auto &o=sample.autonomous_observation;auto &f=o.typed.self;const auto &s=o.self;
    const auto &unit=catalog_.units.at(body.base);const auto &attack=catalog_.attacks.at(unit.attack);
    f.valid=1;const auto pool=body.values.ability_pool();f.resource=pool?static_cast<unsigned>(*pool)+1:0;
    f.capabilities=unit.capabilities;
    f.faction=static_cast<std::uint64_t>(pilot.faction)+1;
    f.water_present=water_column(body.position).present;f.water_mode=static_cast<unsigned>(body.water.mode);
    f.submerged=body.water.mouth_wet;f.breath_capacity=number(water::Rules{}.breath_seconds);
    const auto &previous=body.autonomous_outcome;
    f.measurement_known=previous.command_tick!=0 && previous.measured_tick>=previous.command_tick;
    f.measurement_seconds=f.measurement_known?number((previous.measured_tick-previous.command_tick+1)*limits::step):0;
    AutonomousAction requested;requested.weapon=previous.weapon;requested.triggers=previous.triggers;requested.semantic_requests=previous.semantic_requests;
    AutonomousAction accepted;accepted.weapon=previous.weapon_accepted?previous.weapon:0;accepted.triggers=previous.accepted_triggers;
    accepted.semantic_requests=previous.accepted_semantic_requests;
    f.requested=typed_action_requests(requested);f.accepted=typed_action_requests(accepted);
    const auto timer=[&](unsigned slot,double remaining,double duration,bool active) {
        f.timers[slot]={number(remaining),number(duration),duration>0?1U:0U,active?1U:0U};
    };
    timer(TypedMount,s[AutoMountTime],body.mount.casting()?limits::mount_cast_ticks*limits::step:0,body.mount.casting());
    timer(TypedWindup,s[AutoWindup],body.weapon.phase==WeaponPhase::Blade?blade_windup(body.weapon):0,s[AutoWindup]>0);
    timer(TypedRecovery,s[AutoRecovery],body.weapon.phase==WeaponPhase::Recover?weapon_recovery(unit,attack):0,s[AutoRecovery]>0);
    const double phase=phase_duration(body,unit,attack);
    timer(TypedWeaponPhase,std::max(0.,phase-body.weapon.elapsed),phase,body.weapon.phase!=WeaponPhase::Idle);
    timer(TypedDisable,s[AutoDisabled],0,s[AutoDisabled]>0);timer(TypedRecoil,s[AutoRecoil],0,s[AutoRecoil]>0);
    for(unsigned slot=0;slot<3;++slot) {
        const double remaining=std::max(0.,body.ability_ready_at[slot]-time());
        timer(TypedAbility0+slot,remaining,body.ability_cooldown_duration[slot],remaining>0);
        auto &a=f.abilities[slot];
        if(const auto *definition=class_ability(unit,slot)) {
            const auto *program=combat_ability(catalog_,definition->id);
            const auto resource=program && program->resource?program->resource:body.values.ability_pool();
            a.present=a.cost_known=1;a.cost=number(definition->cost);a.cooldown=number(definition->cooldown);
            a.resource=resource?static_cast<unsigned>(*resource)+1:0;a.kind=static_cast<unsigned>(definition->kind);a.identity=identity(definition->id);
            if(resource) { const auto &p=pool_values[static_cast<unsigned>(*resource)];a.capacity=number(body.values.effective(p.capacity));a.current=number(body.values.effective(p.current)); }
        } else if(const auto *definition=extra_ability(unit,slot)) {
            a.present=a.cost_known=1;a.cost=number(definition->mana_cost);a.resource=a.cost>0?static_cast<unsigned>(Pool::Mana)+1:0;
            a.capacity=number(body.values.effective(Value::MaxMana));a.current=number(body.values.mana());a.identity=identity(definition->id);
        }
    }
    auto &primary=f.abilities[3];primary.present=1;primary.cost_known=1;primary.cost=number(attack.mana_cost);
    primary.resource=attack.mana_cost>0?static_cast<unsigned>(Pool::Mana)+1:0;primary.identity=identity(attack.id);
    primary.capacity=number(body.values.effective(Value::MaxMana));primary.current=number(body.values.mana());
    timer(TypedPrimaryCooldown,body.cooldown,0,body.cooldown>0);
    timer(TypedSecondaryCooldown,std::max(0.,body.secondary_ready_at-time()),0,body.secondary_ready_at>time());
    timer(TypedRuneHold,std::max(0.,body.combat_rune_hold_until-time()),body.combat_rune_hold_until>time()?combat_number(catalog_,"rune.combat_hold",3.):0,body.combat_rune_hold_until>time());
    f.in_combat=body.combat_state.active(stats_.ticks);
    if(f.in_combat) f.combat_seconds=number(body.combat_state.seconds(stats_.ticks));else f.idle_seconds=number(body.combat_state.idle_seconds(stats_.ticks));
}
} // namespace curved
