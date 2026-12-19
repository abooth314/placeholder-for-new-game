#pragma once
#include "modes/stormglass/art.hpp"

namespace curved::stormglass {

struct Battlefield {
    explicit Battlefield(Catalog &catalog);

    Terrain terrain;
    std::vector<PropPlacement> props;
    std::array<PlacementFrame, landmarks.size()> buildings;
    std::array<PlacementFrame, teams> starts;
    std::array<PlacementFrame, 3> annexes;
    std::array<Bridge, spans.size()> bridges;
    std::array<h3::Vec, landmarks.size()> courts, yards;
    std::array<h3::Vec, teams> landings;
    std::array<h3::Vec, caches.size()> supplies;
    std::array<double,caches.size()> supply_adjustments{};
    std::array<std::array<std::size_t,3>, landmarks.size()> masts;
    std::array<std::size_t, landmarks.size()> waystones;
    std::array<std::size_t, teams> gates;
    std::array<std::size_t, teams> bubbles;
    std::array<std::size_t, caches.size()> supply_models;
    h3::Vec flag_home;

    h3::Vec surface(double east, double north) const;
    h3::Vec surface(Site site) const { return surface(site.east, site.north); }
    h3::Vec launch_slot(int team, std::size_t slot) const;
    double heading(h3::Vec from, h3::Vec to) const;

  private:
    std::size_t add(std::string_view asset, std::string_view name, h3::Vec point, double yaw = 0.,
                    double scale = 1., int team = -1, bool enabled = true, GroundEffectTag effect = {});
    void dress_land();
};

} // namespace curved::stormglass
