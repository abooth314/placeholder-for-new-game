#pragma once
#include "world/objects.hpp"
#include "world/terrain.hpp"
#include <array>
#include <memory>
#include <vector>

namespace curved {
struct LandscapeContent;
namespace valley {
// Isolated TBC/map30 source tower fixture, not the playable battlefield.
// Towers 0 and 1 are west (586925) and east (586927); 2 is
// Iceblood (586934), 3 is Tower Point (586928). +Z is the
// source-informed provisional entry direction, not proven walkability.
struct SourceTowers {
    explicit SourceTowers(std::shared_ptr<const LandscapeContent> content, unsigned seed = 720083);
    Terrain terrain;
    std::vector<PropPlacement> props;
    std::array<h3::Vec, 4> centers;
    std::array<double, 4> yaws;
    h3::Vec local(std::size_t tower, double x, double y, double z) const;
    h3::Vec approach(std::size_t tower) const;
};
}
}
