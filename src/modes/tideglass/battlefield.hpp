#pragma once
#include "world/landscape_data.hpp"
#include "modes/tideglass/landform.hpp"
#include "modes/starting_area.hpp"
#include "world/objects.hpp"

namespace curved::tideglass {

enum class SupplyKind { Swiftness, Renewal, Fury };
inline constexpr unsigned landscape_enum_limit(std::type_identity<SupplyKind>) { return 2; }
inline constexpr std::array supply_names{"Swiftness", "Renewal", "Fury"};
inline const auto supply_kinds = authored_landscape_table("tideglass/authored/battlefield-hpp/supply_kinds", [] { return std::array{SupplyKind::Swiftness, SupplyKind::Renewal, SupplyKind::Fury}; });
inline constexpr double supply_reach = 1.4;
inline constexpr double post_reach = 4.2;

struct Post {
    h3::Vec point, yard, supply;
    std::size_t prism, contention, pickup;
};

struct Base {
    StartingArea start;
    h3::Vec room, yard, exit;
    std::array<std::size_t, 2> open{};
};
struct PlacementDecision { std::string reference, reason; };
struct DressingSupport {
    std::size_t prop;
    std::string reference, carrier;
    double adjustment = 0;
};

class Battlefield {
  public:
    Battlefield(std::shared_ptr<const LandscapeContent> content = {});
    explicit Battlefield(const Catalog &catalog);
    h3::Vec ground(Site site) const;
    h3::Vec fixed(Site site, double height) const;
    h3::Vec bridge_point(std::size_t bridge, double transverse, double along) const;
    h3::Vec vault_point(double east, double rise, double north) const;
    h3::Vec loft_point(double east, double rise, double north) const;
    double heading(h3::Vec point, h3::Vec toward) const;

    Terrain terrain;
    std::vector<PropPlacement> props;
    std::array<Post, site_count> posts{};
    std::array<Base, team_count> bases{};
    std::vector<PlacementDecision> placement_decisions;
    std::vector<DressingSupport> dressing_supports;

  private:
    std::size_t add(std::string_view visual, std::string_view name, h3::Vec point, double yaw = 0,
                    double scale = 1, int faction = -1, bool enabled = true, GroundEffectTag effect = {});
    void place_base(std::size_t team);
    void place_districts();
    void place_rim();
    void place_reference();
    void place_furnishings();
    void place_mine();
    void settle_dressing(const Catalog &catalog);
};

} // namespace curved::tideglass
