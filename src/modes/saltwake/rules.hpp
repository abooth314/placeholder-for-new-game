#pragma once
#include "content/matches_content.hpp"
#include "sim/limits.hpp"
#include <cstdint>
namespace curved::saltwake {
using Tick=std::uint64_t;
constexpr Tick ticks(double seconds) { return static_cast<Tick>(seconds*30.+.5); }
struct Rules {
    Tick preparation=ticks(120), opening=ticks(8), capture=ticks(60), resource_period=ticks(20),
         resurrection_wave=ticks(30), assembly=ticks(180), vehicle_respawn=ticks(120),
         bomb_fuse=ticks(10), disarm=ticks(5), supply_respawn=ticks(30);
    int target=400, gate_penalty=50, resource_award=1;
    unsigned population_cap=40;
    double gate_health=1000.,commander_health=1800.;
};
inline Rules prepared_rules(const Catalog &catalog, Rules requested = {}) {
    const Rules defaults{};
    if (requested.preparation == defaults.preparation) requested.preparation = match_ticks(catalog, "saltwake:strait", "preparation", requested.preparation);
    if (requested.opening == defaults.opening) requested.opening = match_ticks(catalog, "saltwake:strait", "opening", requested.opening);
    if (requested.capture == defaults.capture) requested.capture = match_ticks(catalog, "saltwake:strait", "capture", requested.capture);
    if (requested.resource_period == defaults.resource_period) requested.resource_period = match_ticks(catalog, "saltwake:strait", "resource_period", requested.resource_period);
    if (requested.resurrection_wave == defaults.resurrection_wave) requested.resurrection_wave = match_ticks(catalog, "saltwake:strait", "resurrection_wave", requested.resurrection_wave);
    if (requested.assembly == defaults.assembly) requested.assembly = match_ticks(catalog, "saltwake:strait", "assembly", requested.assembly);
    if (requested.vehicle_respawn == defaults.vehicle_respawn) requested.vehicle_respawn = match_ticks(catalog, "saltwake:strait", "vehicle_respawn", requested.vehicle_respawn);
    if (requested.bomb_fuse == defaults.bomb_fuse) requested.bomb_fuse = match_ticks(catalog, "saltwake:strait", "bomb_fuse", requested.bomb_fuse);
    if (requested.disarm == defaults.disarm) requested.disarm = match_ticks(catalog, "saltwake:strait", "disarm", requested.disarm);
    if (requested.supply_respawn == defaults.supply_respawn) requested.supply_respawn = match_ticks(catalog, "saltwake:strait", "supply_respawn", requested.supply_respawn);
    if (requested.target == defaults.target) requested.target = static_cast<int>(match_number(catalog, "saltwake:strait", "target", requested.target));
    if (requested.gate_penalty == defaults.gate_penalty) requested.gate_penalty = static_cast<int>(match_number(catalog, "saltwake:strait", "gate_penalty", requested.gate_penalty));
    if (requested.resource_award == defaults.resource_award) requested.resource_award = static_cast<int>(match_number(catalog, "saltwake:strait", "resource_award", requested.resource_award));
    if (requested.population_cap == defaults.population_cap) requested.population_cap = static_cast<unsigned>(match_number(catalog, "saltwake:strait", "population_cap", requested.population_cap));
    if (requested.gate_health == defaults.gate_health) requested.gate_health = match_number(catalog, "saltwake:strait", "gate_health", requested.gate_health);
    if (requested.commander_health == defaults.commander_health) requested.commander_health = match_number(catalog, "saltwake:strait", "commander_health", requested.commander_health);
    return requested;
}

} // namespace curved::saltwake
