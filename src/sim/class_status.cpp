#include "sim/world.hpp"
#include <cmath>

namespace curved {
namespace {
bool active_judgment(const Actor &actor, std::uint64_t tick) {
    return std::ranges::any_of(actor.values.modifiers(), [tick](const auto &modifier) {
        return modifier.source == judgment_modifier && modifier.expires > tick;
    });
}
}
void World::melee_class_contact(Actor &caster, Handle target, double before) {
    auto *enemy = entities_.get(target);
    if (enemy && enemy->values.health() >= before) return;
    if (caster.primed_poison && caster.primed_poison_until > time()) {
        const auto &ability = *caster.primed_poison;
        caster.primed_poison = nullptr; caster.primed_poison_until = 0;
        if (const auto *program = combat_ability(catalog_, ability.id); enemy && program && !enemy->god)
            execute_combat_plan(caster, ability, *program, target, 0, false, true);
    }
    if (enemy && enemy->judged_by == caster.handle.ref && active_judgment(*enemy, stats_.ticks))
        for (const auto &id : catalog_.units.at(caster.base).extra_abilities)
            if (const auto *program = combat_ability(catalog_, id); program && program->charge_on_judged_contact)
                if (const auto *status = combat_status(catalog_, program->charge_status)) {
                    auto effect = make_content_effect(*status, caster.handle);
                    effect.expires = stats_.ticks + combat_ticks(catalog_.abilities.at(id).duration);
                    commit_content_status(caster, *status, effect);
                }
}
void World::projectile_class_contact(const Projectile &shot) {
    if (!shot.class_ability) return;
    auto *enemy = entities_.get(shot.direct_hit);
    auto *caster = entities_.get(resolve(shot.source));
    const auto *program = combat_ability(catalog_, shot.class_ability->id);
    if (!enemy || enemy->god || !program || relation(shot.faction, enemy->faction) != -1) return;
    // A projectile's contact has its own lifetime. It retains definition, source,
    // faction and launch snapshots even if its caster has since died.
    if (caster) execute_combat_plan(*caster, *shot.class_ability, *program, shot.direct_hit, 0, false, true);
    else for (const auto &op : program->contact) if (op.action == CombatAction::Status) {
        if (const auto *status = combat_status(catalog_, op.status)) {
            auto effect = make_content_effect(*status, {}, &op, program->id);
            effect.source = shot.source;
            commit_content_status(*enemy, *status, effect);
            ability_effect(shot.class_ability->kind, AbilityStage::Impact, {}, shot.faction, enemy->position,
                           enemy->handle, {}, 0, .62, program->id);
        }
    }
}
bool World::ability_heal(Actor &recipient, double amount, AbilityKind kind, Handle source,
                         std::optional<h3::Vec> origin, std::string_view id) {
    if (!can_receive_healing(recipient)) return false;
    double absorbed = 0;
    const double healed = heal_actor(recipient, amount, &absorbed, source.ref);
    if (healed <= 0 && absorbed <= 0) return false;
    if (healed > 0) {
        ++stats_.heals;
        combat_text(terrain_.space().offset(recipient.position, 0, 1.95, 0), recipient.handle, CombatTextKind::Healing, healed);
        if (const auto *caster = inspect(source))
            combat_reward(combat_credit(*caster), static_cast<float>(.35 * healed / recipient.values.effective(Value::MaxHealth)));
    }
    ability_effect(kind, AbilityStage::Impact, source, recipient.faction, recipient.position, recipient.handle, origin, 0, .62, id);
    return true;
}
bool World::can_purify(const Actor &recipient) const {
    return active_judgment(recipient, stats_.ticks) || std::ranges::any_of(recipient.debuffs, [&](const auto &effect) {
        if (!effect.active(stats_.ticks)) return false;
        const auto *status = combat_status(catalog_, effect.id);
        return status ? status->dispellable : effect.id >= first_custom_effect;
    });
}
bool World::purify_ability(Actor &recipient) {
    for (const auto &effect : recipient.debuffs) {
        if (!effect.active(stats_.ticks)) continue;
        const auto *status = combat_status(catalog_, effect.id);
        if (status ? status->dispellable : effect.id >= first_custom_effect)
            return clear_combat_effect(recipient.handle, effect.id, effect.source);
    }
    if (!active_judgment(recipient, stats_.ticks)) return false;
    recipient.values.remove(judgment_modifier); recipient.judged_by = 0;
    return true;
}
double World::sacrifice_damage(Actor &recipient, double damage, int faction, RefId attacker, std::optional<h3::Vec> origin) {
    if (damage <= 0 || faction < 0) return damage;
    for (auto &effect : recipient.buffs) {
        const auto *status = combat_status(catalog_, effect.id);
        if (!status || status->reaction != CombatReaction::Redirect || !effect.active(stats_.ticks) || effect.data[1] <= 0) continue;
        const auto source = resolve(effect.source); const auto *caster = inspect(source);
        if (!caster || source == recipient.handle || !can_damage_actor(*caster, faction) ||
            relation(caster->faction, recipient.faction) != 1 ||
            terrain_.space().dist(recipient.position, caster->position) > status->range) {
            effect.expires = stats_.ticks; return damage;
        }
        const double redirected = std::min(effect.data[1], damage * effect.data[0]);
        const auto point = caster->position; const auto team = caster->faction;
        const auto presentation = effect.ability_id.empty() ? std::string_view(status->presentation_id) : effect.ability_id;
        effect.data[1] -= redirected;
        damage_actor_internal(source, redirected, faction, origin, false, attacker);
        ability_effect(status->legacy_kind, AbilityStage::Impact, source, team, point, {}, recipient.position,
                       0, .62, presentation);
        return damage - redirected;
    }
    return damage;
}
void World::trigger_mending(Actor &recipient) {
    const auto it = std::ranges::find_if(recipient.buffs, [&](const auto &effect) {
        const auto *status = combat_status(catalog_, effect.id);
        return status && status->reaction == CombatReaction::HealAndPass && effect.active(stats_.ticks);
    });
    if (it == recipient.buffs.end()) return;
    CombatEffect mending = *it; const auto &status = *combat_status(catalog_, mending.id);
    clear_combat_effect(recipient.handle, mending.id, mending.source);
    const auto source = resolve(mending.source);
    const auto id = mending.ability_id.empty() ? std::string_view(status.presentation_id) : mending.ability_id;
    ability_heal(recipient, mending.data[0], status.legacy_kind, source, {}, id);
    if (--mending.stacks == 0) return;
    const auto &h = terrain_.space(); Actor *next = nullptr; double closest = mending.data[1] + 1e-8;
    for (const auto handle : spatial_.query(recipient.position, mending.data[1], h))
        if (auto *ally = entities_.get(handle); ally && ally != &recipient &&
            relation(recipient.faction, ally->faction) == 1 && can_receive_healing(*ally)) {
            const double distance = h.dist(recipient.position, ally->position);
            if ((distance < closest || (next && distance == closest && handle.ref < next->handle.ref)) &&
                ward_in_reach(recipient, *ally, mending.data[1] + .6)) { closest = distance; next = ally; }
        }
    if (next) {
        commit_content_status(*next, status, mending);
        ability_effect(status.legacy_kind, AbilityStage::Impact, source, next->faction, next->position,
                       next->handle, recipient.position, 0, .62, id);
    }
}
void World::step_ability_status(Actor &actor) {
    if (actor.camouflage_until && actor.camouflage_until <= time()) set_sneak(actor, false);
    struct Pulse { const CombatStatus *status; CombatEffect effect; };
    std::vector<Pulse> pulses;
    const auto target = actor.handle;
    for (auto *list : {&actor.buffs, &actor.debuffs}) for (auto &effect : *list) {
        const auto *status = combat_status(catalog_, effect.id);
        if (!status || !effect.active(stats_.ticks)) continue;
        if (status->period > 0 && effect.next_pulse && effect.next_pulse <= stats_.ticks) {
            effect.next_pulse += combat_ticks(status->period);
            effect.data[1] = double(effect.next_pulse) * limits::step;
            pulses.push_back({status, effect});
        }
        if (status->reaction == CombatReaction::Redirect) {
            const auto *caster = inspect(resolve(effect.source));
            if (!caster || effect.data[1] <= 0 || relation(caster->faction, actor.faction) != 1 ||
                terrain_.space().dist(actor.position, caster->position) > status->range) effect.expires = stats_.ticks;
        }
    }
    for (const auto &pulse : pulses) {
        auto *recipient = entities_.get(target); if (!recipient) break;
        const auto &status = *pulse.status; const auto &effect = pulse.effect;
        const auto source = resolve(effect.source);
        const auto id = effect.ability_id.empty() ? std::string_view(status.presentation_id) : effect.ability_id;
        if (status.periodic_action == CombatAction::Heal ||
            (status.periodic_action == CombatAction::Restore && status.periodic_value == Value::HealthCurrent))
            ability_heal(*recipient, effect.data[0], status.legacy_kind, source, {}, id);
        else if (status.periodic_action == CombatAction::Restore) {
            if (recipient->values.restore(status.periodic_value, effect.data[0]) > 0) note_combat_support(*recipient, effect.source);
        } else {
            const auto *caster = inspect(source);
            // An attributed damaging pulse requires its source's live diplomacy.
            // Healing snapshots may outlive their caster, as Renew already did.
            if (caster && relation(caster->faction, recipient->faction) == -1)
                strike_actor(target, effect.data[0], status.periodic_damage_type, caster->faction, effect.source,
                             caster->position, 0, combat_credit(*caster));
        }
    }
}
void World::step_ability_fields() {
    const auto &h = terrain_.space();
    std::erase_if(consecrations_, [&](auto &field) {
        const auto *caster = inspect(field.caster);
        if (!caster || time() >= field.expires || !rune_footing(field.site, h.ground(field.site.position))) return true;
        if (!combat || time() < field.next_pulse) return false;
        field.next_pulse += field.period;
        const auto base = h.ground(field.site.position); const auto center = h.offset(field.site.position, 0, .32, 0);
        for (const auto handle : spatial_.query(base, field.radius, h)) {
            const auto *enemy = inspect(handle);
            if (!enemy || enemy->airborne || relation(caster->faction, enemy->faction) != -1 ||
                h.dist(base, h.ground(enemy->position)) > field.radius) continue;
            const auto support = rune_footing(field.site, h.ground(enemy->position));
            if (support && h.dist(*support, enemy->position) < .24 && line_of_sight(center, h.offset(enemy->position, 0, .8, 0)))
                strike_actor(handle, field.damage, field.damage_type, caster->faction, field.caster.ref, center, 0, field.credit);
        }
        return false;
    });
}
} // namespace curved

