#pragma once
#include "world/terrain.hpp"
#include <cmath>

namespace curved {
// The queue, search admission and route follower must agree about a
// moving endpoint. Keep the height check independent of lateral drift
// so a nearby point on another floor cannot reuse this route.
inline bool same_route_target(const h3::Space &space, h3::Vec admitted, h3::Vec requested,
                              double tolerance = 2.3) {
    return space.dist(admitted, requested) < tolerance &&
           std::abs(space.height(admitted) - space.height(requested)) < .3;
}
} // namespace curved
