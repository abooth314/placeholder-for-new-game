#pragma once
#include "modes/coppermere/landform.hpp"
#include "modes/stable_mounts.hpp"
#include "modes/starting_area.hpp"
#include "world/objects.hpp"

namespace curved::coppermere {

enum class Pickup { Swiftness, Renewal, Fury, Count };
inline constexpr std::size_t pickup_count = static_cast<std::size_t>(Pickup::Count);
inline constexpr std::array pickup_names{"Swiftness", "Renewal", "Fury"};
inline constexpr double supply_reach = 1.45;

struct Objective {
    h3::Vec flag, yard, pickup;
    std::size_t banner, contested, beacon, lantern;
    std::array<std::size_t, pickup_count> supplies;
};

struct StartArea : StartingArea {
    h3::Vec yard, exit_road;
    std::array<std::size_t, 2> open_leaves{};
};

struct Battlefield {
    explicit Battlefield(bool grass_blades = true, std::shared_ptr<const LandscapeContent> content = {});
    explicit Battlefield(const Catalog &catalog, bool grass_blades = true) : Battlefield(grass_blades, catalog.landscape_content) {}
    Terrain terrain;
    std::vector<PropPlacement> props;
    std::vector<MountSite> mounts;
    std::array<Objective, site_count> objectives{};
    std::array<StartArea, team_count> starts{};
    // Trees, land plants, underwater plants, floating debris, small props.
    std::array<std::size_t, 5> surveyed_scenery{}, omitted_scenery{};
    h3::Vec surface(double east, double north) const;
    h3::Vec surface(Location location) const {
        return surface(location.east, location.north);
    }
    double heading(h3::Vec from, h3::Vec toward) const;

  private:
    std::size_t add(std::string visual, std::string name, h3::Vec point, double yaw = 0, double scale = 1,
                    int team = -1, bool enabled = true);
    void place_camps();
    void place_worksites();
    void place_fence(std::span<const Location> posts, const char *name);
    void place_outcrops();
    void place_details();
    void place_survey_scenery(bool trees);
    void place_interior_details();
    void place_upper_structures();
    void place_trees();
    void place_verges();
    void place_landscape();
    bool in_worksite(h3::Vec point, std::size_t site, double width, double depth) const;
};

} // namespace curved::coppermere
