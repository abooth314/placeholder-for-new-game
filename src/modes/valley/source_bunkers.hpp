#pragma once
#include "modes/valley/source_survey.hpp"
#include "world/objects.hpp"
#include <array>
#include <vector>

namespace curved::valley {
// Isolated source-pivot bunker diagnostic; no active battlefield integration.
// Indices 0 north (492638), 1 south (573177), 2 Icewing (483753),
// 3 Stonehearth (389537). Pivot is not surveyed floor center.
struct SourceBunkers {
    explicit SourceBunkers(std::shared_ptr<const LandscapeContent> content, std::size_t target = 0,
                           unsigned seed = 41029);
    Terrain terrain;
    std::vector<PropPlacement> props;
    std::array<h3::Vec, 4> centers;
    std::array<double, 4> yaws;
    h3::Vec local(std::size_t index, double x, double y, double z) const;
    h3::Vec approach(std::size_t index) const;
};
}
