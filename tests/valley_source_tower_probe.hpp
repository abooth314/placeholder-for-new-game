#pragma once
#include "modes/valley/source_towers.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

// Opt-in diagnostic. Catalog must contain the candidate tower recipe being
// tested; tower_index 0/1/2/3 selects west/east/Iceblood/Tower Point.
inline bool probe_source_tower(const curved::Catalog &catalog, std::size_t tower_index = 0) {
    using namespace curved;
    const valley::SourceTowers fixture(catalog.landscape_content);
    if (tower_index >= fixture.centers.size()) throw std::out_of_range("source tower probe index");
    const auto &terrain = fixture.terrain;
    const auto &space = terrain.space();
    const auto &recipe = catalog.visuals.at("valley:southern_tower_fullscale");
    World world(catalog, terrain, false, 4, std::span(fixture.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    constexpr double radius = .58;
    std::cout << "source-tower probe index=" << tower_index << " name=" << fixture.props[tower_index].name
              << " route_points=" << recipe.route_points.size() << '\n';
    std::vector<std::optional<h3::Vec>> points;
    points.reserve(recipe.route_points.size() + 1);
    points.push_back(fixture.approach(tower_index));
    bool valid = true;
    for (std::size_t i = 0; i < recipe.route_points.size(); ++i) {
        const auto &p = recipe.route_points[i];
        const auto desired = fixture.local(tower_index, p[0], p[1], p[2]);
        const auto support = world.walking_surface(desired, desired, radius);
        bool clear = false;
        std::cout << "  waypoint=" << i << " local=" << p[0] << ',' << p[1] << ',' << p[2]
                  << " support=" << bool(support);
        if (support) {
            const auto footing = world.acoustic_footing(*support);
            clear = space.dist(*support, desired) < .28 && terrain.body_clear(*support, 1.9) &&
                    world.position_clear(*support, radius);
            std::cout << " displacement=" << space.dist(*support, desired)
                      << " terrain_clear=" << terrain.body_clear(*support, 1.9)
                      << " body_clear=" << world.position_clear(*support, radius)
                      << " footing=" << (footing.object ? footing.object->name : "terrain");
        } else {
            const auto ground = terrain.surface(desired);
            std::cout << " ground_offset=" << space.height(ground) - space.height(desired);
        }
        // Inspect the requested point even if walking_surface rejected it.
        const auto overlap_at = support ? *support : desired;
        for (const auto &object : world.objects())
            if (object.enabled && object_body_overlap(object, space, space.offset(overlap_at, 0., .33, 0.),
                                                      radius, 1.57))
                std::cout << " overlap=[" << object.name << ']';
        std::cout << '\n';
        points.push_back(support);
        valid &= clear;
    }
    // Sample the full first-flight centerline at half-metre intervals,
    // including the turn landing beyond the high end. These diagnostics do
    // not change route admission or its pass/fail result.
    for (int step = 0; step <= 15; ++step) {
        const double z = -.5 * step;
        const double y = z >= -7. ? 3.475 - .49642857 * z : 6.95;
        const auto desired = fixture.local(tower_index, -6., y, z);
        const auto support = world.walking_surface(desired, desired, radius);
        std::cout << "  flight1 sample z=" << z << " y=" << y << " support=" << bool(support);
        if (support) {
            const auto footing = world.acoustic_footing(*support);
            std::cout << " displacement=" << space.dist(*support, desired)
                      << " terrain_clear=" << terrain.body_clear(*support, 1.9)
                      << " body_clear=" << world.position_clear(*support, radius)
                      << " footing=" << (footing.object ? footing.object->name : "terrain");
        } else {
            const auto ground = terrain.surface(desired);
            std::cout << " ground_offset=" << space.height(ground) - space.height(desired);
        }
        const auto overlap_at = support ? *support : desired;
        for (const auto &object : world.objects())
            if (object.enabled && object_body_overlap(object, space, space.offset(overlap_at, 0., .33, 0.),
                                                      radius, 1.57))
                std::cout << " overlap=[" << object.name << ']';
        std::cout << '\n';
    }
    if (!valid) {
        std::cout << "  rejected before movement: one or more route points lack clear nearby support\n";
        return false;
    }
    const auto actor = world.spawn("core:swordsman", 0, *points.front());
    if (!actor || !world.possess(actor) || space.dist(world.inspect(actor)->position, *points.front()) >= .5) {
        std::cout << "  approach spawn or possession failed\n";
        return false;
    }
    const auto move = [&](std::size_t from, std::size_t to, bool reverse) {
        if (!world.move_to(actor, *points[to])) {
            std::cout << "  first failure tower=" << tower_index << " from=" << from << " to=" << to
                      << " reverse=" << reverse << " move_to=false\n";
            for (const auto &f : world.path_failure_details())
                std::cout << "    reason=" << f.reason << " graph=" << f.search.graph_nodes
                          << " reached=" << f.search.reached_nodes << " starts=" << f.search.starts.size()
                          << " finishes=" << f.search.finishes.size() << '\n';
            return false;
        }
        unsigned ticks = 0;
        while (ticks < 1200 && space.dist(world.inspect(actor)->position, *points[to]) > .6) {
            world.step();
            ++ticks;
        }
        const auto *state = world.inspect(actor);
        const double remaining = state ? space.dist(state->position, *points[to]) : -1.;
        std::cout << "  segment " << from << " -> " << to << " reverse=" << reverse
                  << " ticks=" << ticks << " remaining=" << remaining
                  << " airborne=" << (state ? state->airborne : false) << '\n';
        if (!state || remaining > .6 || state->airborne) {
            std::cout << "  first failure tower=" << tower_index << " from=" << from << " to=" << to
                      << " reverse=" << reverse << " movement_incomplete\n";
            return false;
        }
        return true;
    };
    // points[0] is the terrain approach; points[i+1] is recipe waypoint i.
    for (std::size_t i = 1; i < points.size(); ++i)
        if (!move(i-1, i, false)) return false;
    for (std::size_t i = points.size() - 1; i > 0; --i)
        if (!move(i, i-1, true)) return false;
    return true;
}
