#pragma once
#include "sim/world.hpp"

namespace curved::test {
// Advance the ordinary fixed tick until the native release. Bows and
// catapults retain their preparation time even through the explicit API.
inline bool wait_for_shots(World &world, std::uint64_t total) {
    for (int tick = 0; tick < 24 && world.stats().shots < total; ++tick)
        world.step();
    return world.stats().shots == total;
}
inline bool launch(World &world, Handle source, Handle target) {
    const auto before = world.stats().shots;
    return world.use_primary(source, target) && wait_for_shots(world, before + 1) &&
           !world.projectiles().empty();
}
} // namespace curved::test
