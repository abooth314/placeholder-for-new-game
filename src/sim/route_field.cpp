#include "sim/route_field.hpp"
#include <algorithm>
#include <chrono>
#include <functional>
#include <queue>
#include <stdexcept>
#include <utility>

namespace curved::route_field {
void Corridors::remember(std::span<const int> path, int component, const h3::Space &space,
                         std::span<const h3::Vec> points) {
    if (path.size() < 4 || path.size() > capacity || points.size() > max_nodes) return;
    if (std::any_of(path.begin(), path.end(), [&](int id) { return static_cast<unsigned>(id) >= points.size(); }))
        throw std::logic_error("Invalid route corridor vertex");
    if (index_.empty()) index_.resize(points.size(), limit * capacity);
    if (points.size() != index_.size()) throw std::logic_error("Route topology changed without invalidation");
    if (paths_.size() <= cursor_) paths_.emplace_back();
    auto &t = paths_[cursor_];
    t.component = component;
    t.path.assign(path.begin(), path.end());
    t.remaining.resize(path.size());
    double length = 0;
    for (std::size_t i = path.size(); i-- > 0;) {
        if (i + 1 < path.size()) length += space.dist(points[path[i]], points[path[i+1]]);
        t.remaining[i] = length;
        index_[path[i]] = static_cast<std::uint16_t>(cursor_ * capacity + i);
    }
    cursor_ = (cursor_ + 1) % limit;
}

std::span<const int> Corridors::suffix(int node, int component, double max_distance,
        std::span<const std::pair<double,int>> finishes, std::span<const unsigned char> expanded) const {
    if (static_cast<unsigned>(node) >= index_.size() || expanded.size() != index_.size()) return {};
    const unsigned slot = index_[node] / capacity, offset = index_[node] % capacity;
    if (slot >= paths_.size()) return {};
    const auto &t = paths_[slot];
    if (t.component != component || offset + 2 >= t.path.size() || t.path[offset] != node ||
        t.remaining[offset] > max_distance ||
        std::none_of(finishes.begin(), finishes.end(), [&](auto edge) { return edge.second == t.path.back(); }))
        return {};
    const auto result = std::span(t.path).subspan(offset + 1);
    if (std::any_of(result.begin(), result.end(), [&](int id) { return expanded[id]; })) return {};
    return result;
}

namespace {
// A complete certificate is cheaper than running a second shortest-path
// solver. Every edge must satisfy the distance bound. Every finite non-goal
// must also have a tight edge leading downhill. Strictly positive lengths
// force each such chain to end at the goal, proving reachability and cost.
bool certified(const Graph &graph, std::span<const Cost> values) {
    const auto n = graph.size();
    if (values.size() != graph.goals.size() * n) return false;
    std::vector<unsigned char> witness(n);
    for (std::size_t g = 0; g < graph.goals.size(); ++g) {
        const auto d = values.subspan(g * n, n);
        if (d[graph.goals[g]] != 0) return false;
        std::fill(witness.begin(), witness.end(), 0);
        witness[graph.goals[g]] = 1;
        for (unsigned v = 0; v < n; ++v) {
            if (d[v] > infinity) return false;
            if (d[v] == infinity) continue;
            for (auto i = graph.offsets[v]; i < graph.offsets[v + 1]; ++i) {
                const auto [u, length] = graph.incoming[i];
                const Cost bound = d[v] + length;
                if (d[u] > bound) return false;
                if (d[u] == bound) witness[u] = 1;
            }
        }
        for (unsigned i = 0; i < n; ++i)
            if (d[i] != infinity && !witness[i]) return false;
    }
    return true;
}
} // namespace

bool Graph::valid() const {
    const unsigned n = size();
    if (!n || n > max_nodes || goals.empty() || goals.size() > max_goals ||
        incoming.size() > max_edges || offsets.front() || offsets.back() != incoming.size() ||
        !std::is_sorted(offsets.begin(), offsets.end())) return false;
    for (auto goal : goals) if (goal >= n) return false;
    for (auto edge : incoming)
        if (edge.node >= n || !edge.cost || edge.cost >= infinity) return false;
    return true;
}

std::span<const Cost> Guide::lookup(const h3::Space &space, h3::Vec destination) const {
    if (goals.empty()) return {};
    const auto count = distances.size() / goals.size();
    for (std::size_t g = 0; g < goals.size(); ++g)
        if (space.dist(goals[g], destination) < 3.5)
            return std::span(distances).subspan(g * count, count);
    return {};
}

std::vector<Cost> solve_cpu(const Graph &graph) {
    if (!graph.valid()) throw std::invalid_argument("Invalid route field graph");
    const auto n = graph.size();
    std::vector<Cost> result(graph.goals.size() * n, infinity);
    for (std::size_t g = 0; g < graph.goals.size(); ++g) {
        auto *d = result.data() + g * n;
        const unsigned end = graph.goals[g];
        using Item = std::pair<Cost, unsigned>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
        open.emplace(0, end);
        d[end] = 0;
        while (!open.empty()) {
            const auto [cost, id] = open.top();
            open.pop();
            if (cost != d[id]) continue;
            for (auto i = graph.offsets[id]; i < graph.offsets[id + 1]; ++i) {
                const auto [node, length] = graph.incoming[i];
                const auto next = cost + length;
                if (next >= d[node]) continue;
                d[node] = next;
                open.emplace(next, node);
            }
        }
    }
    return result;
}

std::vector<Cost> solve(const Graph &graph, Compute *device, bool verify, Stats &stats) {
    using Clock = std::chrono::steady_clock;
    if (!graph.valid()) throw std::invalid_argument("Invalid route field inputs");
    ++stats.graphs;
    stats.nodes += graph.size();
    stats.edges += graph.incoming.size();
    stats.goals += graph.goals.size();
    auto started = Clock::now();
    if (device) {
        stats.device = device->name();
        try {
            auto result = device->solve(graph);
            if (!certified(graph, result))
                throw std::runtime_error("Incorrect or incomplete route distances");
            const auto finished = Clock::now();
            if (verify) {
                const auto reference = solve_cpu(graph);
                stats.reference_seconds += std::chrono::duration<double>(Clock::now() - finished).count();
                if (reference != result) throw std::runtime_error("Route field differs from integer Dijkstra");
                stats.verified += result.size();
            }
            stats.solve_seconds += std::chrono::duration<double>(finished - started).count();
            ++stats.gpu_graphs;
            return result;
        } catch (const std::exception &e) {
            stats.fallback = e.what();
            if (verify) throw;
        }
    }
    auto result = solve_cpu(graph);
    stats.solve_seconds += std::chrono::duration<double>(Clock::now() - started).count();
    return result;
}
} // namespace curved::route_field
