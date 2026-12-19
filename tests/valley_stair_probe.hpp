#pragma once

#include "modes/valley/battlefield.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <span>
#include <stdexcept>
#include <vector>

// Focused diagnostic only: compare the active Emberwatch placement with the
// same tower in isolation, keeping the battlefield terrain unchanged.
inline void probe_emberwatch_stairs(const curved::Catalog &catalog,
                                    const curved::valley::Battlefield &field, bool sample_only = false) {
    const auto placement = std::find_if(field.props.begin(), field.props.end(), [](const auto &prop) {
        return prop.name == "Emberwatch Tower" && prop.visual == "valley:southern_tower";
    });
    if (placement == field.props.end())
        throw std::runtime_error("Emberwatch tower probe cannot find the active placement");
    const std::vector<curved::PropPlacement> isolated{*placement};
    const auto &space = field.terrain.space();
    constexpr double radius = .58;
    constexpr std::array<double, 9> zs{.6, 1., 1.5, 2., 2.5, 3., 3.5, 4., 4.2};
    for (const bool full : {true, false}) {
        const auto props = full ? std::span<const curved::PropPlacement>(field.props)
                                : std::span<const curved::PropPlacement>(isolated);
        curved::World world(catalog, field.terrain, false, 4, props, false);
        world.ai = world.combat = false;
        world.reinforce_rate = 0;
        std::cout << "Emberwatch stair probe scene=" << (full ? "full" : "tower-only") << '\n';
        std::array<std::optional<curved::h3::Vec>, zs.size()> points;
        for (std::size_t i = 0; i < zs.size(); ++i) {
            const double z = zs[i], y = 5.4 + .5 * (z - .6);
            const auto desired = space.offset(placement->position, -6.2 * placement->scale,
                                              y * placement->scale, z * placement->scale, placement->yaw);
            const auto support = world.walking_surface(desired, desired, radius);
            points[i] = support;
            std::cout << "  sample z=" << z << " y=" << y << " support=" << bool(support);
            if (support) {
                const auto footing = world.acoustic_footing(*support);
                std::cout << " displacement=" << space.dist(*support, desired)
                          << " terrain_clear=" << field.terrain.body_clear(*support, 1.9)
                          << " body_clear=" << world.position_clear(*support, radius)
                          << " footing=" << (footing.object ? footing.object->name : "terrain");
                for (const auto &other : world.objects())
                    if (other.enabled && curved::object_body_overlap(other, space,
                            space.offset(*support, 0., .33, 0.), radius, 1.57))
                        std::cout << " overlap=[" << other.name << ']';
            } else {
                const auto ground = field.terrain.surface(desired);
                std::cout << " ground_offset=" << space.height(ground) - space.height(desired)
                          << " terrain_legal=" << field.terrain.legal(ground)
                          << " desired_clear=" << world.position_clear(desired, radius);
                for (const auto &other : world.objects())
                    if (other.enabled && curved::object_body_overlap(other, space,
                            space.offset(desired, 0., .33, 0.), radius, 1.57))
                        std::cout << " desired_overlap=[" << other.name << ']';
            }
            std::cout << '\n';
        }
        if (sample_only) return;
        auto actor = points.front() ? world.spawn("core:swordsman", 0, *points.front()) : curved::Handle{};
        if (!actor || !world.possess(actor)) {
            std::cout << "  could not spawn or possess probe actor\n";
            continue;
        }
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            for (const bool reverse : {false, true}) {
                const auto &from = points[i + (reverse ? 1 : 0)];
                const auto &to = points[i + (reverse ? 0 : 1)];
                if (!from || !to) {
                    std::cout << "  segment=" << i << " reverse=" << reverse << " missing_support\n";
                    continue;
                }
                const bool teleported = world.teleport(actor, *from);
                const bool requested = teleported && world.move_to(actor, *to);
                unsigned ticks = 0;
                if (requested)
                    while (ticks < 500 && space.dist(world.inspect(actor)->position, *to) > .3) {
                        world.step();
                        ++ticks;
                    }
                const auto *current = world.inspect(actor);
                std::cout << "  segment=" << i << " reverse=" << reverse << " teleported=" << teleported
                          << " requested=" << requested << " ticks=" << ticks
                          << " remaining=" << (current ? space.dist(current->position, *to) : -1.)
                          << " airborne=" << (current ? current->airborne : false) << '\n';
                if (!requested)
                    for (const auto &failure : world.path_failure_details())
                        std::cout << "    failure=" << failure.reason << " graph=" << failure.search.graph_nodes
                                  << " reached=" << failure.search.reached_nodes
                                  << " starts=" << failure.search.starts.size()
                                  << " finishes=" << failure.search.finishes.size() << '\n';
            }
        }
    }
}
