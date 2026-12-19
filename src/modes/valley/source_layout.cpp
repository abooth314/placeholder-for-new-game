#include "modes/valley/source_layout.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::valley {
namespace {
constexpr unsigned count = static_cast<unsigned>(SourceAnchor::Count);
const LandscapeTable<std::array<double, 3>, count> anchors{"valley/source-layout/anchors"};
constexpr std::array<std::string_view, count> names{
    "site.stormpike-aid-station", "site.stormpike-graveyard", "site.stonehearth-graveyard",
    "site.snowfall-graveyard", "site.iceblood-graveyard", "site.frostwolf-graveyard",
    "site.frostwolf-relief-hut", "site.dun-baldar-south-bunker", "site.dun-baldar-north-bunker",
    "site.icewing-bunker", "site.stonehearth-bunker", "site.iceblood-tower", "site.tower-point",
    "site.east-frostwolf-tower", "site.west-frostwolf-tower", "site.irondeep-mine",
    "site.coldtooth-mine", "npc.11948", "npc.11946"};
unsigned index(SourceAnchor id) {
    const auto value = static_cast<unsigned>(id);
    if (value >= count) throw std::out_of_range("Unknown Valley source anchor");
    return value;
}
}
SourceLayout::SourceLayout(std::shared_ptr<const LandscapeContent> content) {
    if (!content) throw std::invalid_argument("Source layout requires prepared landscape content");
    LandscapeEvaluation scope(std::move(content));
    const auto &rows = anchors.values();
    std::copy(rows.begin(), rows.end(), anchors_.begin());
    for (const auto &row : anchors_)
        for (double value : row)
            if (!std::isfinite(value)) throw std::runtime_error("Nonfinite Valley source anchor");
}
std::array<double, 3> SourceLayout::source_xyz(SourceAnchor id) const { return anchors_[index(id)]; }
std::array<double, 3> SourceLayout::fermi_xyz(SourceAnchor id) const {
    const auto [x, y, z] = source_xyz(id);
    return {-250. - y, x + 324.235, z};
}
h3::Vec SourceLayout::point(const h3::Space &space, SourceAnchor id) const {
    const auto [east, north, height] = fermi_xyz(id);
    return space.from_fermi(east, north, height);
}
SourceAnchorRole SourceLayout::role(SourceAnchor id) {
    return index(id) < 17 ? SourceAnchorRole::ClientAreaPoiMarker : SourceAnchorRole::ReconstructedGeneralSpawn;
}
std::string_view SourceLayout::name(SourceAnchor id) { return names[index(id)]; }
}
