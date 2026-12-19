#pragma once

#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace curved::coppermere {

// The graded variants use eighth-metre-per-metre steps. Each is an ordinary
// procedural recipe with collision approximating the same slope.
inline constexpr double fence_grade_step = .125;

struct FittedFence {
    h3::Vec position;
    std::string visual;
    double grade;
};

inline FittedFence fit_fence(const Terrain &terrain, h3::Vec center, double yaw, double scale,
                             double local_half_length, std::string_view base) {
    const auto &space = terrain.space();
    const double half = local_half_length * scale;
    const auto left = terrain.surface(space.offset(center, -half, 0., 0., yaw));
    const auto right = terrain.surface(space.offset(center, half, 0., 0., yaw));
    const double a = space.height(left), b = space.height(right);
    const int step = std::clamp(static_cast<int>(std::lround((b - a) / (2. * half * fence_grade_step))), -8, 8);
    std::string visual(base);
    if (step != 0)
        visual += step > 0 ? "_up" + std::to_string(step) : "_down" + std::to_string(-step);
    return {space.lift(center, (a + b) * .5), std::move(visual), step * fence_grade_step};
}

inline double fitted_fence_grade(std::string_view visual) {
    const auto up = visual.rfind("_up"), down = visual.rfind("_down");
    const bool positive = up != std::string_view::npos;
    const auto at = positive ? up + 3 : down == std::string_view::npos ? visual.size() : down + 5;
    if (at + 1 != visual.size() || visual[at] < '1' || visual[at] > '8') return 0.;
    return (positive ? 1. : -1.) * (visual[at] - '0') * fence_grade_step;
}

} // namespace curved::coppermere
