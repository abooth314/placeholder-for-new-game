#include "sim/world.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
bool store_effect(std::vector<CombatEffect> &effects, CombatEffect effect, std::uint64_t tick, std::uint32_t epoch) {
    if (!effect.active(tick) || effect.stacks == 0 ||
        (effect.source && ((effect.source >> 32) != epoch || (effect.source & 0xffffffffU) == 0)) ||
        !std::all_of(effect.data.begin(), effect.data.end(), [](double v) { return std::isfinite(v); }))
        return false;
    std::erase_if(effects, [tick](const auto &item) { return !item.active(tick); });
    const auto slot = std::ranges::find_if(effects, [&](const auto &item) {
        return item.id == effect.id && item.source == effect.source;
    });
    if (slot != effects.end())
        *slot = effect;
    else
        effects.push_back(effect);
    return true;
}
} // namespace

void World::apply_ability_effect(Actor &actor, bool beneficial, CombatEffect effect) {
    auto &effects = beneficial ? actor.buffs : actor.debuffs;
    std::erase_if(effects, [&](const auto &old) { return old.id == effect.id && old.source != effect.source; });
    if (store_effect(effects, effect, stats_.ticks, epoch()) && !beneficial)
        note_hostile_effect(actor, effect.source);
}

bool World::apply_combat_effect(Handle target, bool beneficial, CombatEffect effect) {
    auto *actor = entities_.get(target);
    if (!actor || effect.id < first_custom_effect || effect.id >= generated_effect_bit)
        return false;
    const auto &opposing = beneficial ? actor->debuffs : actor->buffs;
    if (std::any_of(opposing.begin(), opposing.end(), [&](const auto &old) {
            return old.id == effect.id && old.source == effect.source && old.active(stats_.ticks);
        }))
        return false;
    if (!store_effect(beneficial ? actor->buffs : actor->debuffs, effect, stats_.ticks, epoch()))
        return false;
    if (!beneficial)
        note_hostile_effect(*actor, effect.source);
    return true;
}

bool World::apply_healing_absorb(Handle target, CombatEffect effect) {
    auto *actor = entities_.get(target);
    if (!actor || !can_receive_healing(*actor) || (effect.id != 0 && effect.id != healing_absorb_effect) ||
        effect.data[0] <= 0 || effect.data[0] > ActorValues::max_pool_change)
        return false;
    effect.id = healing_absorb_effect;
    if (!store_effect(actor->debuffs, effect, stats_.ticks, epoch()))
        return false;
    note_hostile_effect(*actor, effect.source);
    return true;
}

bool World::mark_summoned(Handle target, Handle summoner) {
    auto *actor = entities_.get(target);
    if (!actor || (summoner && (summoner == target || !inspect(summoner))))
        return false;
    std::erase_if(actor->buffs, [](const auto &effect) { return effect.id == summoned_effect; });
    return store_effect(actor->buffs, {.id = summoned_effect, .data = {static_cast<double>(actor->faction), 0.},
                                      .source = summoner.ref}, stats_.ticks, epoch());
}

bool World::clear_combat_effect(Handle target, CombatEffectId id, std::uint64_t source) {
    auto *actor = entities_.get(target);
    if (!actor || !id)
        return false;
    const auto matches = [=](const auto &item) { return item.id == id && item.source == source; };
    for (const auto *list : {&actor->buffs, &actor->debuffs})
        for (const auto &effect : *list)
            if (matches(effect)) remove_content_status(*actor, effect);
    const auto removed_buff = std::erase_if(actor->buffs, matches);
    const auto removed_debuff = std::erase_if(actor->debuffs, matches);
    return removed_buff || removed_debuff;
}

void World::expire_combat_effects(Actor &actor) {
    const auto expired = [&](const auto &effect) { return !effect.active(stats_.ticks); };
    for (const auto *list : {&actor.buffs, &actor.debuffs})
        for (const auto &effect : *list)
            if (expired(effect)) remove_content_status(actor, effect);
    std::erase_if(actor.buffs, expired);
    std::erase_if(actor.debuffs, expired);
}

double World::healing_absorb(const Actor &actor) const {
    double remaining = 0;
    for (const auto &effect : actor.debuffs)
        if ((effect.id == healing_absorb_effect ||
             (combat_status(catalog_, effect.id) && combat_status(catalog_, effect.id)->reaction == CombatReaction::AbsorbHealing)) &&
            effect.active(stats_.ticks))
            remaining += effect.data[0];
    return remaining;
}

double World::consume_healing_absorb(Actor &actor, double amount) {
    double absorbed = 0;
    for (auto &effect : actor.debuffs) {
        if (amount <= 0)
            break;
        const auto *status = combat_status(catalog_, effect.id);
        if ((effect.id != healing_absorb_effect && (!status || status->reaction != CombatReaction::AbsorbHealing)) ||
            !effect.active(stats_.ticks))
            continue;
        const double spent = std::min(effect.data[0], amount);
        effect.data[0] -= spent;
        amount -= spent;
        absorbed += spent;
    }
    if (absorbed > 0) {
        std::vector<CombatEffect> exhausted;
        for (const auto &effect : actor.debuffs) {
            const auto *status = combat_status(catalog_, effect.id);
            if (effect.data[0] <= 0 && (effect.id == healing_absorb_effect || (status && status->reaction == CombatReaction::AbsorbHealing)))
                exhausted.push_back(effect);
        }
        for (const auto &effect : exhausted) clear_combat_effect(actor.handle, effect.id, effect.source);
    }
    return absorbed;
}

double World::heal_actor(Actor &actor, double amount, double *absorbed, RefId healer) {
    if (absorbed)
        *absorbed = 0;
    if (!actor.values.alive() || !std::isfinite(amount) || amount <= 0)
        return 0;
    const double spent = consume_healing_absorb(actor, amount);
    if (absorbed)
        *absorbed = spent;
    stats_.healing_absorbed += spent;
    const double healed = actor.values.heal(std::max(0., amount - spent));
    if (healed > 0 || spent > 0)
        note_combat_support(actor, healer);
    return healed;
}
} // namespace curved
