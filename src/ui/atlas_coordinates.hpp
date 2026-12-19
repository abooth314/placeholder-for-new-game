#pragma once
#include <array>

namespace curved {
// Terrain atlas coordinates increase with native east and north. Screen and
// texture coordinates increase downward, so this conversion is its own inverse.
inline std::array<double, 2> north_up_atlas_coordinates(std::array<double, 2> coordinates) {
    return {coordinates[0], -coordinates[1]};
}
} // namespace curved
