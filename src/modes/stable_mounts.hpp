#pragma once
#include "sim/world.hpp"
#include <stdexcept>

namespace curved {

inline constexpr auto mount_unit = "core:mount";

struct MountSite {
    h3::Vec position;
    double yaw;
};

inline void place_stable_mounts(World &world, std::span<const MountSite> sites, int faction) {
    for (const auto &site : sites)
        if (!world.add_animal(mount_unit, site.position, site.yaw, faction))
            throw std::runtime_error("Invalid stable horse habitat");
}

} // namespace curved
