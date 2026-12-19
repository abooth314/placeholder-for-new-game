#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>

namespace curved {
namespace {
// A fresh recipient gives full feedback. Repeated damage or healing draws from
// the same recipient's budget across all contributors during a stalled fight.
double combat_value(double health, double amount, std::uint64_t now, std::uint64_t &last, double &budget) {
    constexpr double refill_seconds = 30.;
    budget = last == 0 ? health : std::min(health, budget + health * (now - last) * limits::step / refill_seconds);
    last = now;
    const double full = std::min(amount, budget);
    budget -= full;
    return full + .25 * (amount - full);
}
} // namespace

void World::penalize_combat_miss(combat_ai::Credit credit, float cost) {
    if (combat_miss_penalty)
        combat_reward(credit, -cost);
}

void World::reward_combat_pressure(const Actor &actor, const combat_ai::Choice &choice, h3::Vec previous) {
    using combat_ai::Intent;
    using combat_ai::MeleePressure;
    if (choice.autonomous || choice.pressure == MeleePressure::None || actor.hurt_until > time())
        return;
    const auto *enemy = inspect(entities_.resolve(choice.contacts.enemy));
    if (!enemy || relation(actor.faction, enemy->faction) != -1)
        return;

    const auto intent = choice.intent;
    const auto &space = terrain_.space();
    const bool opening = choice.pressure == MeleePressure::Opening;
    if (choice.pressure >= MeleePressure::InReach && choice.tick == stats_.ticks) {
        const bool stationary = intent == Intent::Wait ||
            ((intent == Intent::Route || combat_ai::is_aim_intent(intent)) && space.dist(previous, actor.position) < .01);
        if (opening && (stationary || intent == Intent::Jump)) {
            combat_ai_controller(actor.faction)->note_missed_melee_opening();
            combat_reward(choice.credit, -.008f);
        } else if (stationary && !combat_ai::is_aim_intent(choice.aim)) {
            combat_ai_controller(actor.faction)->note_passive_melee_wait();
            combat_reward(choice.credit, -.003f);
        }
    }
    if (intent == Intent::Route || intent == Intent::Backstep || intent == Intent::Left ||
        intent == Intent::Right || intent == Intent::Jump || intent == Intent::Sprint) {
        const auto target = space.ground(enemy->position);
        const double gave_ground = space.dist(space.ground(actor.position), target) -
                                   space.dist(space.ground(previous), target);
        if (gave_ground > .005) {
            combat_ai_controller(actor.faction)->note_giving_ground();
            combat_reward(choice.credit, -static_cast<float>(std::min(.006, gave_ground * .04)));
        }
    }
}

combat_ai::Credit World::retain_objective_credit(combat_ai::Credit credit, combat_ai::ObjectiveRetention kind) {
    auto *learner = combat_credit_controller(credit);
    return learner ? learner->retain_objective_credit(credit, kind) : combat_ai::Credit{};
}

void World::release_objective_credit(combat_ai::Credit credit, combat_ai::ObjectiveRetention kind) {
    if (auto *learner = combat_credit_controller(credit); learner && learner->autonomous())
        learner->release_objective_credit(credit, kind);
}

void World::reward_combat_travel(Actor &actor, h3::Vec previous) {
    auto &travel = actor.combat_travel;
    const auto *choice = combat_choice(actor);
    if (!travel.active || !choice || combat_mode(actor.faction) != combat_ai::Mode::Learn)
        return;
    const auto &space = terrain_.space();
    const double distance = space.dist(space.ground(actor.position), space.ground(travel.goal));
    travel.closest = std::min(travel.closest, space.dist(space.ground(previous), space.ground(travel.goal)));
    // Native ground-geodesic potential; this does not estimate the length of
    // the induced surface route. Only a new best supported position pays.
    const double progress = std::max(0., travel.closest - distance);
    const bool moved = !actor.airborne && !actor.step_target &&
                       space.dist(previous, actor.position) <= actor.movement_speed() * limits::step * 1.5 + .05;
    if (moved && progress > 0) {
        travel.closest = distance;
        travel.metres += progress;
        stats_.objective_progress_metres += progress;
        const float reward = static_cast<float>(std::min(.35 - travel.progress_paid, progress * .003));
        if (reward > 0) {
            combat_reward(choice->credit, reward);
            travel.progress_paid += reward;
            stats_.travel_reward += reward;
        }
        if (actor.mount.riding() && travel.mount_credit && travel.mount_start_range > 36. && travel.foot_speed > 0) {
            // Charge the full real cast/travel time before crediting mounting.
            const double saving = (travel.metres - travel.mount_start_progress) / travel.foot_speed -
                                  (stats_.ticks - travel.mount_started) * limits::step;
            const double gained = std::max(0., saving - travel.mount_best_saving);
            const float mounted = static_cast<float>(std::min(.18 - travel.mount_paid, gained * .025));
            if (mounted > 0) {
                reward_objective(travel.mount_credit, mounted);
                travel.mount_paid += mounted;
                stats_.mount_reward += mounted;
                stats_.mount_time_saved += gained;
            }
            travel.mount_best_saving = std::max(travel.mount_best_saving, saving);
        }
    } else if (!moved && progress > 0) {
        // Unsupported shortcuts do not leave a credit to collect later.
        travel.closest = distance;
    }
    const bool safe = !actor.combat_state.active(stats_.ticks) && !actor.action_disabled(time());
    const bool needs_dismount = actor.mount.riding() && (dismount_to_capture(actor) ||
        (distance <= 7. && actor.combat_objective.owner >= -1 && actor.combat_objective.owner != actor.faction));
    if (choice->tick != stats_.ticks || !safe || actor.airborne ||
        stats_.ticks - travel.since < limits::mount_cast_ticks || (distance <= 12. && !needs_dismount))
        return;
    const auto *target = inspect(resolve(choice->contacts.enemy));
    if ((target && space.dist(actor.position, target->position) <= 28.) ||
        choice->intent == combat_ai::Intent::Heal || choice->intent == combat_ai::Intent::Ward)
        return;
    // Charge casting time to the decision that began the cast so continuing a
    // cast doesn't compete against a movement decision that ends it early.
    const auto credit = actor.mount.casting() ? travel.mount_credit : choice->credit;
    if (combat_reward(credit, -.0006f))
        stats_.travel_cost += .0006;
}

World::CombatRewardReceiver &World::reward_receiver(Handle target) {
    auto [record, inserted] = combat_rewards_.try_emplace(target.ref);
    if (inserted)
        record->second.target = target;
    return record->second;
}

const World::CombatRewardReceiver *World::reward_receiver(Handle target) const {
    const auto record = combat_rewards_.find(target.ref);
    return record != combat_rewards_.end() && record->second.target == target ? &record->second : nullptr;
}

combat_ai::Credit World::damage_combat_credit(Handle victim, RefId *source) const {
    const auto *record = reward_receiver(victim);
    const auto credit = record && record->damage.tick == stats_.ticks ? record->damage.credit : combat_ai::Credit{};
    if (source)
        *source = credit.source;
    return credit;
}

combat_ai::Credit World::healing_combat_credit(Handle recipient, RefId *source) const {
    const auto *record = reward_receiver(recipient);
    const auto credit = record && record->healing.tick == stats_.ticks ? record->healing.credit : combat_ai::Credit{};
    if (source)
        *source = credit.source;
    return credit;
}

combat_ai::Credit World::lethal_combat_credit(Handle victim) const {
    const auto *record = reward_receiver(victim);
    return record && record->lethal.tick == stats_.ticks ? record->lethal.credit : combat_ai::Credit{};
}

void World::record_combat_damage(Handle victim, int faction, double health, double amount, bool lethal, combat_ai::Credit credit) {
    if (std::ranges::none_of(combat_learner_history_, [](const auto *learner) { return learner->mode() == combat_ai::Mode::Learn; }))
        return;
    if (arena_match_ && amount > 0)
        arena_match_->note_contribution(*this, credit);
    auto &record = reward_receiver(victim);
    const auto tick = stats_.ticks;
    if (record.damage.tick != tick || amount >= record.damage.amount)
        record.damage = {credit, tick, amount};
    const auto value = combat_value(health, amount, tick, record.damage_tick, record.damage_budget);
    combat_reward(credit, static_cast<float>(value * .011));

    constexpr auto assist_life = static_cast<std::uint64_t>(5. / limits::step);
    auto &assists = record.assists;
    for (auto &assist : assists)
        if (tick - assist.tick > assist_life)
            assist = {};
    auto helper = std::ranges::find_if(assists, [&](const auto &assist) { return assist.credit.source == credit.source; });
    if (helper == assists.end())
        helper = std::ranges::min_element(assists, {}, &CombatRewardReceiver::Assist::tick);
    const double previous_damage = helper->credit.source == credit.source ? helper->damage : 0.;
    *helper = {credit, tick, previous_damage + amount, faction};
    if (!lethal)
        return;
    record.lethal = {credit, tick, amount};
    double total = 0;
    for (const auto &assist : assists)
        if (combat_credit_controller(assist.credit) && relation(faction, assist.faction) == 1)
            total += assist.damage;
    for (const auto &assist : assists)
        if (combat_credit_controller(assist.credit) && relation(faction, assist.faction) == 1 && total > 0)
            combat_reward(assist.credit, static_cast<float>(.30 * assist.damage / total));
}

void World::record_combat_heal(Handle recipient, double health, double amount, double absorbed, combat_ai::Credit credit) {
    if (std::ranges::none_of(combat_learner_history_, [](const auto *learner) { return learner->mode() == combat_ai::Mode::Learn; }))
        return;
    auto &record = reward_receiver(recipient);
    const auto tick = stats_.ticks;
    const bool self = recipient.ref == credit.source;
    if (arena_match_ && !self && (amount > 0 || absorbed > 0))
        arena_match_->note_contribution(*this, credit);
    if (!self && amount > 0 && (record.healing.tick != tick || amount >= record.healing.amount))
        record.healing = {credit, tick, amount};
    const auto value = combat_value(health, amount + .5 * absorbed, tick, record.heal_tick, record.heal_budget);
    combat_reward(credit, static_cast<float>(value * (self ? .004 : .014)));
}
} // namespace curved
