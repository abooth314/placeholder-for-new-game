#pragma once
#include "modes/valley/source_layout.hpp"
#include <optional>

namespace curved::valley {
// Wrath community reconstruction positions: not official server proof.
struct SourceBanner {
    std::array<double, 3> source_xyz, fermi_xyz;
    double source_heading;
    h3::Vec point;
    double native_yaw;
};
struct SourceBanners {
    explicit SourceBanners(std::shared_ptr<const LandscapeContent> content);
    // Only the 15 graveyard and fortification IDs have a reconstructed banner.
    std::optional<SourceBanner> get(const h3::Space &space, SourceAnchor id) const;
  private:
    std::array<std::array<double, 4>, 15> rows_{};
};
}
