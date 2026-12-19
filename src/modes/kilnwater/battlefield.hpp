#pragma once
#include "world/landscape_data.hpp"
#include "modes/starting_area.hpp"
#include "world/objects.hpp"
#include <span>

namespace curved::kilnwater {

inline constexpr char id[] = "kilnwater:narrows", title[] = "Kilnwater Narrows";
inline constexpr int teams = 2;
inline constexpr double curvature = 256., source_scale = .55;
inline constexpr double quarter_turn = 1.5707963267948966, half_turn = 2 * quarter_turn;
// West is positive Fermi X. Source north is positive Fermi Y. The atlas draws east right.
struct Site { double west, north; };
struct FoliageEnvelope {h3::Vec position;double height,radius;};
struct StructureSite {
    unsigned source_id;
    const char *visual, *name;
    Site site;
    double height, source_yaw, scale, unit, source_center_x, source_center_y, width, depth, floor;
    bool detailed;
};

double fit_source(double delta);
Site survey_site(double source_north, double source_west);
std::span<const StructureSite> structures();
const StructureSite &structure(unsigned source_id);
double native_heading(const h3::Space &space, Site site, double source_yaw);
h3::Vec structure_origin(const h3::Space &space, const StructureSite &site);
double structure_heading(const h3::Space &space, const StructureSite &site);
h3::Vec structure_point(const h3::Space &space, const StructureSite &site, double x, double y, double z);
MapRecipe field_recipe();
double surveyed_height(double west, double north);
double trail_at(double west, double north);
bool inside_reach(double west, double north);
std::span<const Site> battle_route();
Site perimeter_site(int sector, double fraction = 1.);

inline const LandscapeTable<Site,2> supply_sites{"kilnwater/controls-battlefield-hpp/supply_sites"};

struct Battlefield {
    explicit Battlefield(std::uint32_t seed = 720083, std::shared_ptr<const LandscapeContent> content = {});
    explicit Battlefield(const Catalog &catalog, std::uint32_t seed = 720083) : Battlefield(seed, catalog.landscape_content) {}
    Terrain terrain;
    std::vector<PropPlacement> props;
    std::vector<FoliageEnvelope> foliage;
    std::array<StartingArea, teams> starts{};
    std::array<h3::Vec, teams> graves{};
    std::array<double, teams> grave_yaws{};
    std::array<std::array<h3::Vec, 4>, teams> guard_posts{};
    std::array<std::size_t, supply_sites.size()> supplies{};
    std::array<std::size_t, 2> domes{};
    std::size_t structure_count = 0, scenery_count = 0, furnishing_count = 0, clearance_omissions = 0;
    std::vector<unsigned> clearance_omission_ids;

    h3::Vec surface(Site site) const;
    h3::Vec source_surface(double north, double west) const;
    h3::Vec landmark_point(unsigned source_id, double source_x, double source_y, double source_z) const;
    h3::Vec dock_point(double source_x, double source_y, double source_z) const;
    h3::Vec return_point(int team, unsigned slot) const;

  private:
    std::size_t place(const char *recipe, const char *name, h3::Vec point, double yaw = 0., double scale = 1.,
                      int faction = -1, bool enabled = true);
    void place_landscape();
};
} // namespace curved::kilnwater
