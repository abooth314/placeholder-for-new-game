#pragma once
#include "math/hyperbolic.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace curved {
class World;
struct RuneSite;
struct RuneStroke {
    h3::Vec from, to;
    bool rim;
};

struct RuneGroundMesh {
    std::span<const h3::Vec> points;
    std::span<const std::array<double, 2>> chart_points;
    std::span<const std::uint32_t> indices;
};
std::vector<RuneStroke> rune_art(const World &world, const RuneSite &site, const RuneGroundMesh &ground,
                                 std::string_view presentation_id = "core:rune_place");
} // namespace curved
