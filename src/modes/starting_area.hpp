#pragma once
#include "sim/limits.hpp"
#include "world/terrain.hpp"

namespace curved {

inline constexpr unsigned battleground_preparation_seconds = 10;
inline constexpr auto battleground_preparation_ticks =
    static_cast<std::uint64_t>(battleground_preparation_seconds / limits::step);

// Positions and orders use the gate's native tangent frame. Positive distances
// point out of the starting area.
struct StartingArea {
    h3::Vec gate, muster;
    double yaw;
    std::size_t barrier;
    std::optional<h3::Vec> interior_floor;
    double floor_exit = 0.;

    h3::Vec point(const Terrain &terrain, double lane, double from_gate) const {
        const auto &space = terrain.space();
        if (interior_floor && from_gate <= floor_exit) {
            const double heading = space.transport_yaw(gate, *interior_floor, yaw);
            const auto axes = space.frame(*interior_floor, heading);
            const auto forward = space.log(*interior_floor, gate);
            return space.exp(*interior_floor, axes.east * lane + forward + axes.north * from_gate);
        }
        return terrain.surface(space.offset(gate, lane, 0, from_gate, yaw));
    }

    double progress(const Terrain &terrain, h3::Vec position) const {
        const auto &space = terrain.space();
        return space.dot(space.frame(gate, yaw).north, space.log(gate, position));
    }

    double heading(const Terrain &terrain, h3::Vec position) const {
        return terrain.space().transport_yaw(gate, position, yaw);
    }
};

} // namespace curved
