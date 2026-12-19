// Numeric source-fitted Docks relief controls. See docks-relief-survey.json.
#pragma once
#include "world/landscape_data.hpp"
namespace curved::saltwake::docks_relief {
inline constexpr unsigned width=51, depth=56;
inline constexpr double east_min=-110.0, north_min=-44.0, step=1.76;
inline const LandscapeTable<float,2856> heights{"saltwake/docks-relief/heights"};
} // namespace curved::saltwake::docks_relief
