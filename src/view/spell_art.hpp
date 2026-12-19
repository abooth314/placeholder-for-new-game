#pragma once
#include "content/visuals_content.hpp"
#include <array>
#include <vector>

namespace curved {
// The sampler emits physical local metres. The renderer alone attaches these
// to native event points, camera-facing frames, visible links and real supports.
struct SpellDraw {
    VisualOpKind kind;
    std::array<double, 3> a{}, b{};
    std::array<float, 3> color{};
    double width = 1, size = .16, rotation = 0, radius = 0, spark_rise = 0;
    int sides = 16, spokes = 0;
    std::array<float, 3> spark_color{};
    std::string_view visual;
    const VisualScalar *spark_expression = nullptr;
    double tail_fraction = 0;
    bool ground = false;
    bool facing = false, rim = false, spark_rim = false;
};
std::vector<SpellDraw> sample_spell_art(const SpellVisualRecipe &, VisualClock, double fade);
} // namespace curved
