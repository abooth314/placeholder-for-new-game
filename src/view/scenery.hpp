#pragma once
#include "world/objects.hpp"
#include <cmath>
#include <numbers>
#include <optional>

namespace curved {
struct SceneryPose { h3::Vec point; double phase; };

inline std::optional<SceneryPose> wisp_pose(const Terrain &terrain, std::size_t index, double time) {
    constexpr std::array marks{std::array{22.1, -14.7}, std::array{-22.4, 15.4},
                               std::array{44.8, 2.7}, std::array{-4.0, 17.3}};
    const double age = std::fmod(time + index * 4.1, 12.1 + index * 2.3) / 3.6;
    if (age >= 1)
        return {};
    const auto &h = terrain.space();
    const auto &mark = marks.at(index);
    const double east = mark[0] + age * 2.1;
    const auto station = h.point(std::abs(east), east < 0 ? std::numbers::pi : 0);
    const auto ground = terrain.surface(h.offset(station, 0, 0, mark[1] + .31 * std::sin(age * 5)));
    return SceneryPose{h.offset(ground, 0, .32 + age * .87, 0), age};
}
} // namespace curved
