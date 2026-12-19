#pragma once
#include "modes/tideglass/landform.hpp"
namespace curved::tideglass::ship_fit {
// 427035: source deck portal z=9.286; raised deck z=14.495; hull width ~25.
inline constexpr Site site=from_source(1430.9,999.35);
inline constexpr double upper_floor=(14.495-9.286)*source_scale;
inline constexpr double hold_floor=-4.75;
inline constexpr double aft=-26.;
inline double yaw() { return fitted_heading(site,std::numbers::pi/2); }
}
