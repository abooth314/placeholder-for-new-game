#pragma once
#include "modes/gulch/landform.hpp"
#include "modes/gulch/trees.hpp"
#include "world/objects.hpp"

namespace curved::gulch {
inline constexpr double supply_reach = 1.55;

inline constexpr std::size_t lobby_ramp_barrier = 3;

struct Battlefield {
    explicit Battlefield(std::uint32_t seed = 489057, std::shared_ptr<const LandscapeContent> content = {});
    explicit Battlefield(const Catalog &catalog, std::uint32_t seed = 489057) : Battlefield(seed, catalog.landscape_content) {}

    Terrain terrain;
    std::vector<PropPlacement> props;
    std::array<h3::Vec, team_count> flags, yards, gates, balconies, roofs;
    std::array<h3::Vec, team_count> tunnel_mouths;
    std::array<std::array<h3::Vec, 2>, team_count> guard_spawns;
    std::array<h3::Vec, supplies.size()> pickups;
    std::array<std::array<std::size_t, lobby_ramp_barrier + 1>, team_count> barriers;
    std::array<std::size_t, team_count> standards;
    std::array<std::size_t, supplies.size()> pickup_models;
    std::vector<TreeDecision> reference_trees;
    std::vector<TreeDecision> reference_scenery;

    h3::Vec surface(double west, double north) const;
    h3::Vec surface(Site site) const {
        return surface(site.west, site.north);
    }
    h3::Vec hall_point(int team, double across, double rise, double along) const;
    h3::Vec hall_point(int team, HallSite site) const {
        return hall_point(team, site.across, site.rise, site.along);
    }
    std::array<double, 3> hall_coordinates(int team, h3::Vec point) const;
    h3::Vec approach_point(int team, Lane lane, std::size_t leg) const;
    h3::Vec roof_point(int team, std::size_t leg) const;
    h3::Vec yard_exit_point(int team, std::size_t leg, double lateral) const;
    double heading(h3::Vec from, h3::Vec toward) const;

  private:
    h3::Vec hall_anchor(int team) const;
    std::size_t add(std::string visual, std::string name, h3::Vec point, double yaw = 0., double scale = 1.,
                    int team = -1, bool enabled = true);
    void place_base(int team);
    void place_terrain_props();
    void place_tunnel_floors();
};

} // namespace curved::gulch
