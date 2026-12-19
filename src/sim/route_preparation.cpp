#include "sim/world.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace curved {
void World::prepare_route_fields(std::span<const h3::Vec> destinations, std::span<const double> radii,
                                 route_field::Compute *compute, bool verify) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    if (destinations.empty() || destinations.size() > route_field::max_goals || radii.empty() || radii.size() > 16)
        throw std::invalid_argument("Invalid route field preparation size");
    if (active_route_ || !search_queue_.empty() || !terrain_route_advice_.empty())
        throw std::logic_error("Route fields must be prepared before scheduling routes");
    for (auto radius : radii)
        if (!std::isfinite(radius) || radius <= 0) throw std::invalid_argument("Invalid route body size");
    const auto &space = terrain_.space();
    std::vector<unsigned> anchors;
    for (const auto position : destinations) {
        if (!space.valid(position)) throw std::invalid_argument("Invalid route field destination");
        const int id = terrain_.nearest(position);
        if (id < 0) throw std::invalid_argument("Missing route field anchor");
        anchors.push_back(static_cast<unsigned>(id));
    }
    for (const auto radius : radii) {
        auto &native = navigation_graph(radius);
        if (native.points.empty() || native.points.size() > route_field::max_nodes) continue;
        route_field::Graph graph;
        graph.goals = anchors;
        // Use exactly this radius's native directed topology, including its
        // structure samples. Temporary support/edge verdicts are intentionally
        // absent. Destroying the topology also destroys its guide.
        graph.offsets.resize(native.points.size() + 1);
        for (const auto &links : native.links)
            for (const auto &edge : links) ++graph.offsets[edge.node+1];
        std::partial_sum(graph.offsets.begin(), graph.offsets.end(), graph.offsets.begin());
        if (graph.offsets.back() > route_field::max_edges) continue;
        auto write = graph.offsets;
        graph.incoming.resize(graph.offsets.back());
        for (unsigned source = 0; source < native.links.size(); ++source) {
            for (const auto &e : native.links[source]) {
                const double scaled = std::round(e.base_length * route_field::units);
                if (!std::isfinite(scaled) || scaled < 0. || scaled >= route_field::infinity)
                    throw std::logic_error("Invalid native route edge");
                graph.incoming[write[e.node]++] = {source, static_cast<unsigned>(std::max(1., scaled))};
            }
        }
        route_field::Guide next;
        next.goals.assign(destinations.begin(), destinations.end());
        next.distances = route_field::solve(graph, compute, verify, route_fields_);
        native.guide = std::move(next);
    }
    route_fields_.setup_seconds += std::chrono::duration<double>(Clock::now() - start).count();
}
} // namespace curved
