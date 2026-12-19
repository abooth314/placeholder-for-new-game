#pragma once
#include "math/hyperbolic.hpp"
#include "world/landscape_data.hpp"
#include <array>
#include <memory>
#include <string_view>

namespace curved::valley {
// Stable packed row order; the first 17 are client markers, the last two
// community-reconstructed creature spawns. Neither is a terrain-floor query.
enum class SourceAnchor : unsigned {
    StormpikeAidStation, StormpikeGraveyard, StonehearthGraveyard, SnowfallGraveyard,
    IcebloodGraveyard, FrostwolfGraveyard, FrostwolfReliefHut,
    DunBaldarSouthBunker, DunBaldarNorthBunker, IcewingBunker, StonehearthBunker,
    IcebloodTower, TowerPoint, EastFrostwolfTower, WestFrostwolfTower,
    IrondeepMine, ColdtoothMine, VanndarSpawn, DrektharSpawn, Count
};
enum class SourceAnchorRole { ClientAreaPoiMarker, ReconstructedGeneralSpawn };
struct SourceLayout {
    explicit SourceLayout(std::shared_ptr<const LandscapeContent> content);
    std::array<double, 3> source_xyz(SourceAnchor id) const;
    std::array<double, 3> fermi_xyz(SourceAnchor id) const;
    h3::Vec point(const h3::Space &space, SourceAnchor id) const;
    static SourceAnchorRole role(SourceAnchor id);
    static std::string_view name(SourceAnchor id);
  private:
    std::array<std::array<double, 3>, static_cast<unsigned>(SourceAnchor::Count)> anchors_{};
};
}
