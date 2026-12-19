#pragma once

#include "world/objects.hpp"
#include "world/terrain.hpp"
#include <memory>
#include <vector>

namespace curved {
struct LandscapeContent;
namespace valley {
// Isolated southern-source fixture; this does not change the playable map.
struct SourceSouth {
    explicit SourceSouth(std::shared_ptr<const LandscapeContent> content, unsigned seed = 720083);
    Terrain terrain;
    std::vector<PropPlacement> props;
    h3::Vec hall_center;
    double hall_yaw;
    // Local Z is positive toward the source entry. Y is height above its floor.
    h3::Vec hall_point(double x, double y, double z) const;
    h3::Vec approach() const;
};
}
}
