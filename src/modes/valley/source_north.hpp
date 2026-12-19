#pragma once
#include "modes/valley/source_survey.hpp"
#include "world/objects.hpp"
#include <vector>

namespace curved::valley {
// Isolated source-height diagnostic, not the active Valley battlefield.
// The source floor centroid and approximate portal direction anchor the hall.
struct SourceNorthSlice {
    explicit SourceNorthSlice(std::shared_ptr<const LandscapeContent> content);
    Terrain terrain;
    std::vector<PropPlacement> props;
    h3::Vec hall_center, approach;
    double hall_yaw;
    // Physical local coordinates relative to the hall's floor center, +Z outward.
    h3::Vec local(double x, double y, double z) const;
    h3::Vec entrance() const { return local(0, 0, 25); }
    h3::Vec floor() const { return local(0, 0, 0); }
};
}
