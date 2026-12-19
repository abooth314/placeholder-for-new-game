#pragma once
#include "modes/valley/source_survey.hpp"
#include "world/objects.hpp"
#include <vector>

namespace curved::valley {
// Independent source-height bridge diagnostic, not an active battlefield.
struct SourceBridgeSlice {
    explicit SourceBridgeSlice(std::shared_ptr<const LandscapeContent> content);
    Terrain terrain;
    std::vector<PropPlacement> props;
    h3::Vec bridge_center;
    double bridge_yaw;
    h3::Vec local(double x, double y, double z) const;
    // Adapted visible/supported deck profile, not an exact source mesh query.
    h3::Vec deck(double z) const;
    h3::Vec approach(int side) const;
};
}
