#pragma once

#include "world/terrain.hpp"
#include <memory>

namespace curved {
struct LandscapeContent;
namespace valley {
// Diagnostic source-height survey; not the active battlefield. Construct Terrain
// with curvature radius source_survey_curvature and this recipe.
inline constexpr double source_survey_curvature = 1024.;
MapRecipe source_survey_recipe(std::shared_ptr<const LandscapeContent> content);
}
}
