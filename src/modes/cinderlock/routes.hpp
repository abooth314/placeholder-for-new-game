#pragma once
#include "modes/cinderlock/landform.hpp"

namespace curved::cinderlock {
namespace survey {
struct Point;
}

inline constexpr std::size_t cart_count = 3, switch_count = 2, depot_count = 4;
inline constexpr std::array line_names{"Northern cart", "Eastern cart", "Southern cart"};
inline constexpr std::array<std::array<unsigned, 2>, switch_count> branch_depots{{{0, 1}, {2, 1}}};
inline constexpr unsigned kiln_depot = 3;

struct RailPose {
    h3::Vec point;
    double yaw;
};

class RailCurve {
  public:
    RailCurve() = default;
    RailCurve(const Terrain &terrain, std::span<const survey::Point> stations,
              std::optional<survey::Point> lead_in = {}, std::optional<survey::Point> lead_out = {},
              bool overhead = false);
    double length() const {
        return lengths_.back();
    }
    RailPose sample(const h3::Space &space, double metres) const;
    std::span<const h3::Vec> points() const {
        return points_;
    }

  private:
    h3::Vec point_at(const h3::Space &space, double metres) const;
    std::vector<h3::Vec> points_;
    std::vector<double> lengths_;
};

struct RailNetwork {
    explicit RailNetwork(const Terrain &terrain);
    std::array<RailCurve, cart_count> stem;
    std::array<std::array<RailCurve, 2>, switch_count> branches;
    std::array<RailCurve, 3> overhead;
};

} // namespace curved::cinderlock
