#pragma once
#include "math/hyperbolic.hpp"
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace curved::route_field {
// Reverse shortest-path fields are a search guide on a fixed optimistic
// topology only. They never grant walkability, support or a physical route.
using Cost = std::uint32_t;
inline constexpr Cost infinity = 0x3fffffff, units = 64;
inline constexpr unsigned max_nodes = 400000, max_goals = 16, max_edges = 8000000;
struct Edge { unsigned node; Cost cost; };
static_assert(sizeof(Edge) == 8);
struct Graph {
    // Arcs point back to predecessors, preserving asymmetric native edges.
    std::vector<unsigned> offsets, goals;
    std::vector<Edge> incoming;
    unsigned size() const { return offsets.empty() ? 0 : static_cast<unsigned>(offsets.size() - 1); }
    bool valid() const;
};
struct Guide {
    std::vector<h3::Vec> goals;
    // Goal-major layout for one sequential column per native search.
    std::vector<Cost> distances;
    std::span<const Cost> lookup(const h3::Space &, h3::Vec destination) const;
};
struct Stats {
    std::string device, fallback;
    std::uint64_t graphs{}, nodes{}, edges{}, goals{}, gpu_graphs{}, verified{}, lookups{}, guided{}, estimates{};
    double setup_seconds{}, solve_seconds{}, reference_seconds{};
    std::uint64_t joins{}, reused_edges{};
    std::uint64_t deferred{}, inspected{};
};

// Last admitted routes, local to one radius, world and geometry revision.
// Each vertex indexes one possible suffix. A collision or an evicted route
// is just a miss. Callers still validate every edge of the resulting path.
class Corridors {
    static constexpr unsigned limit = 32, capacity = 512;
    struct Trail {
        int component{};
        std::vector<int> path;
        std::vector<double> remaining;
    };
    std::vector<Trail> paths_;
    std::vector<std::uint16_t> index_;
    unsigned cursor_{};
  public:
    void remember(std::span<const int> path, int component, const h3::Space &, std::span<const h3::Vec> points);
    std::span<const int> suffix(int node, int component, double max_distance,
        std::span<const std::pair<double,int>> finishes, std::span<const unsigned char> expanded) const;
};
class Compute {
  public:
    virtual ~Compute() = default;
    virtual std::string_view name() const = 0;
    virtual std::vector<Cost> solve(const Graph &) = 0;
};
std::vector<Cost> solve_cpu(const Graph &);
std::vector<Cost> solve(const Graph &, Compute *, bool verify, Stats &);
} // namespace curved::route_field
