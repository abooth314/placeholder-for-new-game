#include "modes/valley/source_survey.hpp"
#include "modes/valley/source_triangles.hpp"
#include "world/landscape_data.hpp"
#include <stdexcept>

namespace curved::valley {
namespace {
constexpr unsigned columns = 121, rows = 365;
constexpr double east0 = -400., north0 = -1425.765;
// Cover the complete source-triangle crop with near-eight-metre navigation cells.
constexpr double east_step = (25. / 6.) * 229. / (columns - 1);
constexpr double north_step = (25. / 6.) * 697. / (rows - 1);
} // namespace

MapRecipe source_survey_recipe(std::shared_ptr<const LandscapeContent> content) {
    if (!content) throw std::invalid_argument("Source survey requires prepared landscape content");
    LandscapeEvaluation scope(content);
    const auto samples = std::make_shared<const SourceTriangles>(content);

    MapRecipe map;
    map.id = "valley:source-survey";
    map.name = "Source terrain survey";
    map.description = "Diagnostic sampled source heightfield";
    map.radius = 1650.;
    map.curvature_radius = source_survey_curvature;
    map.generate_scenery = false;
    map.grass = {.74f, .82f, .88f};
    map.road_color = {.48f, .43f, .37f};
    map.fog_color = {.61f, .72f, .81f};
    map.fog_density = .0012;
    map.ambient_light = 1.02;
    TerrainLayout layout{};
    layout.height = [samples](double east, double north) {
        return samples->sample(east, north).height.value_or(0.);
    };
    layout.trail = [](double, double) { return 0.; };
    // Source hole cells are retained but not cut in this ground-only preview:
    // their below-ground floors and exact clipping need matching native geometry.
    layout.ground_rim = [samples](double east, double north) {
        const auto sample = samples->sample(east, north);
        return sample.state == SourceTriangleState::Missing || !sample.height ? -1. : 1.;
    };
    layout.surface_detail = [](double, double) { return 25. / 6.; };
    layout.surface_detail_passes = 2;
    FermiStrip strip{[](double) { return 0.; }, {}, {}};
    for (unsigned i = 0; i < columns; ++i) strip.east.push_back(east0 + east_step * i);
    for (unsigned i = 0; i < rows; ++i) strip.north.push_back(north0 + north_step * i);
    layout.strip = std::move(strip);
    map.layout = std::move(layout);
    return retain_landscape(std::move(map));
}
} // namespace curved::valley
