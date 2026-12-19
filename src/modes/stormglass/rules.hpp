#pragma once
#include "content/matches_content.hpp"
#include "sim/limits.hpp"
#include <array>
#include <cstdint>

namespace curved::stormglass {

using Tick = std::uint64_t;
constexpr Tick ticks(double seconds) {
    return static_cast<Tick>(seconds / limits::step + .5);
}

struct Rules {
    int target = 1500;
    // Entries are indexed by the current number of owned sites. The normal
    // Retail recording supplies resource 1–3 and delivery 3. Resource 4 and
    // delivery 1/2/4 retain independently editable historical candidates.
    std::array<int, 5> resources{0, 2, 3, 4, 10};
    std::array<int, 5> delivery{0, 75, 85, 100, 500};
    Tick resource_period = ticks(2.), preparation = ticks(15.), resurrection_wave = ticks(25.);
    Tick pickup = ticks(3.), retry = ticks(.6), auto_return = ticks(15.), delivery_reset = ticks(8.);
    double capture_radius = 12.5, capture_height = 3.1, seconds_to_capture = 11.;
    int population_cap = 4;
    double abandoned_decay_seconds = 28.;
    double interact_radius = 3.0, delivery_radius = 3.9, channel_drift = .42, supply_radius = 1.45;
};

inline Rules prepared_rules(const Catalog &catalog, Rules requested = {}) {
    const Rules defaults{};
    if (requested.target == defaults.target) requested.target = static_cast<int>(match_number(catalog, "stormglass:reach", "target", requested.target));
    if (requested.resource_period == defaults.resource_period) requested.resource_period = match_ticks(catalog, "stormglass:reach", "resource_period", requested.resource_period);
    if (requested.preparation == defaults.preparation) requested.preparation = match_ticks(catalog, "stormglass:reach", "preparation", requested.preparation);
    if (requested.resurrection_wave == defaults.resurrection_wave) requested.resurrection_wave = match_ticks(catalog, "stormglass:reach", "resurrection_wave", requested.resurrection_wave);
    if (requested.pickup == defaults.pickup) requested.pickup = match_ticks(catalog, "stormglass:reach", "pickup", requested.pickup);
    if (requested.retry == defaults.retry) requested.retry = match_ticks(catalog, "stormglass:reach", "retry", requested.retry);
    if (requested.auto_return == defaults.auto_return) requested.auto_return = match_ticks(catalog, "stormglass:reach", "auto_return", requested.auto_return);
    if (requested.delivery_reset == defaults.delivery_reset) requested.delivery_reset = match_ticks(catalog, "stormglass:reach", "delivery_reset", requested.delivery_reset);
    if (requested.capture_radius == defaults.capture_radius) requested.capture_radius = match_number(catalog, "stormglass:reach", "capture_radius", requested.capture_radius);
    if (requested.capture_height == defaults.capture_height) requested.capture_height = match_number(catalog, "stormglass:reach", "capture_height", requested.capture_height);
    if (requested.seconds_to_capture == defaults.seconds_to_capture) requested.seconds_to_capture = match_number(catalog, "stormglass:reach", "seconds_to_capture", requested.seconds_to_capture);
    if (requested.population_cap == defaults.population_cap) requested.population_cap = static_cast<int>(match_number(catalog, "stormglass:reach", "population_cap", requested.population_cap));
    if (requested.abandoned_decay_seconds == defaults.abandoned_decay_seconds) requested.abandoned_decay_seconds = match_number(catalog, "stormglass:reach", "abandoned_decay_seconds", requested.abandoned_decay_seconds);
    if (requested.interact_radius == defaults.interact_radius) requested.interact_radius = match_number(catalog, "stormglass:reach", "interact_radius", requested.interact_radius);
    if (requested.delivery_radius == defaults.delivery_radius) requested.delivery_radius = match_number(catalog, "stormglass:reach", "delivery_radius", requested.delivery_radius);
    if (requested.channel_drift == defaults.channel_drift) requested.channel_drift = match_number(catalog, "stormglass:reach", "channel_drift", requested.channel_drift);
    if (requested.supply_radius == defaults.supply_radius) requested.supply_radius = match_number(catalog, "stormglass:reach", "supply_radius", requested.supply_radius);
    for (std::size_t i = 0; i < requested.resources.size(); ++i) {
        if (requested.resources[i] == defaults.resources[i]) requested.resources[i] = int(match_table(catalog, "stormglass:reach", "resources", i, requested.resources[i]));
        if (requested.delivery[i] == defaults.delivery[i]) requested.delivery[i] = int(match_table(catalog, "stormglass:reach", "delivery", i, requested.delivery[i]));
    }
    return requested;
}

} // namespace curved::stormglass
