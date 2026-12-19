#include "modes/cinderlock/rules.hpp"
#include <algorithm>
#include <stdexcept>

namespace curved::cinderlock {

RuntimeRules::RuntimeRules(const Catalog &catalog) {
    cap = static_cast<int>(match_number(catalog, "cinderlock:works", "cap", cap));
    delivery = static_cast<int>(match_number(catalog, "cinderlock:works", "delivery", delivery));
    meter = static_cast<int>(match_number(catalog, "cinderlock:works", "meter", meter));
    ownership = static_cast<int>(match_number(catalog, "cinderlock:works", "ownership", ownership));
    death_swing = static_cast<int>(match_number(catalog, "cinderlock:works", "death_swing", death_swing));
    contested_step = static_cast<int>(match_number(catalog, "cinderlock:works", "contested_step", contested_step));
    clear_step = static_cast<int>(match_number(catalog, "cinderlock:works", "clear_step", clear_step));
    residual = match_ticks(catalog, "cinderlock:works", "residual", residual);
    replacement = match_ticks(catalog, "cinderlock:works", "replacement", replacement);
    wave = match_ticks(catalog, "cinderlock:works", "wave", wave);
    prepare = match_ticks(catalog, "cinderlock:works", "prepare", prepare);
    release_delay = match_ticks(catalog, "cinderlock:works", "release_delay", release_delay);
    berth_open = match_ticks(catalog, "cinderlock:works", "berth_open", berth_open);
    points_cast = match_ticks(catalog, "cinderlock:works", "points_cast", points_cast);
    points_cooldown = match_ticks(catalog, "cinderlock:works", "points_cooldown", points_cooldown);
    points_stagger = match_ticks(catalog, "cinderlock:works", "points_stagger", points_stagger);
    fury_respawn = match_ticks(catalog, "cinderlock:works", "fury_respawn", fury_respawn);
    restoration_respawn = match_ticks(catalog, "cinderlock:works", "restoration_respawn", restoration_respawn);
    fury_duration = match_ticks(catalog, "cinderlock:works", "fury_duration", fury_duration);
    restoration_duration = match_ticks(catalog, "cinderlock:works", "restoration_duration", restoration_duration);
    control_radius = static_cast<double>(match_number(catalog, "cinderlock:works", "control_radius", control_radius));
    control_height = static_cast<double>(match_number(catalog, "cinderlock:works", "control_height", control_height));
    points_reach = static_cast<double>(match_number(catalog, "cinderlock:works", "points_reach", points_reach));
    approach_speed = static_cast<double>(match_number(catalog, "cinderlock:works", "approach_speed", approach_speed));
    for (std::size_t i = 0; i < opening.size(); ++i) opening[i] = static_cast<Tick>(match_table(catalog, "cinderlock:works", "opening", i, opening[i]));
    for (std::size_t i = 0; i < route_seconds.size(); ++i) for (std::size_t j = 0; j < 2; ++j)
        route_seconds[i][j] = match_table(catalog, "cinderlock:works", "route_seconds", i * 2 + j, route_seconds[i][j]);
    if (cap <= 0 || !residual || !wave || meter <= 0 || ownership <= 0 || ownership > meter || approach_speed <= 0)
        throw std::runtime_error("Invalid Cinderlock match tuning");
}

int Control::owner() const {
    if (pressure <= -threshold)
        return 0;
    return pressure >= threshold ? 1 : -1;
}

void Control::advance(int deaths) {
    const int direction = (occupants[1] > occupants[0]) - (occupants[0] > occupants[1]);
    const int step = occupants[0] && occupants[1] ? contested_rate : clear_rate;
    pressure =
        std::clamp(pressure + deaths * death_award + direction * step, -bound, bound);
}

void Score::add(const std::array<int, 2> &points) {
    if (complete)
        return;
    for (std::size_t team = 0; team < totals.size(); ++team)
        totals[team] = std::min(cap, totals[team] + points[team]);
    complete = totals[0] == cap || totals[1] == cap;
    if (complete && totals[0] != totals[1])
        winner = totals[0] > totals[1] ? 0 : 1;
}

} // namespace curved::cinderlock
