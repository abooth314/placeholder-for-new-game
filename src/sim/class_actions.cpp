#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include "content/audio_content.hpp"
#include <cmath>

namespace curved {
namespace {
bool preparing(const Actor &actor) {
    return actor.weapon.phase == WeaponPhase::Blade || actor.weapon.phase == WeaponPhase::Charge ||
           actor.weapon.phase == WeaponPhase::Draw || actor.weapon.phase == WeaponPhase::Load || actor.combat_rune_hold_until > 0;
}
}
const AbilityDef *World::class_ability(const UnitDef &unit, unsigned slot) const {
    if (slot >= unit.extra_abilities.size() || unit.extra_abilities[slot].empty()) return nullptr;
    const auto it = catalog_.abilities.find(unit.extra_abilities[slot]);
    return it == catalog_.abilities.end() ? nullptr : &it->second;
}
const AbilityDef *World::class_ability(const Actor &actor, AbilityKind kind) const {
    const auto &unit = catalog_.units.at(actor.base);
    for (unsigned slot = 0; slot < unit.extra_abilities.size(); ++slot)
        if (const auto *a = class_ability(unit, slot); a && a->kind == kind) return a;
    return nullptr;
}
void World::begin_ability_gesture(Actor &actor, AbilityKind kind, double duration, std::string_view id) {
    if (id.empty()) id = ability_identity(kind);
    const auto *p = combat_ability(catalog_, id);
    actor.ability_gesture = {kind, time(), time() + duration, p ? std::string_view(p->presentation_id) : id};
}
void World::ability_effect(AbilityKind kind, AbilityStage stage, Handle source, int faction, h3::Vec point,
                           Handle recipient, std::optional<h3::Vec> origin, double radius, double life, std::string_view id) {
    if (fast_forward_) return;
    if (id.empty()) id = ability_identity(kind);
    const auto *program = combat_ability(catalog_, id);
    const auto presentation = program ? std::string_view(program->presentation_id) : id;
    if (effects_.size() < limits::effects)
        effects_.push_back({point, Feedback::Ability, faction, 0, life, recipient, origin, kind, stage, radius, source, presentation});
    else ++stats_.effect_overflow;
    const auto *caster = inspect(source);
    const bool subtle = program && (program->subtle || (program->subtle_when_sneaking && caster && caster->sneaking));
    if (subtle && source != possessed_) return;
    const auto cue = ability_cue(catalog_, id, stage);
    if (!cue.empty()) sound(cue, subtle ? h3::Vec{} : point, stage == AbilityStage::Cast ? .8f : .75f);
}
bool World::class_ability_ready(const Actor &actor, unsigned slot, const AbilityDef &ability) const {
    const auto *p = combat_ability(catalog_, ability.id);
    if (!p || slot >= actor.ability_ready_at.size() || !combat || !actor.values.alive() || actor.mount.traveling() ||
        actor.action_disabled(time()) || actor.weapon.phase != WeaponPhase::Idle || actor.airborne || actor.step_target ||
        actor.ability_ready_at[slot] > time() || (actor.guard_raise > .4 && !p->while_guarding)) return false;
    const auto &unit = catalog_.units.at(actor.base);
    if (!combat_equipment_compatible(unit, catalog_.attacks.at(unit.attack), *p)) return false;
    const auto pool = p->resource ? p->resource : actor.values.ability_pool();
    if (ability.cost > 0 && (!pool || (!actor.god &&
        actor.values.effective(pool_values[static_cast<unsigned>(*pool)].current) + 1e-9 < ability.cost))) return false;
    if (ability.cost > 0 && !actor.values.has_pool(pool_values[static_cast<unsigned>(*pool)].current)) return false;
    for (const auto gate : p->gates) switch (gate) {
    case CombatGate::GuardIntact: if (actor.guard_broken_until > time()) return false; break;
    case CombatGate::Quiet:
        if (actor.sneaking || actor.sprinting || actor.camouflage_quiet_until > time() || actor.combat_state.active(stats_.ticks) ||
            actor.combat_objective.duty == CombatDuty::Carry || !supported(actor.position, unit.radius)) return false;
        break;
    case CombatGate::ArrowUnprimed: if (actor.primed_arrow && actor.primed_arrow_until > time()) return false; break;
    case CombatGate::MeleeUnprimed: if (actor.primed_poison && actor.primed_poison_until > time()) return false; break;
    case CombatGate::Sneaking: if (!actor.sneaking || actor.camouflage_until) return false; break;
    case CombatGate::Revealed: if (actor.sneaking) return false; break;
    case CombatGate::Mobile:
        if (actor.values.effective(Value::MoveSpeed) <= 0 || (actor.handle == possessed_ && player_noclip())) return false;
        break;
    case CombatGate::Charge: {
        const auto *status = combat_status(catalog_, p->charge_status);
        if (!status || !std::ranges::any_of(actor.buffs, [&](const auto &e) {
                return e.id == status->observation_id && e.active(stats_.ticks); })) return false;
        break;
    }
    }
    return true;
}
Handle World::ability_target(const Actor &actor, const AbilityDef &ability, Handle requested, bool planned) const {
    const auto *p = combat_ability(catalog_, ability.id);
    if (!p || p->target.relation == CombatTargetRule::Relation::None) return {};
    const auto &rule = p->target;
    const bool hostile = rule.relation == CombatTargetRule::Relation::Hostile;
    const auto &h = terrain_.space();
    const bool aimed = !requested && !planned &&
        (actor.controller == Controller::Player || autonomous_policy(actor.handle)) && actor.facing_requested;
    const auto eye = h.offset(actor.position, 0, character_eye_height - (actor.sneaking ? sneak_crouch : 0.), 0);
    const auto frame = h.frame(eye, h.transport_yaw(actor.position, eye, actor.facing_requested ? actor.facing_yaw : actor.yaw));
    const auto look = frame.north * std::cos(actor.facing_pitch) + frame.up * std::sin(actor.facing_pitch);
    const auto score = [&](const Actor &candidate) -> std::optional<double> {
        const bool self = candidate.handle == actor.handle;
        if ((self && (hostile || !rule.self)) || relation(actor.faction, candidate.faction) != (hostile ? -1 : 1) ||
            (hostile && (candidate.god || !sees_actor(actor, candidate))) ||
            h.dist(actor.position, candidate.position) > ability.range) return {};
        const auto chest = h.offset(candidate.position, 0, candidate.sneaking ? .91 : 1.18, 0);
        if (!self && !line_of_sight(eye, chest)) return {};
        if (rule.unaware && (candidate.sap_until > time() || sees_actor(candidate, actor))) return {};
        if (rule.dispellable && !can_purify(candidate)) return {};
        if (rule.healable && !can_receive_healing(candidate)) return {};
        const double health = candidate.values.health() / candidate.values.effective(Value::MaxHealth);
        if (rule.injured && health >= 1 && healing_absorb(candidate) <= 0) return {};
        if (aimed && !self) {
            const auto direction = h.log(eye, chest); const double distance = h.norm(direction);
            const double alignment = h.dot(look, direction) / std::max(.01, distance);
            if (alignment < (hostile ? .89 : .94)) return {};
            return 1 - alignment + .002 * distance;
        }
        if (aimed) return 1.;
        if (planned && health > rule.bot_health) return {};
        return hostile ? h.dist(actor.position, candidate.position) : health;
    };
    if (requested) { const auto *candidate = inspect(requested); return candidate && score(*candidate) ? requested : Handle{}; }
    if (!aimed && !planned) return rule.self && !hostile && score(actor) ? actor.handle : Handle{};
    Handle best; double rank = 2 * std::max(1., ability.range);
    for (const auto handle : spatial_.query(actor.position, ability.range + 1., h))
        if (const auto *candidate = inspect(handle))
            if (const auto next = score(*candidate); next && (*next < rank || (*next == rank && handle.ref < best.ref))) {
                best = handle; rank = *next;
            }
    return best;
}
std::optional<h3::Vec> World::ability_step(const Actor &actor, h3::Vec destination, double range) const {
    const auto &h = terrain_.space();
    if (!supported(actor.position, catalog_.units.at(actor.base).radius) || actor.values.effective(Value::MoveSpeed) <= 0) return {};
    const auto base = h.ground(actor.position), end = h.ground(destination);
    const double distance = h.dist(base, end);
    if (distance < .18 || distance > range + .02) return {};
    const auto radius = catalog_.units.at(actor.base).radius;
    const int samples = static_cast<int>(std::ceil(distance / .16)); auto here = actor.position;
    const auto objects = structures_.query(actor.position, range + radius + 2.);
    for (int i = 1; i <= samples; ++i) {
        const auto there = walking_surface(h.interpolate(base, end, static_cast<double>(i) / samples), here, radius, nullptr, &objects);
        if (!there || !position_clear(*there, radius, actor.handle)) return {};
        here = *there;
    }
    if (actor.controller != Controller::Player && actor.tactical_order && actor.tactical_order->leash > 0 &&
        !combat_policy_owns(actor) && h.dist(here, actor.tactical_order->destination) > actor.tactical_order->leash) return {};
    return here;
}
void World::commit_ability_step(Actor &actor, h3::Vec destination) {
    const auto previous = actor.position; const auto &h = terrain_.space();
    actor.yaw = h.transport_yaw(previous, destination, actor.yaw); actor.position = destination; actor.sprinting = false;
    actor.position_revision++; actor.support_known = false; actor.velocity_tangent = {}; actor.values.velocity = 0;
    remember_support(actor, true); if (actor.handle == possessed_) carry_player_intent(actor, previous);
    spatial_.rebuild(entities_, h);
}
bool World::cast_class_ability(Actor &actor, unsigned slot, const AbilityDef &ability, Handle requested, bool planned) {
    if (!class_ability_ready(actor, slot, ability)) return false;
    const auto &p = *combat_ability(catalog_, ability.id);
    const bool targeted = p.target.relation != CombatTargetRule::Relation::None;
    const auto target = targeted ? ability_target(actor, ability,
        p.target.relation == CombatTargetRule::Relation::Hostile || !planned ? requested : Handle{}, planned) : Handle{};
    if (targeted && !target) return false;
    return execute_combat_plan(actor, ability, p, target, slot, planned);
}
bool World::class_ability_context(const Actor &actor, const AbilityDef &a, Handle target) const {
    const auto *p = combat_ability(catalog_, a.id); if (!p) return false;
    const auto *enemy = inspect(target); const auto &h = terrain_.space();
    const double distance = enemy ? h.dist(actor.position, enemy->position) : 1e6;
    if (p->bot != CombatBotRule::Support && (distance <= p->bot_min || distance > p->bot_max)) return false;
    switch (p->bot) {
    case CombatBotRule::Windup: return enemy && preparing(*enemy) && distance <= a.range;
    case CombatBotRule::Ranged: return distance <= a.range;
    case CombatBotRule::Retreat: case CombatBotRule::Conceal: return true;
    case CombatBotRule::Close: return distance <= a.range;
    case CombatBotRule::Wounded: return enemy && distance < a.range + .55 &&
        (enemy->ward_health > 0 || enemy->values.health() < .7 * enemy->values.effective(Value::MaxHealth));
    case CombatBotRule::Area: return distance <= a.radius;
    case CombatBotRule::Rune: return can_detonate_rune(actor, a.range, true, target);
    case CombatBotRule::Stamina: return actor.values.stamina() + 20 < actor.values.effective(Value::MaxStamina);
    case CombatBotRule::Support: return static_cast<bool>(ability_target(actor, a, {}, true));
    }
    return false;
}
bool World::plan_class_ability(Actor &actor, unsigned slot, const AbilityDef &ability) {
    return class_ability_ready(actor, slot, ability) && class_ability_context(actor, ability, actor.target) &&
           cast_class_ability(actor, slot, ability, actor.target, true);
}
} // namespace curved

