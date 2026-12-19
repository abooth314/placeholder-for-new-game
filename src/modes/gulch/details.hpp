#pragma once
#include "modes/gulch/landform.hpp"

namespace curved::gulch {
struct Battlefield;

namespace detail {
inline constexpr Site rear_camp{51.65, 229.45, 0.};
inline constexpr Site forest_hollow{-103., 143., 0.};
inline constexpr Site forest_crossroads{-77., 28., 0.};
// Retail broken wagon placement 23606567. The old estimated cart pocket
// overlapped the root flare of a correctly surveyed woodland tree.
inline constexpr Site broken_cart{91.454665, -19.324379, 0.};
} // namespace detail

void place_map_details(Battlefield &field);
} // namespace curved::gulch
