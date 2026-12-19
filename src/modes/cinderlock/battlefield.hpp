#pragma once
#include "modes/cinderlock/routes.hpp"
#include "world/objects.hpp"

namespace curved::cinderlock {

inline constexpr std::size_t team_count = 2, roster_size = 10;
inline constexpr double pickup_reach = 1.8;
inline constexpr std::array pickup_names{"Berserking", "Berserking", "Restoration", "Restoration"};

struct StartRoom {
    h3::Vec floor, gate, muster, release;
    double yaw, facing; // Room geometry axis and independently measured deployment facing.
    std::size_t barrier, second_barrier;
};

struct Battlefield {
    explicit Battlefield(std::uint32_t seed = 183004, std::shared_ptr<const LandscapeContent> content = {});
    explicit Battlefield(const Catalog &catalog, std::uint32_t seed = 183004) : Battlefield(seed, catalog.landscape_content) {}
    h3::Vec surface(Station station) const;
    h3::Vec start_slot(std::size_t team, std::size_t slot) const;
    h3::Vec start_drop_launch(std::size_t team, double side = 0.) const;

    Terrain terrain;
    RailNetwork tracks;
    std::vector<PropPlacement> props;
    std::array<StartRoom, team_count> rooms{};
    std::array<h3::Vec, depot_count> terminals{};
    std::array<h3::Vec, switch_count> points{};
    std::array<h3::Vec, pickup_sites.size()> pickups{};
    std::array<std::size_t, pickup_sites.size()> pickup_models{};
    std::array<std::size_t, 5> shutters{};
    std::vector<std::size_t> roof;
    std::array<h3::Vec, 2> scenic_track{};

  private:
    std::size_t place(std::string_view recipe, h3::Vec point, double yaw = 0., double scale = 1.,
                      int team = -1, bool enabled = true, std::string name = {});
    void build_cavern();
    void build_rail(const RailCurve &curve);
    void build_rooms();
    void build_chambers();
    void dress_chambers();
    void build_shaft();
    void build_bridges();
    void build_covered_routes();
};

} // namespace curved::cinderlock
