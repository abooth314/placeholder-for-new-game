#pragma once
#include "sim/route_field.hpp"
#include <algorithm>
#include <array>

namespace curved::route_field {
// Reuse directed distance columns for a destination away from the anchors.
// If a path from u reaches any admitted finish v, its graph cost is at
// least d(u, k) - max_v d(v, k) for every landmark k reachable from all
// finishes. Do not take an absolute value on a one-way graph. This only
// orders a bounded search on the integer topology. It cannot prove a walk.
class Landmarks {
    struct Column {
        std::span<const Cost> cost;
        Cost beyond;
    };
    std::array<Column,max_goals> columns;
    unsigned count = 0;
  public:
    Landmarks() = default;
    Landmarks(const Guide &guide, std::span<const std::pair<double,int>> finishes) {
        const auto goals = guide.goals.size();
        if (!goals || goals > max_goals || guide.distances.size() % goals || finishes.empty()) return;
        const auto n = guide.distances.size() / goals;
        for (const auto &edge : finishes)
            if (edge.second < 0 || static_cast<unsigned>(edge.second) >= n) return;
        for (std::size_t k=0; k < goals; ++k) {
            const auto column = std::span(guide.distances).subspan(k*n,n);
            Cost beyond = 0;
            for (const auto &edge : finishes)
                beyond = std::max(beyond, column[edge.second]);
            if (beyond < infinity)
                columns[count++] = {column,beyond};
        }
    }
    bool active() const { return count != 0; }
    Cost estimate(unsigned node) const {
        Cost lower = 0;
        for (unsigned i=0; i<count; ++i) {
            const auto &c = columns[i];
            if (node >= c.cost.size()) return 0;
            const auto d = c.cost[node];
            if (d < infinity && d > c.beyond)
                lower = std::max(lower, d - c.beyond);
        }
        return lower;
    }
};
} // namespace curved::route_field
