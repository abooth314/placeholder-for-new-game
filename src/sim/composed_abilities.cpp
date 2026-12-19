#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include <cmath>
#include <numeric>
#include <set>

namespace curved {
namespace {
bool preparing(const Actor &a) {
    return a.weapon.phase==WeaponPhase::Blade || a.weapon.phase==WeaponPhase::Charge ||
           a.weapon.phase==WeaponPhase::Draw || a.weapon.phase==WeaponPhase::Load || a.combat_rune_hold_until>0;
}
double scaled(const Actor &a,double amount,CombatScale scale) {
    return amount*(scale==CombatScale::Damage?a.values.effective(Value::DamageMultiplier):
                   scale==CombatScale::Healing?a.values.effective(Value::HealMultiplier):1.);
}
struct Preview {
    ActorValues values;
    std::vector<CombatEffect> buffs,debuffs;
    explicit Preview(const Actor &a):values(a.values),buffs(a.buffs),debuffs(a.debuffs) {}
};
struct Action {
    const CombatOperation *operation;
    Handle target;
    h3::Vec point;
    double amount;
    CombatEffect status{};
    RuneSite site{};
    std::optional<GroundRune> rune{};
};
}
bool World::execute_combat_plan(Actor &actor,const AbilityDef &ability,const CombatAbility &program,
                                Handle target,unsigned slot,bool planned,bool contact) {
    const auto origin=actor.position;
    const auto source=actor.handle;
    const auto faction=actor.faction;
    const auto credit=combat_credit(actor);
    const auto &h=terrain_.space();
    const auto &unit=catalog_.units.at(actor.base);
    const auto &operations=contact?program.contact:program.operations;
    std::vector<CombatPlanEntry> entries;
    if(!contact && program.script) {
        combat_content_error_.clear();
        try {
            auto it=combat_scripts_.find(program.id);
            if(it==combat_scripts_.end()) it=combat_scripts_.emplace(program.id,std::make_unique<CombatScriptVm>(program)).first;
            const auto *recipient=inspect(target);
            entries=it->second->plan({source.ref,target.ref,recipient?recipient->values.health():actor.values.health(),
                                      recipient?recipient->values.effective(Value::MaxHealth):actor.values.effective(Value::MaxHealth)});
        } catch(const std::exception &error) { combat_content_error_=error.what();return false; }
    } else {
        for(unsigned i=0;i<operations.size();++i) entries.push_back({i});
    }
    if(entries.empty() || entries.size()>16) return false;
    // All admission happens before any outcome, sound, gesture, cost or cooldown.
    // ActorValues copies include the real 16-contribution capacity and clamp rules.
    std::map<RefId,Preview> previews;
    const auto preview=[&](const Actor &a)->Preview & {return previews.try_emplace(a.handle.ref,a).first->second;};
    auto &caster_preview=preview(actor);
    if(!contact && ability.cost>0 && !actor.god) {
        const auto pool=program.resource?program.resource:actor.values.ability_pool(); if(!pool) return false;
        const auto value=pool_values[static_cast<unsigned>(*pool)].current;
        if(caster_preview.values.effective(value)+1e-9<ability.cost) return false;
        caster_preview.values.drain(value,ability.cost);
    }
    std::vector<Action> actions;
    bool motion=false,field=false;
    std::set<unsigned> selected;
    for(const auto entry:entries) {
        if(entry.operation>=operations.size() || !selected.insert(entry.operation).second) return false;
        const auto &op=operations[entry.operation];
        std::vector<Handle> recipients;
        const bool area=op.selection==CombatSelection::Allies || op.selection==CombatSelection::Hostiles;
        if(op.selection==CombatSelection::Self) recipients.push_back(source);
        else if(op.selection==CombatSelection::Target) {if(!target) return false;recipients.push_back(target);}
        else for(const auto handle:spatial_.query(origin,op.radius+.5,h)) {
            const auto *candidate=inspect(handle);
            if(candidate && relation(faction,candidate->faction)==(op.selection==CombatSelection::Allies?1:-1) &&
               !(op.selection==CombatSelection::Hostiles && candidate->god) && h.dist(origin,candidate->position)<=op.radius &&
               ward_in_reach(actor,*candidate,op.radius+.5)) recipients.push_back(handle);
        }
        std::sort(recipients.begin(),recipients.end(),[](Handle a,Handle b){return a.ref<b.ref;});
        for(const auto handle:recipients) {
            const auto *recipient=inspect(handle);
            if(!recipient) return false;
            auto &state=preview(*recipient);
            Action action{&op,handle,recipient->position,scaled(actor,op.amount,op.scale)};
            switch(op.action) {
            case CombatAction::Damage:
                if(!can_damage_actor(*recipient,faction) || recipient->god || action.amount<=0) {if(area) continue;return false;}
                // Native shield, armor, hit credit and attributed death remain at commit.
                break;
            case CombatAction::Heal:
                if(relation(faction,recipient->faction)!=1 || !can_receive_healing(*recipient) || action.amount<=0 ||
                   (state.values.health()>=state.values.effective(Value::MaxHealth) && healing_absorb(*recipient)<=0)) {
                    if(area) continue;return false;
                }
                state.values.heal(action.amount);
                break;
            case CombatAction::Restore:
                if(relation(faction,recipient->faction)!=1) {if(area) continue;return false;}
                if(op.value==Value::HealthCurrent) {
                    if(!can_receive_healing(*recipient) || (state.values.health()>=state.values.effective(Value::MaxHealth) && healing_absorb(*recipient)<=0)) {
                        if(area) continue;return false;
                    }
                    state.values.heal(action.amount);
                } else if(state.values.restore(op.value,action.amount)<=0) {if(area) continue;return false;}
                break;
            case CombatAction::Status: {
                const auto *definition=combat_status(catalog_,op.status);
                if(!definition || (definition->healable && !can_receive_healing(*recipient)) ||
                   (!definition->beneficial && recipient->god)) {if(area) continue;return false;}
                if(relation(faction,recipient->faction)!=(definition->beneficial?1:-1)) return false;
                action.status=make_content_effect(*definition,source,&op,program.id);
                if(!stage_content_status(state.values,state.buffs,state.debuffs,*definition,action.status)) return false;
                break;
            }
            case CombatAction::ClearStatus: {
                const auto *definition=combat_status(catalog_,op.status); if(!definition) return false;
                auto &list=definition->beneficial?state.buffs:state.debuffs;
                const auto found=std::ranges::find_if(list,[&](const auto &e){return e.id==definition->observation_id && e.source==source.ref && e.active(stats_.ticks);});
                if(found==list.end()) return false;
                state.values.remove(status_modifier_source(*definition,found->source));list.erase(found);
                break;
            }
            case CombatAction::Interrupt:
                if(op.only_preparing && !preparing(*recipient)) continue;
                break;
            case CombatAction::Dispel:
                if(!can_purify(*recipient)) {if(area) continue;return false;}
                break;
            case CombatAction::MoveSupported: {
                if(motion || !unit.has(Capability::Move)) return false; motion=true;
                std::optional<h3::Vec> destination;
                const auto yaw=actor.facing_requested && !planned?actor.facing_yaw:actor.yaw;
                if(op.motion==CombatMotion::Forward) {
                    const auto base=h.ground(origin);
                    destination=ability_step(actor,h.exp(base,h.frame(base,h.transport_yaw(origin,base,yaw)).north*op.range),op.range);
                } else {
                    const auto *anchor=inspect(target); if(!anchor) return false;
                    const double gap=unit.radius+catalog_.units.at(anchor->base).radius+.20;
                    const bool front=op.motion==CombatMotion::AllyFront;
                    const double angle=front?yaw:anchor->yaw;
                    if(front) destination=ability_step(actor,h.offset(anchor->position,0,0,gap,angle),op.range);
                    for(const double side:{-1.,1.}) if(!destination)
                        destination=ability_step(actor,h.offset(anchor->position,side*gap,0,front?.68*gap:-.35*gap,angle),op.range);
                }
                if(!destination) return false;action.point=*destination;
                break;
            }
            case CombatAction::Leap:
                if(motion || !unit.has(Capability::Move) || !unit.has(Capability::Jump) || actor.water.swimming() ||
                   actor.values.effective(Value::JumpSpeed)<=0 || actor.values.effective(Value::MoveSpeed)<=0 ||
                   actor.sap_until>time() || actor.airborne || actor.step_target ||
                   !(actor_supported(actor)||(actor.contact_support && contact_supported(actor,unit.radius)))) return false;
                motion=true;
                break;
            case CombatAction::RaiseGuard:
                if(!unit.has(Capability::Shield) || actor.guard_broken_until>time()) return false;
                break;
            case CombatAction::Conceal:
                if(actor.sneaking || actor.sprinting || actor.combat_objective.duty==CombatDuty::Carry || !actor_supported(actor)) return false;
                break;
            case CombatAction::PrimeArrow: if(!unit.has(Capability::Projectile) || program.contact.empty()) return false;break;
            case CombatAction::PrimeMelee: if(!unit.has(Capability::Melee) || program.contact.empty()) return false;break;
            case CombatAction::Field:
                if(field || !actor_supported(actor) || consecrations_.size()>=limits::runes) return false;
                field=true;action.site={origin};
                if(const auto footing=authored_footing(origin);footing && footing->object) {
                    action.site.support=footing->object->handle;action.site.patch=footing->surface;
                }
                break;
            case CombatAction::Detonate: {
                if(motion || !can_detonate_rune(actor,op.range,planned,target)) return false;motion=true;
                const auto it=std::ranges::find(runes_,source.ref,&GroundRune::caster);
                if(it==runes_.end()) return false;action.rune=*it; action.point=it->site.position;
                break;
            }
            }
            actions.push_back(std::move(action));
            if(actions.size()>1024) return false;
        }
    }
    if(actions.empty()) return false;
    // No callback, simulation step or external write intervenes between preflight
    // and commit. Optional secondary recipients that die during a committed damage
    // reaction are skipped; a committed plan never reports rejection afterward.
    if(!contact && ability.cost>0) {
        const auto pool=*(program.resource?program.resource:actor.values.ability_pool());
        if(pool==Pool::Mana) spend_cast(actor,ability.cost);
        else if(!actor.god) actor.values.drain(pool_values[static_cast<unsigned>(pool)].current,ability.cost);
    }
    std::set<const CombatOperation *> emitted;
    for(const auto &action:actions) {
        const auto &op=*action.operation;
        auto *recipient=entities_.get(action.target);
        if(!recipient) continue;
        bool effect=true;
        switch(op.action) {
        case CombatAction::Damage:
            strike_actor(action.target,action.amount,op.damage_type,faction,source.ref,origin,0,credit);break;
        case CombatAction::Heal:
            ability_heal(*recipient,action.amount,ability.kind,source,op.link?std::optional{origin}:std::nullopt,program.id);
            effect=false;break;
        case CombatAction::Restore:
            if(op.value==Value::HealthCurrent) ability_heal(*recipient,action.amount,ability.kind,source,{},program.id);
            else {recipient->values.restore(op.value,action.amount);note_combat_support(*recipient,source.ref);}
            break;
        case CombatAction::Status: commit_content_status(*recipient,*combat_status(catalog_,op.status),action.status);break;
        case CombatAction::ClearStatus: clear_combat_effect(action.target,combat_status(catalog_,op.status)->observation_id,source.ref);effect=false;break;
        case CombatAction::Interrupt:
            recipient->weapon={};recipient->combat_rune_hold_until=0;
            recipient->stagger_until=std::max(recipient->stagger_until,time()+op.duration);
            if(action.target==possessed_) rune_placing_=false;
            break;
        case CombatAction::Dispel: purify_ability(*recipient);note_combat_support(*recipient,source.ref);break;
        case CombatAction::MoveSupported: commit_ability_step(*recipient,action.point);break;
        case CombatAction::Leap: {
            jump(source);
            recipient->vertical_speed=std::min(recipient->vertical_speed,op.vertical_speed);
            const auto yaw=actor.facing_requested && !planned?actor.facing_yaw:actor.yaw;
            recipient->air_velocity=h.frame(origin,yaw).north*(-op.range*limits::body_gravity/(2*recipient->vertical_speed));
            break;
        }
        case CombatAction::RaiseGuard:
            recipient->intervene_until=time()+op.duration;recipient->guard_raise=1.;
            if(const auto *ally=inspect(target)) note_combat_support(*ally,source.ref);
            effect=false;break;
        case CombatAction::Conceal:
            recipient->sneaking=true;recipient->sneak_changed_at=time();recipient->camouflage_until=time()+op.duration;
            recipient->camouflage_slot=slot;effect=false;break;
        case CombatAction::PrimeArrow: recipient->primed_arrow=&ability;recipient->primed_arrow_until=time()+op.duration;effect=false;break;
        case CombatAction::PrimeMelee: recipient->primed_poison=&ability;recipient->primed_poison_until=time()+op.duration;effect=false;break;
        case CombatAction::Field:
            consecrations_.push_back({action.site,source,next_ground_effect_id_++,time()+op.duration,time()+op.first_pulse,
                op.radius,action.amount,credit,program.id,op.damage_type,op.period});break;
        case CombatAction::Detonate: {
            const auto it=std::ranges::find(runes_,source.ref,&GroundRune::caster);
            if(it!=runes_.end()) runes_.erase(it);
            burst_rune(*action.rune);break;
        }
        }
        if(effect && op.impact && (!op.impact_once || emitted.insert(&op).second))
            ability_effect(ability.kind,AbilityStage::Impact,source,faction,op.impact_at_source?origin:action.point,
                op.selection==CombatSelection::Target?action.target:Handle{},op.link?std::optional{origin}:std::nullopt,
                op.action==CombatAction::Detonate?combat_number(catalog_,"rune.blast_radius",4.):op.radius,
                op.action==CombatAction::Field?op.duration:.62,program.id);
    }
    if(!contact) if(auto *caster=entities_.get(source)) {
        caster->ability_ready_at[slot]=(program.cooldown_after_conceal?caster->camouflage_until:time())+
            ability.cooldown*caster->values.effective(Value::CooldownMultiplier);
        caster->ability_cooldown_duration[slot]=std::max(0.,caster->ability_ready_at[slot]-time());
        begin_ability_gesture(*caster,ability.kind,.55,program.id);
        ability_effect(ability.kind,AbilityStage::Cast,source,faction,origin,{}, {},0,.62,program.id);
    }
    return true;
}
} // namespace curved
