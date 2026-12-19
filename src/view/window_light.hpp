#pragma once

#include "math/hyperbolic.hpp"
#include "view/weather.hpp"
#include <algorithm>
#include <array>

namespace curved {

// The map currently has a fixed daylight sky, not a moving sun. Use the same
// direction components used by the mesh shader, in the local ground frame, and a
// small diffuse sky contribution for windows on the shaded side.
inline h3::Vec window_outward(const h3::Space &space, h3::Vec position, double yaw,
                              const std::array<float, 3> &local_normal) {
    const auto frame = space.frame(position, yaw);
    return space.unit(frame.east * local_normal[0] + frame.up * local_normal[1] +
                      frame.north * local_normal[2]);
}

inline double window_daylight(const h3::Space &space, h3::Vec position, double yaw,
                              const std::array<float, 3> &local_normal, bool daylight, Weather weather) {
    if (!daylight)
        return 0.;
    const auto frame = space.frame(position);
    const auto sun = space.unit(frame.east * -.45 + frame.up * .85 + frame.north * .30);
    const double facing = std::max(0., space.dot(window_outward(space, position, yaw, local_normal), sun));
    const double sky = weather == Weather::Clear ? 1. : .42;
    return sky * (.22 + .78 * facing);
}
} // namespace curved
