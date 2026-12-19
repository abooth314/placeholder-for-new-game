#pragma once
#include "modes/coppermere/match.hpp"
#include <algorithm>
#include <array>
#include <vector>

namespace curved::coppermere {
// Flags are permanent, publicly marked destinations. Each sighted actor
// still has to choose a goal and request its own native path.
inline void prepare_routes(World &world, const Battlefield &field, route_field::Compute *compute, bool verify = false) {
    std::array<h3::Vec, site_count> goals;
    std::vector<double> radii;
    for (unsigned i = 0; i < site_count; ++i) goals[i] = field.objectives[i].flag;
    for (const auto *name : roles) {
        const auto r = world.catalog().units.at(name).radius;
        if (std::find(radii.begin(), radii.end(), r) == radii.end()) radii.push_back(r);
    }
    world.prepare_route_fields(goals, radii, compute, verify);
}
} // namespace curved::coppermere
