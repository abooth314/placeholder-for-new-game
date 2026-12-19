#include "modes/match_pickups.hpp"
#include "content/combat_content.hpp"
#include "sim/world.hpp"
#include <algorithm>

namespace curved {
void MatchPickups::bind(World &world, std::string_view rules) {
    world_ = &world;
    definition_ = bound_match_definition(world.catalog(), rules);
    pulses_.clear();
}
bool MatchPickups::has(std::string_view id) const {
    return definition_ && definition_->pickups.contains(id);
}
void MatchPickups::restore(const MatchPickupDef &definition, Handle body) {
    const auto *actor = world_->inspect(body);
    if (!actor)
        return;
    constexpr std::array current{Value::HealthCurrent, Value::ManaCurrent, Value::StaminaCurrent};
    constexpr std::array maximum{Value::MaxHealth, Value::MaxMana, Value::MaxStamina};
    for (std::size_t i = 0; i < current.size(); ++i)
        if (definition.restore_fraction[i] > 0 && actor->values.has_pool(current[i]))
            world_->restore_value(body, current[i],
                                  actor->values.effective(maximum[i]) * definition.restore_fraction[i]);
}
bool MatchPickups::apply(std::string_view id, Handle body) {
    if (!has(id))
        return false;
    const auto *actor = world_->inspect(body);
    if (!actor || !actor->values.alive())
        return false;
    const auto &definition = definition_->pickups.find(id)->second;
    if (!definition.status.empty())
        return world_->apply_content_status(body, definition.status);
    const auto now = world_->stats().ticks;
    auto candidate = actor->values;
    for (auto modifier : definition.modifiers) {
        modifier.expires = definition.duration ? now + definition.duration : 0;
        if (!candidate.add(std::move(modifier)))
            return false;
    }
    const auto prior = std::ranges::find_if(
        pulses_, [&](const auto &pulse) { return pulse.actor == body && pulse.definition->id == id; });
    if (definition.period && prior == pulses_.end() && pulses_.size() >= 512)
        return false;
    // All operations below have been preflighted against the same live actor.
    for (auto modifier : definition.modifiers) {
        modifier.expires = definition.duration ? now + definition.duration : 0;
        world_->add_modifier(body, std::move(modifier));
    }
    if (!definition.period)
        restore(definition, body);
    else if (!definition.interrupt_on_damage || actor->flash <= 0) {
        const Pulse pulse{body, &definition, now + definition.first, now + definition.duration};
        if (prior != pulses_.end())
            *prior = pulse;
        else
            pulses_.push_back(pulse);
    }
    return true;
}
void MatchPickups::step() {
    if (!world_)
        return;
    const auto now = world_->stats().ticks;
    std::erase_if(pulses_, [&](auto &pulse) {
        const auto *actor = world_->inspect(pulse.actor);
        if (!actor || now > pulse.end || (pulse.definition->interrupt_on_damage && actor->flash > 0))
            return true;
        if (now >= pulse.next) {
            restore(*pulse.definition, pulse.actor);
            pulse.next += pulse.definition->period;
        }
        return now >= pulse.end;
    });
}
double MatchPickups::remaining(std::string_view id, Handle body) const {
    if (!has(id) || !world_->inspect(body))
        return 0;
    const auto now = world_->stats().ticks;
    MatchTick end = 0;
    for (const auto &pulse : pulses_)
        if (pulse.actor == body && pulse.definition->id == id)
            end = std::max(end, pulse.end);
    const auto &definition = definition_->pickups.find(id)->second;
    if (!definition.status.empty()) {
        if (const auto *status = combat_status(world_->catalog(), definition.status))
            for (const auto &effect : world_->inspect(body)->buffs)
                if (effect.id == status->observation_id)
                    end = std::max(end, effect.expires);
    }
    for (const auto &modifier : world_->inspect(body)->values.modifiers())
        if (std::ranges::any_of(definition.modifiers,
                                [&](const auto &recipe) { return recipe.source == modifier.source; }))
            end = std::max(end, modifier.expires);
    return end > now ? (end - now) * limits::step : 0;
}
} // namespace curved
