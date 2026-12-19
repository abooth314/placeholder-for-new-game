#pragma once
#include "math/hyperbolic.hpp"

namespace curved::saltwake {
// Retained surveys/recipes use the original compressed authoring basis. Convert
// that basis once at the battlefield boundary; actors and their speeds retain
// physical metres. Source game distances use yards.
inline constexpr double authored_metres_per_unit = .22;
inline constexpr double metres_per_source_unit = .9144;
inline constexpr double world_scale = metres_per_source_unit / authored_metres_per_unit;
inline constexpr double authored_curvature = 1024.;
inline constexpr double curvature = authored_curvature * world_scale;
inline h3::Space authoring_space() { return h3::Space(authored_curvature); }
} // namespace curved::saltwake
