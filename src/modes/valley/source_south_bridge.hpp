#pragma once
#include "world/objects.hpp"
#include "world/terrain.hpp"
#include <memory>
#include <vector>
namespace curved {
struct LandscapeContent;
namespace valley {
// TBC 586276 pivot; yaw-only native deck and locally graded approaches.
struct SourceSouthBridge {
    explicit SourceSouthBridge(std::shared_ptr<const LandscapeContent> content);
    Terrain terrain;
    std::vector<PropPlacement> props;
    h3::Vec bridge_center;
    double bridge_yaw;
    h3::Vec local(double x, double y, double z) const;
    h3::Vec deck(double z) const;
    h3::Vec approach(int side) const;
};
}
}
