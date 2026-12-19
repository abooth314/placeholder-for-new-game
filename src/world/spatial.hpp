#pragma once
#include "sim/entities.hpp"
#include <map>
#include <tuple>

namespace curved {
// Native local tangent capsule approximation. Heights run upward from feet;
// the second axis is expressed parallel to the first body's normal frame.
// Exact tangency is clear; negative/nonfinite dimensions or invalid points reject.
bool bodies_overlap(const h3::Space &space, h3::Vec feet_a, double radius_a, double height_a, h3::Vec feet_b,
                    double radius_b, double height_b);
class SpatialIndex {
  public:
    void rebuild(const Entities &entities, const h3::Space &space);
    void insert(const Actor &actor, const h3::Space &space);
    std::vector<Handle> query(h3::Vec p, double range, const h3::Space &space) const;

  private:
    static constexpr double cell = .08;
    std::map<std::tuple<int, int, bool>, std::vector<Handle>> buckets_;
};
} // namespace curved
