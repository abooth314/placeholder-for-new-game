#pragma once
#include "world/landscape_data.hpp"

#include "world/objects.hpp"
#include "modes/saltwake/ship_art.hpp"
#include "modes/saltwake/scale.hpp"
#include <array>
#include <cstdint>
#include <string_view>

namespace curved::saltwake {

inline constexpr char session[] = "saltwake:strait";
inline constexpr char title[] = "Saltwake Strait";
inline constexpr unsigned teams = 2, fighters = 40, gate_count = 3;
inline constexpr double sea_level = 0.;
inline constexpr double workshop_heading=.01370143,docks_heading=-1.6103,
    hangar_heading=-.60213859,refinery_heading=4.48446075;
using Site = std::array<double, 2>;
constexpr Site source_site(double north, double west) { return {(-west - 800.) * .22, (north - 800.) * .22}; }

enum NodeId { Workshop, Docks, Hangar, Quarry, Refinery, WestGrave, EastGrave, NodeCount };
inline constexpr unsigned field_nodes = 5;

struct NodePlan {
    const char *name;
    const char *role;
    Site flag, grave;
    bool resurrection;
};

inline const auto node_plan = authored_landscape_table("saltwake/authored/battlefield-hpp/node_plan", [] { return std::array{
    NodePlan{"Workshop", "Workshop", source_site(776.229, -804.283), source_site(775.74, -652.77), true},
    NodePlan{"Docks", "Docks", source_site(726.385, -360.205), source_site(629.57, -279.83), true},
    NodePlan{"Hangar", "Hangar", source_site(807.78, -1000.07), source_site(780.729, -1103.08), true},
    NodePlan{"Quarry", "Quarry", source_site(251.016, -1159.32), {}, false},
    NodePlan{"Refinery", "Refinery", source_site(1269.5, -400.809), {}, false},
    NodePlan{"Alliance Keep", "Keep graveyard", {}, {}, true},
    NodePlan{"Horde Keep", "Keep graveyard", {}, {}, true},
}; });
inline const auto keep_sites = authored_landscape_table("saltwake/authored/battlefield-hpp/keep_sites", [] { return std::array{source_site(320, -831.929), source_site(1255.5, -763.4)}; });
inline const auto keep_graves = authored_landscape_table("saltwake/authored/battlefield-hpp/keep_graves", [] { return std::array{source_site(278.42,-883.20),source_site(1300.91,-834.04)}; });
inline const auto keep_banners = authored_landscape_table("saltwake/authored/battlefield-hpp/keep_banners", [] { return std::array{source_site(299.153,-784.589),source_site(1284.76,-705.668)}; });
inline const auto fallback_sites = authored_landscape_table("saltwake/authored/battlefield-hpp/fallback_sites", [] { return std::array{source_site(438.86,-310.04),source_site(1148.65,-1250.98)}; });
inline constexpr std::array gate_names{"Front", "West", "East"};

struct GateSite {
    h3::Vec point, approach;
    double yaw;
    std::size_t frame;
    std::array<std::size_t, 3> art;
};

struct Keep {
    h3::Vec anchor, commander, grave, fallback, sally_in, sally_out, muster;
    h3::Vec headquarters,lower_left,lower_right,hall_entry,stair_bottom,stair_top;
    double hq_yaw=0;
    h3::Vec ramp_foot, ramp_head, parapet;
    double yaw;
    std::size_t preparation, barrier;
    std::array<GateSite, gate_count> gates;
    std::array<h3::Vec, 2> cannon;
};

struct NodeSite {
    h3::Vec flag, grave;
    std::size_t mast;
};

struct SupplySite {
    h3::Vec point;
    std::size_t prop;
    int keep = -1;
};

struct ShipPose {
    h3::Vec point;
    double yaw;
    bool docked;
};
struct FurnishingAudit {std::string id;h3::Vec source,native;double floor_adjustment;bool placed;std::string reason;};

inline constexpr unsigned ship_cannons = 2, ground_vehicles = 10;

class Battlefield {
  public:
    explicit Battlefield(Catalog &catalog, std::uint32_t seed = 728061);

    h3::Vec surface(Site site) const;
    // Retained compressed survey coordinates and local recipe coordinates.
    h3::Vec authored_point(double east, double north, double height = 0.) const;
    h3::Vec authored_local(h3::Vec anchor, double yaw, double x, double y, double z) const;
    // Physical metres, for actors, vehicle seats and ordinary input.
    h3::Vec local(h3::Vec anchor, double yaw, double x, double y, double z) const;
    h3::Vec start_slot(unsigned team, unsigned slot) const;
    ShipPose ship_pose(unsigned team, double elapsed) const;

    Terrain terrain;
    std::vector<PropPlacement> props;
    std::array<Keep, teams> keeps{};
    std::array<NodeSite, NodeCount> nodes{};
    std::array<SupplySite, 7> supplies{};
    std::array<h3::Vec, ground_vehicles> vehicle_pads{};
    std::array<std::size_t, teams> ships{};
    std::array<std::vector<std::size_t>,teams> ship_details{};
    std::vector<FurnishingAudit> furnishing_audit;
    h3::Vec boarding_post, bridge_west, bridge_east, slip_floor, slip_gallery, mast_deck;
    std::array<h3::Vec, 5> landmarks{};
    std::array<h3::Vec, 8> perimeter{};

  private:
    std::size_t place(std::string_view asset, std::string_view name, h3::Vec p, double yaw = 0.,
                      double scale = 1., int team = -1, bool enabled = true, bool kinematic = false);
    void build_keeps(Catalog &catalog);
    void build_landmarks(Catalog &catalog);
    void dress_perimeter(Catalog &catalog);
    void dress_furnishings(Catalog &catalog);
};

MapRecipe terrain_recipe();
double heading(const h3::Space &space, h3::Vec a, h3::Vec b);
bool offshore(double east, double north);

} // namespace curved::saltwake
