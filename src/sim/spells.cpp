#include "sim/world.hpp"
#include "sim/animals.hpp"
#include "sim/combat_drill.hpp"
#include "sim/weapon.hpp"
#include <cmath>

namespace curved {
bool World::ward_ready(const Actor &caster, const AttackDef &attack) const {
    const auto &unit = catalog_.units.at(caster.base);
    return ward_capable(unit, attack) && caster.secondary_ready_at <= time() && !caster.action_disabled(time()) &&
           caster.values.has_mana() && (caster.god || caster.values.mana() + 1e-9 >= std::max(combat_number(catalog_, "ward.minimum_cost", 6.), attack.mana_cost * combat_number(catalog_, "ward.cost_factor", 1.25)));
}

bool World::ward_eligible(const Actor &caster, const Actor &ally) const {
    return ally.ward_recast_at <= time() && relation(caster.faction, ally.faction) == 1;
}

bool World::ward_in_reach(const Actor &caster, const Actor &ally, double reach) const {
    if (ally.handle == caster.handle)
        return true;
    const auto &h = terrain_.space();
    const auto from = h.offset(caster.position, 0, 1.4, 0);
    const auto to = h.offset(ally.position, 0, .9, 0);
    return h.dist(from, to) <= reach && line_of_sight(from, to);
}

Handle World::aimed_ward(const Actor &caster) const {
    const auto target = aimed_ally(caster, true);
    const auto *ally = target ? inspect(target) : &caster;
    return ally && ward_eligible(caster, *ally) ? ally->handle : Handle{};
}

Handle World::planned_ward(const Actor &caster, const AttackDef &attack) const {
    const auto &h = terrain_.space();
    const double reach = attack.reach(caster.values);
    Handle recipient;
    double lowest_health = 2.;
    for (auto nearby : spatial_.query(caster.position, reach + 4, h)) {
        const auto *enemy = inspect(nearby);
        if (!enemy || relation(caster.faction, enemy->faction) != -1 ||
            enemy->weapon.phase != WeaponPhase::Blade || enemy->weapon.contact != BladeContact::None ||
            enemy->weapon.elapsed >= blade_follow(enemy->weapon))
            continue;
        const auto *ally = inspect(enemy->weapon.target ? enemy->weapon.target : enemy->target);
        if (!ally || !ward_eligible(caster, *ally) || relation(enemy->faction, ally->faction) != -1 ||
            h.dist(enemy->position, ally->position) > 4.)
            continue;
        const double health = ally->values.health() / ally->values.effective(Value::MaxHealth);
        if ((health < lowest_health || (health == lowest_health && ally->handle.ref < recipient.ref)) &&
            ward_in_reach(caster, *ally, reach) && sees_actor(caster, *enemy)) {
            recipient = ally->handle;
            lowest_health = health;
        }
    }
    return recipient;
}

bool World::judgment_ready(const Actor &caster) const {
    return combat && caster.secondary_ready_at <= time() && !caster.action_disabled(time()) &&
           caster.weapon.phase == WeaponPhase::Idle && !caster.airborne && caster.values.has_mana() &&
           (caster.god || caster.values.mana() + 1e-9 >= combat_number(catalog_, "judgment.mana", 18.));
}

std::optional<World::JudgmentHit> World::trace_judgment(const Actor &caster, Handle requested, bool aimed) const {
    const auto &h = terrain_.space();
    const auto from = h.offset(caster.position, 0, character_eye_height, 0);
    const auto frame = h.frame(from, h.transport_yaw(caster.position, from, caster.facing_yaw));
    auto direction = frame.north * std::cos(caster.facing_pitch) + frame.up * std::sin(caster.facing_pitch);
    if (!aimed) {
        const auto *target = inspect(requested);
        if (!target || !can_damage_actor(*target, caster.faction) ||
            h.dist(caster.position, target->position) > combat_number(catalog_, "judgment.range", 10.) || !tracks_hostile(caster, *target))
            return {};
        const auto &animal = catalog_.units.at(target->base).animal;
        const auto to = animal ? animal_body_center(h, *animal, target->position, target->yaw)
                               : h.offset(target->position, 0, target->sneaking ? .92 : 1.2, 0);
        direction = h.unit(h.log(from, to));
    }

    // Resolve the instant cast through the same body and cover sweep as a bolt.
    // The observer filter prevents an undetected actor from becoming a target.
    Projectile ray{};
    ray.source = caster.handle.ref;
    ray.faction = caster.faction;
    ray.launch = from;
    ray.flight = direction * combat_number(catalog_, "judgment.range", 10.);
    ray.trajectory = Trajectory::Geodesic;
    ray.magical = true;
    const auto contact = sweep_projectile(ray, ray.flight, from, h.exp(from, ray.flight), 0, 1, false, nullptr, &caster);
    const auto *target = contact ? inspect(contact->body) : nullptr;
    if (!target || (!aimed && target->handle != requested) || !can_damage_actor(*target, caster.faction) ||
        h.dist(caster.position, target->position) > combat_number(catalog_, "judgment.range", 10.) || !line_of_sight(from, contact->position))
        return {};
    return JudgmentHit{target->handle, from, contact->position};
}

World::JudgmentResult World::cast_judgment(Actor &caster, Handle requested, bool aimed, bool planned_ai) {
    if (!catalog_.units.at(caster.base).has(Capability::Judgment))
        return JudgmentResult::Rejected;
    if (!judgment_ready(caster)) {
        if (caster.controller == Controller::Player && !caster.god && caster.values.mana() < combat_number(catalog_, "judgment.mana", 18.))
            sound("cast-no-mana", {});
        return JudgmentResult::Rejected;
    }
    if (planned_ai) {
        const auto *target = inspect(requested);
        if (!target || target->god || caster.combat_ai_suspended || target->values.effective(Value::MoveSpeed) <= .1)
            return JudgmentResult::Rejected;
        const auto &h = terrain_.space();
        const auto toward = h.log(caster.position, target->position);
        const double distance = h.norm(toward);
        const auto &attack = catalog_.attacks.at(catalog_.units.at(caster.base).attack);
        if (distance <= attack.reach(caster.values) + .45 || distance > combat_number(catalog_, "judgment.range", 10.) ||
            h.dot(toward, h.frame(caster.position, caster.yaw).north) < .72 * distance)
            return JudgmentResult::Rejected;
        if (caster.tactical_order) {
            const auto &order = *caster.tactical_order;
            const double contact = order.contact_limit(h, caster.position);
            if ((contact > 0 && distance > contact) ||
                (order.leash > 0 && !combat_policy_owns(caster) &&
                 h.dist(order.destination, target->position) > order.leash + attack.reach(caster.values)))
                return JudgmentResult::Rejected;
        }
        const auto &modifiers = target->values.modifiers();
        if (std::any_of(modifiers.begin(), modifiers.end(), [&](const auto &m) {
                return m.value == Value::MoveSpeed && m.source == judgment_modifier && m.expires > stats_.ticks + 15;
            }))
            return JudgmentResult::Rejected;
    }
    if (combat_drill_)
        combat_drill_->attempt(*this, caster, combat_credit(caster));
    const auto hit = trace_judgment(caster, requested, aimed);
    if (!hit)
        return JudgmentResult::Miss;
    const double damage = combat_number(catalog_, "judgment.damage", 16.) * caster.values.effective(Value::DamageMultiplier);
    if (!strike_actor(hit->target, damage, DamageType::Arcane, caster.faction, caster.handle.ref, hit->from,
                      0, combat_credit(caster)))
        return JudgmentResult::Rejected;
    if (auto *target = entities_.get(hit->target); target && !target->god &&
        target->values.add({judgment_modifier, Value::MoveSpeed, 0, combat_number(catalog_, "judgment.slow", .65), stats_.ticks + combat_ticks(combat_number(catalog_, "judgment.slow_duration", 3.))}))
        target->judged_by = caster.handle.ref;
    caster.secondary_ready_at = time() + combat_number(catalog_, "judgment.cooldown", 7.);
    spend_cast(caster, combat_number(catalog_, "judgment.mana", 18.));
    ++stats_.judgments;
    if (combat_drill_)
        combat_drill_->judgment(caster, hit->target);
    ++stats_.hits;
    const auto &h = terrain_.space();
    const auto cast = h.interpolate(hit->from, hit->point, .04);
    begin_ability_gesture(caster, AbilityKind::Judgment);
    feedback("core:judgment_cast", hit->from, Feedback::Melee, caster.faction, "judgment-cast");
    feedback("core:judgment_hit", hit->point, Feedback::Judgment, caster.faction, "judgment-impact", hit->target, cast,
             "core:judgment_burst");
    return JudgmentResult::Hit;
}

bool World::secondary(Actor &a, Handle requested, bool aimed, bool planned_ai) {
    if (interrupt_mount_for_action(a))
        return false;
    const auto &def = catalog_.units.at(a.base);
    if (a.action_disabled(time()))
        return false;
    if (def.has(Capability::Sneak))
        return planned_ai ? a.sneak_vanish_ready && set_sneak(a, true) : set_sneak(a, !a.sneaking);
    if (!combat || a.secondary_ready_at > time())
        return false;
    if (def.has(Capability::Judgment))
        return cast_judgment(a, requested, aimed, planned_ai) == JudgmentResult::Hit;
    const auto &h = terrain_.space();
    if (def.has(Capability::Rune))
        return place_rune(a, requested, aimed, planned_ai);
    const auto &attack = catalog_.attacks.at(def.attack);
    const auto style = weapon_style(def, attack);
    if ((style != WeaponStyle::Staff && style != WeaponStyle::Focus) || def.has(Capability::Shield))
        return false;
    if (style == WeaponStyle::Staff) {
        if (!ward_ready(a, attack))
            return false;
        auto target = requested ? requested : a.handle;
        if (planned_ai)
            target = planned_ward(a, attack);
        else if (aimed)
            target = aimed_ward(a);
        auto *ally = entities_.get(target);
        if (!ally || !ward_eligible(a, *ally))
            return false;
        if (!aimed && !planned_ai && !ward_in_reach(a, *ally, attack.reach(a.values)))
            return false;
        ally->ward_faction = a.faction;
        ally->ward_source = a.handle.ref;
        ally->ward_credit = combat_credit(a);
        ally->ward_until = time() + combat_number(catalog_, "ward.duration", 6.);
        ally->ward_health = std::clamp(attack.damage * a.values.effective(Value::HealMultiplier) * combat_number(catalog_, "ward.health_factor", 1.25), combat_number(catalog_, "ward.minimum_health", 1.), combat_number(catalog_, "ward.maximum_health", 60.));
        ally->ward_recast_at = time() + combat_number(catalog_, "ward.recast", 8.);
        note_combat_support(*ally, a.handle.ref);
        ++stats_.wards;
        const auto center = h.offset(ally->position, 0, 1.15, 0);
        feedback(catalog_.sounds.contains("core:ward") ? "core:ward" : attack.sound, center, Feedback::Ward,
                 a.faction, "ward-cast", ally->handle);
        begin_ability_gesture(a, AbilityKind::Ward, .66);
        ability_effect(AbilityKind::Ward, AbilityStage::Impact, a.handle, a.faction, ally->position, ally->handle, a.position);
        a.secondary_ready_at = time() + combat_number(catalog_, "ward.recovery", 4.);
        spend_cast(a, std::max(combat_number(catalog_, "ward.minimum_cost", 6.), attack.mana_cost * combat_number(catalog_, "ward.cost_factor", 1.25)));
        return true;
    }
    const double cost = std::max(combat_number(catalog_, "pulse.minimum_cost", 8.), attack.mana_cost * combat_number(catalog_, "pulse.cost_factor", 1.20));
    if (!a.values.has_mana() || (!a.god && a.values.mana() + 1e-9 < cost))
        return false;
    const auto center = h.offset(a.position, 0, 1.1, 0);
    bool affected = false;
    for (auto target : spatial_.query(a.position, pulse_radius + .5, h)) {
        auto *enemy = entities_.get(target);
        if (!enemy || enemy->god || relation(a.faction, enemy->faction) != -1)
            continue;
        const auto to = h.offset(enemy->position, 0, 1.1, 0);
        if (h.dist(center, to) > pulse_radius ||
            (planned_ai && enemy->weapon.phase != WeaponPhase::Blade &&
             !catalog_.units.at(enemy->base).has(Capability::Melee)) || !line_of_sight(center, to))
            continue;
        enemy->stagger_until = std::max(enemy->stagger_until, time() + combat_number(catalog_, "pulse.stagger", .47));
        enemy->weapon = {};
        enemy->guard_window_until = 0;
        enemy->guard_raise = 0;
        note_combat_contact(*enemy, &a);
        react_to_hit(*enemy, a.position);
        affected = true;
    }
    if (!affected)
        return false;
    if (a.weapon.phase == WeaponPhase::Charge)
        a.weapon = {};
    ++stats_.pulses;
    feedback(catalog_.sounds.contains("core:arcane_pulse") ? "core:arcane_pulse" : attack.sound,
             center, Feedback::Pulse, a.faction, "arcane-pulse");
    a.secondary_ready_at = time() + combat_number(catalog_, "pulse.recovery", 3.4);
    spend_cast(a, cost);
    return true;
}

bool World::use_secondary(Handle handle, Handle target) {
    auto *a = entities_.get(handle);
    return a && secondary(*a, target, !target && a->controller == Controller::Player && a->facing_requested);
}
} // namespace curved
