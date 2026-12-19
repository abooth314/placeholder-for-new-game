#include "modes/valley/source_banners.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
const LandscapeTable<std::array<double, 4>, 15> banners{"valley/source-layout/banners"};
}
SourceBanners::SourceBanners(std::shared_ptr<const LandscapeContent> content) {
    if (!content) throw std::invalid_argument("Source banners require prepared landscape content");
    LandscapeEvaluation scope(std::move(content));
    const auto &values = banners.values();
    std::copy(values.begin(), values.end(), rows_.begin());
    for (const auto &row : rows_)
        for (const double value : row)
            if (!std::isfinite(value)) throw std::runtime_error("Nonfinite Valley source banner");
}
std::optional<SourceBanner> SourceBanners::get(const h3::Space &space, SourceAnchor id) const {
    const auto i = static_cast<unsigned>(id);
    if (i >= static_cast<unsigned>(SourceAnchor::Count))
        throw std::out_of_range("Unknown Valley source anchor");
    if (i >= rows_.size()) return std::nullopt;
    const auto [x, y, z, heading] = rows_[i];
    const std::array<double, 3> fermi{-250. - y, x + 324.235, z};
    const auto point = space.from_fermi(fermi[0], fermi[1], fermi[2]);
    // Source heading is +X north at zero and turns toward +Y west.
    const auto target = space.from_fermi(fermi[0] - std::sin(heading),
                                         fermi[1] + std::cos(heading), fermi[2]);
    const auto direction = space.log(point, target);
    const auto frame = space.frame(point);
    const double yaw = std::atan2(space.dot(direction, frame.east), space.dot(direction, frame.north));
    return SourceBanner{{x,y,z}, fermi, heading, point, yaw};
}
}
