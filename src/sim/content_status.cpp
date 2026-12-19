#include "sim/world.hpp"
#include <cmath>

namespace curved {
CombatEffect World::make_content_effect(const CombatStatus &s,Handle source,const CombatOperation *op,std::string_view ability) const {
    const auto *caster=inspect(source);
    const double duration=op && op->duration>0?op->duration:s.duration;
    double amount=op && op->amount>0?op->amount:s.amount;
    const auto scale=op && op->scale!=CombatScale::None?op->scale:s.scale;
    if(caster) amount*=scale==CombatScale::Healing?caster->values.effective(Value::HealMultiplier):
                       scale==CombatScale::Damage?caster->values.effective(Value::DamageMultiplier):1.;
    const double factor=op && op->factor!=1?op->factor:s.factor;
    const double radius=op && op->radius>0?op->radius:s.radius;
    const unsigned stacks=op && op->charges>1?op->charges:s.charges;
    CombatEffect e{.id=s.observation_id,.expires=duration>0?stats_.ticks+combat_ticks(duration)+(s.inclusive_end?1:0):0,
        .stacks=stacks,.data={amount,0.},.source=source.ref,.definition_id=s.id,.ability_id=ability};
    if(s.period>0) {
        e.next_pulse=stats_.ticks+combat_ticks(s.first_pulse);
        e.data[1]=double(e.next_pulse)*limits::step;
    }
    if(s.reaction==CombatReaction::Redirect) e.data={factor,amount};
    if(s.reaction==CombatReaction::HealAndPass) e.data={amount,radius};
    if(op && op->factor!=1) e.modifier_factor=op->factor;
    return e;
}
bool World::stage_content_status(ActorValues &values,std::vector<CombatEffect> &buffs,std::vector<CombatEffect> &debuffs,
                                 const CombatStatus &s,CombatEffect &e) const {
    if(!e.active(stats_.ticks) || !e.stacks || e.stacks>s.max_stacks ||
       (e.source && ((e.source>>32)!=epoch() || !(e.source&0xffffffffU))) ||
       !std::ranges::all_of(e.data,[](double v){return std::isfinite(v);})) return false;
    auto &list=s.beneficial?buffs:debuffs;
    const auto &opposing=s.beneficial?debuffs:buffs;
    if(std::ranges::any_of(opposing,[&](const auto &old){return old.id==e.id && old.active(stats_.ticks);})) return false;
    // Source scope keeps distinct instances; actor scope replaces competing casters.
    for(auto it=list.begin();it!=list.end();) {
        if(!it->active(stats_.ticks) || (it->id==e.id && (s.scope==CombatStackScope::Actor || it->source==e.source))) {
            if(const auto *old=combat_status(catalog_,it->id)) values.remove(status_modifier_source(*old,it->source));
            if(it->id==e.id && it->source==e.source && it->active(stats_.ticks)) {
                if(s.refresh==CombatRefresh::Refresh) {
                    const auto expiry=e.expires; e=*it; e.expires=expiry;
                } else if(s.refresh==CombatRefresh::Add) e.stacks=std::min(s.max_stacks,e.stacks+it->stacks);
            }
            it=list.erase(it);
        } else ++it;
    }
    for(auto modifier:s.modifiers) {
        modifier.source=status_modifier_source(s,e.source); modifier.expires=e.expires;
        modifier.additive*=e.stacks;
        modifier.multiplier=std::pow(e.modifier_factor>=0?e.modifier_factor:modifier.multiplier,e.stacks);
        if(!values.add(std::move(modifier))) return false;
    }
    list.push_back(e);
    return true;
}
void World::commit_content_status(Actor &actor,const CombatStatus &s,CombatEffect effect) {
    // Repeating a preflight against these private copies cannot expose a partial modifier.
    auto values=actor.values; auto buffs=actor.buffs; auto debuffs=actor.debuffs;
    if(!stage_content_status(values,buffs,debuffs,s,effect)) return;
    actor.values=std::move(values);actor.buffs=std::move(buffs);actor.debuffs=std::move(debuffs);
    if(s.disable_actions) {
        actor.sap_until=0;
        for(const auto &e:actor.debuffs) if(e.active(stats_.ticks))
            if(const auto *definition=combat_status(catalog_,e.id);definition && definition->disable_actions)
                actor.sap_until=std::max(actor.sap_until,e.expires?double(e.expires)*limits::step:time()+3600.);
        actor.weapon={};actor.guard_raise=actor.combat_rune_hold_until=0;
        if(actor.handle==possessed_) rune_placing_=false;
    }
    if(s.beneficial) note_combat_support(actor,effect.source);else note_hostile_effect(actor,effect.source);
}
bool World::apply_content_status(Handle target,std::string_view id,Handle source) {
    auto *actor=entities_.get(target);const auto *s=combat_status(catalog_,id);
    const auto *caster=source?inspect(source):nullptr;
    if(!actor || !s || (source && !caster) || (s->healable && !can_receive_healing(*actor)) ||
       (!s->beneficial && actor->god) || (caster && relation(caster->faction,actor->faction)!=(s->beneficial?1:-1))) return false;
    auto e=make_content_effect(*s,source);
    auto values=actor->values;auto buffs=actor->buffs;auto debuffs=actor->debuffs;
    if(!stage_content_status(values,buffs,debuffs,*s,e)) return false;
    commit_content_status(*actor,*s,make_content_effect(*s,source));
    return true;
}
void World::remove_content_status(Actor &actor,const CombatEffect &effect) {
    const auto *s=combat_status(catalog_,effect.id);if(!s) return;
    actor.values.remove(status_modifier_source(*s,effect.source));
    if(s->disable_actions) {
        actor.sap_until=0;
        for(const auto &e:actor.debuffs) if((e.id!=effect.id || e.source!=effect.source) && e.active(stats_.ticks))
            if(const auto *other=combat_status(catalog_,e.id);other && other->disable_actions)
                actor.sap_until=std::max(actor.sap_until,e.expires?double(e.expires)*limits::step:time()+3600.);
    }
}
void World::break_content_statuses(Actor &actor) {
    std::vector<CombatEffect> removed;
    for(const auto &e:actor.debuffs) if(const auto *s=combat_status(catalog_,e.id);s && s->break_on_damage) removed.push_back(e);
    for(const auto &e:removed) clear_combat_effect(actor.handle,e.id,e.source);
}
} // namespace curved
