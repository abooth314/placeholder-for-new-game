#pragma once
#include "modes/stable_mounts.hpp"
#include "modes/starting_area.hpp"
#include "world/objects.hpp"

namespace curved::valley {

struct Passage;

inline constexpr int team_count = 2;
constexpr int guard_faction(int team) { return team + team_count; }
inline constexpr int mounts_faction = team_count * 2;
inline constexpr std::string_view map_name = "Rimegate Valley";
inline constexpr double frostbrook_bridge_east = 15.;

enum class SiteKind { Graveyard, Tower, Mine };

struct Site {
    std::string name;
    SiteKind kind;
    int owner;
    h3::Vec flag;
    std::size_t banner;
    std::size_t tower = 0, ruin = 0;
};

struct Stronghold {
    h3::Vec muster, captain, general, gate;
    std::array<h3::Vec, 4> marshal_posts;
    std::array<std::size_t, 3> graveyards;
    std::array<std::size_t, 4> towers;
    std::size_t mine;
};

struct RouteMetrics {
    double footprint_area = 0, length = 0, width = 0, keep_distance = 0;
    double road_distance = 0, road_chart_distance = 0, shortest_ground_route = 0;
    double max_road_grade = 0, road_rise = 0, highest_ridge = 0;
    unsigned blocked_direct_samples = 0;
    bool road_walkable = true;
};

struct PassageMetrics {
    double distance = 0, max_grade = 0, road_separation = 0;
    bool walkable = true;
};

struct Battlefield {
    Battlefield(std::shared_ptr<const LandscapeContent> content = {});
    explicit Battlefield(const Catalog &catalog) : Battlefield(catalog.landscape_content) {}
    Terrain terrain;
    std::vector<PropPlacement> props;
    std::vector<MountSite> mounts;
    std::vector<Site> sites;
    std::array<Stronghold, team_count> strongholds;
    std::array<StartingArea, team_count> starts;
    std::size_t middle;
    // District placements use the original local station coordinates. Long
    // travel uses the measured Fermi north coordinate and a road offset.
    h3::Vec point(double east, double north) const;
    h3::Vec road_point(double north, double east = 0.) const;
    h3::Vec passage_point(const Passage &passage, double north, double east_offset = 0.) const;
    h3::Vec landmark_point(const Passage &passage) const;
    PassageMetrics measure_passage(const Passage &passage) const;
    h3::Vec march_toward(h3::Vec from, h3::Vec to, double lane) const;
    RouteMetrics measure_routes() const;

  private:
    void place_landmarks();
};

} // namespace curved::valley
