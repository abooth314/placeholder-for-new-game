#include "sim/world.hpp"
#include "sim/geometry_query_memo.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
namespace curved {
namespace {
bool admitted_rise(double rise, double horizontal) {
    return rise <= .27 + horizontal * .96 && rise >= -.4 - horizontal * .96;
}
// A crowded actor can retry the same several directions for many ticks. Only
// the immutable terrain calculation is memoized; current structure admission
// precedes this lookup and the caller still sweeps static and live body contact.
// Values contain no borrowed pointers. World epochs and geometry revisions keep
// replacement worlds/geometry isolated, including reused allocation addresses.
using TerrainMoveMemo = GeometryQueryMemo<SurfaceMove, 10, 512>;
struct WalkingAdmission {
    std::optional<h3::Vec> point;
    bool static_verified = false;
};
} // namespace
std::vector<h3::Vec> World::support_points(h3::Vec desired, bool include_terrain,
                                           const SupportRiseRange *admission,
                                           const std::vector<const WorldObject *> *candidates) const {
    ScopedNativeTiming timer(stats_.cpu.support_queries);
    std::vector<h3::Vec> points;
    if (include_terrain) {
        bool walkable;
        const auto ground = terrain_.surface(desired, walkable);
        if (walkable)
            points.push_back(ground);
    }
    const bool shared = candidates != nullptr;
    const auto window = shared ? structures_.query_window(desired, .3) : StructureIndex::QueryWindow{};
    std::vector<const WorldObject *> owned;
    if (!candidates) {
        owned = structures_.query(desired, .3);
        candidates = &owned;
    }
    for (const auto *object : *candidates)
        if (object->enabled && !object->walk_surfaces.empty() &&
            (!shared || structures_.may_overlap(*object, window))) {
            auto floors = structure_supports(*object, terrain_.space(), desired, 0, admission);
            points.insert(points.end(), floors.begin(), floors.end());
        }
    return points;
}
std::optional<h3::Vec> World::walking_surface(h3::Vec desired, h3::Vec previous, double radius,
                                              bool *static_verified,
                                              const std::vector<const WorldObject *> *candidates,
                                              bool allow_steep_descent) const {
    if (static_verified)
        *static_verified = false;
    const auto compute = [&]() -> WalkingAdmission {
        ScopedNativeTiming timer(stats_.cpu.support_admission);
        const auto &h = terrain_.space();
        const auto up = h.up(previous);
        std::optional<h3::Vec> best;
        bool best_static_verified = false;
        double highest = -1e9;
        const double horizontal = h.dist(h.ground(previous), h.ground(desired));
        const SupportRiseRange admission{previous, -.4 - horizontal * .96, .27 + horizontal * .96};
        const auto floors = support_points(desired, false, &admission, candidates);
        for (const auto point : floors) {
            const double rise = h.dot(h.log(previous, point), up);
            if (admitted_rise(rise, horizontal) && rise > highest &&
                static_clear(point, radius, -1, {}, candidates)) {
                highest = rise;
                best = point;
                best_static_verified = true;
            }
        }
        // A native slab above the terrain does not need its five recipe/slope
        // evaluations. Compare the exact admission rise of the hypothetical terrain
        // point, so this is valid even for a distant caller or a curved normal ray.
        bool walkable = false;
        const auto ground = best ? terrain_.surface(desired) : terrain_.surface(desired, walkable);
        const double terrain_rise = h.dot(h.log(previous, ground), up);
        if (best && highest > terrain_rise) {
            return {best, best_static_verified};
        }
        if (admitted_rise(terrain_rise, horizontal) && terrain_rise >= highest &&
            ((best ? terrain_.legal(desired) : walkable) ||
             (allow_steep_descent && terrain_.downhill_support(previous, ground))) &&
            static_clear(ground, radius, -1, {}, candidates)) {
            best = ground;
            best_static_verified = true;
        }
        return {best, best_static_verified};
    };
    // Explicit candidate lists can be intentionally restricted by a caller.
    // Only the complete native query participates in exact result reuse.
    static const bool terrain_cache_disabled = std::getenv("CURVED_DISABLE_TERRAIN_MOVE_CACHE") != nullptr;
    WalkingAdmission result;
    if (candidates || terrain_cache_disabled)
        result = compute();
    else {
        using Memo = GeometryQueryMemo<WalkingAdmission, 10, 2048>;
        thread_local Memo memo("CURVED_DISABLE_SURFACE_MOVE_CACHE");
        const Memo::Key key{
            std::bit_cast<std::uint64_t>(desired.t), std::bit_cast<std::uint64_t>(desired.x),
            std::bit_cast<std::uint64_t>(desired.y), std::bit_cast<std::uint64_t>(desired.z),
            std::bit_cast<std::uint64_t>(previous.t), std::bit_cast<std::uint64_t>(previous.x),
            std::bit_cast<std::uint64_t>(previous.y), std::bit_cast<std::uint64_t>(previous.z),
            std::bit_cast<std::uint64_t>(radius), static_cast<std::uint64_t>(allow_steep_descent)};
        result = memo.get(epoch(), geometry_revision_, key, compute);
    }
    if (static_verified) *static_verified = result.static_verified;
    return result.point;
}
bool World::supported(h3::Vec position, double radius) const {
    ScopedNativeTiming timer(stats_.cpu.support_validation);
    (void)radius;
    const auto &h = terrain_.space();
    for (const auto p : support_points(position, false))
        if (h.dist(p, position) < 1e-5)
            return true;
    bool walkable;
    const auto ground = terrain_.surface(position, walkable);
    return walkable && h.dist(ground, position) < 1e-5;
}
SurfaceMove World::advance_surface(h3::Vec from, h3::Vec goal, double metres, double radius,
                                   bool allow_steep_descent) const {
    // Cache the static support calculation, including authored floors. Live
    // bodies are swept by World::move after this result, on every attempt.
    // Exact native bits and both admission parameters are part of the key.
    using SurfaceMemo = GeometryQueryMemo<SurfaceMove, 11, 2048>;
    thread_local SurfaceMemo memo("CURVED_DISABLE_SURFACE_MOVE_CACHE");
    const SurfaceMemo::Key key{
        std::bit_cast<std::uint64_t>(from.t), std::bit_cast<std::uint64_t>(from.x),
        std::bit_cast<std::uint64_t>(from.y), std::bit_cast<std::uint64_t>(from.z),
        std::bit_cast<std::uint64_t>(goal.t), std::bit_cast<std::uint64_t>(goal.x),
        std::bit_cast<std::uint64_t>(goal.y), std::bit_cast<std::uint64_t>(goal.z),
        std::bit_cast<std::uint64_t>(metres), std::bit_cast<std::uint64_t>(radius),
        static_cast<std::uint64_t>(allow_steep_descent)};
    const auto compute = [&]() -> SurfaceMove {
        const auto &h = terrain_.space();
        bool floor = false;
        for (const auto *object : structures_.query(from, metres + .2))
            floor |= !object->walk_surfaces.empty();
        if (!floor && h.dist(terrain_.surface(from), from) < .04) {
            ScopedNativeTiming timer(stats_.cpu.terrain_movement);
            thread_local TerrainMoveMemo memo("CURVED_DISABLE_TERRAIN_MOVE_CACHE");
            const TerrainMoveMemo::Key key{
                std::bit_cast<std::uint64_t>(from.t), std::bit_cast<std::uint64_t>(from.x),
                std::bit_cast<std::uint64_t>(from.y), std::bit_cast<std::uint64_t>(from.z),
                std::bit_cast<std::uint64_t>(goal.t), std::bit_cast<std::uint64_t>(goal.x),
                std::bit_cast<std::uint64_t>(goal.y), std::bit_cast<std::uint64_t>(goal.z),
                std::bit_cast<std::uint64_t>(metres), static_cast<std::uint64_t>(allow_steep_descent)};
            return memo.get(epoch(), geometry_revision_, key, [&] {
                auto result = terrain_.advance(from, goal, metres, allow_steep_descent);
                result.terrain_path_verified = result.support_verified && result.travelled > 0;
                // Terrain's graph policy samples at .35 m; the body sweep has always
                // used these denser .10 m fractions. Publish its proof only after the
                // exact lifted subpath also passes the same height/legality lattice.
                // Failure keeps the original sweep, including its last legal prefix.
                const auto beginning = h.ground(from), end = h.ground(result.point);
                const int samples = std::max(1, static_cast<int>(std::ceil(result.travelled / .10)));
                auto previous = from;
                for (int i = 1; result.terrain_path_verified && i <= samples; ++i) {
                    const auto desired = h.interpolate(beginning, end, static_cast<double>(i) / samples);
                    bool walkable;
                    const auto point = terrain_.surface(desired, walkable);
                    if (!walkable && !(allow_steep_descent && terrain_.downhill_support(previous, point))) {
                        result.terrain_path_verified = false;
                        break;
                    }
                    const double rise = h.dot(h.log(previous, point), h.up(previous));
                    const double horizontal = h.dist(h.ground(previous), h.ground(desired));
                    if (!admitted_rise(rise, horizontal)) {
                        result.terrain_path_verified = false;
                        break;
                    }
                    previous = point;
                }
                return result;
            });
        }
        ScopedNativeTiming timer(stats_.cpu.structure_movement);
        const auto candidates = structures_.query(from, metres + radius + std::max(1.9, radius * 2));
        double travelled = 0;
        bool support_verified = false;
        std::optional<h3::Vec> transition_target;
        for (int step = 0; step < 32 && metres - travelled > 1e-5; ++step) {
            const auto base = h.ground(from), end = h.ground(goal);
            const double remaining = h.dist(base, end);
            if (remaining < 1e-6)
                break;
            const double horizontal = std::min({.08, remaining, metres - travelled});
            const auto direction = h.log(base, end) * (horizontal / remaining);
            auto next = walking_surface(h.exp(base, direction), from, radius, nullptr, &candidates, allow_steep_descent);
            if (!next)
                break;
            bool next_support_verified = true;
            double distance = h.dist(from, *next);
            if (distance > metres - travelled + 1e-7) {
                const auto raised = *next;
                const double remaining_budget = metres - travelled;
                const double fraction = std::clamp(remaining_budget / distance * .99999, 0., 1.);
                const auto proportional =
                    walking_surface(h.exp(base, direction * fraction), from, radius, nullptr, &candidates, allow_steep_descent);
                const double proportional_distance = proportional ? h.dist(from, *proportional) : 0;
                if (proportional && proportional_distance > 1e-7 && proportional_distance <= remaining_budget) {
                    next = proportional;
                    distance = proportional_distance;
                } else {
                    double low = 0, high = 1;
                    auto candidate = from;
                    double candidate_distance = 0;
                    for (int iteration = 0; iteration < 10; ++iteration) {
                        const double middle = (low + high) * .5;
                        const auto test =
                            walking_surface(h.exp(base, direction * middle), from, radius, nullptr, &candidates, allow_steep_descent);
                        const double test_distance = test ? h.dist(from, *test) : 0;
                        if (test && test_distance <= metres - travelled) {
                            low = middle;
                            candidate = *test;
                            candidate_distance = test_distance;
                        } else
                            high = middle;
                    }
                    next = candidate;
                    distance = candidate_distance;
                    // A small admitted up/down step can exceed one tick's budget.
                    // Follow its physical segment over successive ticks rather than
                    // teleporting or remaining trapped at a low-speed floor edge.
                    if (distance < 1e-6 && std::abs(h.height(raised) - h.height(from)) > 1e-8 &&
                        h.dist(from, raised) < .4 && supported(raised, radius)) {
                        const double fraction = (metres - travelled) / h.dist(from, raised);
                        next = h.exp(from, h.log(from, raised) * fraction);
                        distance = metres - travelled;
                        next_support_verified = false;
                        transition_target = raised;
                    }
                }
            }
            if (distance < 1e-7)
                break;
            travelled += distance;
            from = *next;
            support_verified = next_support_verified;
        }
        return {from, travelled, support_verified, false, transition_target};
    };
    // The original diagnostic switch still forces fresh terrain calculations.
    static const bool terrain_cache_disabled = std::getenv("CURVED_DISABLE_TERRAIN_MOVE_CACHE") != nullptr;
    return terrain_cache_disabled ? compute() : memo.get(epoch(), geometry_revision_, key, compute);
}
std::optional<h3::Vec> World::ledge_step(h3::Vec from, h3::Vec goal, double metres) const {
    const auto &h = terrain_.space();
    const double height = h.height(from);
    const bool on_terrain = !terrain_.ground_hole(from) && std::abs(height - terrain_.height(from)) <= .04;
    const auto base = h.ground(from);
    const auto direction = h.log(base, h.ground(goal));
    const double distance = h.norm(direction);
    if (distance < 1e-6)
        return {};
    // A normal lift changes the horizontal metric. Stay inside the same
    // physical movement budget before handing an unsupported step to gravity.
    const double fraction = std::min(1., metres / (distance * h.cosine(height / h.radius())));
    const auto end = h.lift(h.exp(base, direction * fraction), height);
    if (on_terrain && (!terrain_.ground_contact(from) || (!terrain_.ground_contact(end) && !terrain_.land_void(end) && !water_column(end).present) ||
                       terrain_.downhill_support(from, end)))
        return {};
    // A descending ramp remains continuous even when its end lies below the
    // feet. Hand off to gravity only after leaving that walkable grade.
    const double grade = .96 * distance * fraction;
    if (!terrain_.ground_hole(end) && terrain_.height(end) >= height - .04 - grade)
        return {};
    const SupportRiseRange continuous{from, -.04 - grade, .27 + grade};
    for (const auto point : support_points(end, false, &continuous)) {
        const double rise = h.dot(h.log(from, point), h.up(from));
        if (rise >= continuous.minimum_rise && rise <= continuous.maximum_rise)
            return {};
    }
    return end;
}
void World::invalidate_navigation() {
    ++geometry_revision_;
    terrain_route_advice_.clear();
    next_terrain_route_advice_ = 0;
    // Keeps toggle existing geometry. Retain the sampled topology and drop
    // its support/edge verdicts instead of rebuilding every radius in combat.
    std::erase_if(navigation_, [](const auto &entry) { return entry.second.built_during_ruin; });
    const auto &ground = terrain_.nodes();
    for (auto &[radius, graph] : navigation_) {
        for (std::size_t i = 0; i < ground.size(); ++i)
            if (graph.nodes[i] >= 0)
                graph.points[i] = ground[i].point;
        std::fill(graph.nodes.begin(), graph.nodes.end(), -1);
        for (auto &links : graph.links)
            for (auto &edge : links) {
                edge.validity = -1;
                edge.length_verified = false;
                edge.length = edge.base_length;
            }
        graph.closed_reachable_sets.clear();
        graph.corridors = {};
        graph.next_closed_set = 0;
        graph.advice_connectors.clear();
        graph.next_advice_connector = 0;
    }
    route_queue_.clear();
    search_queue_.clear();
    active_route_.reset();
    for (auto handle : entities_.live())
        if (auto *actor = entities_.get(handle)) {
            actor->support_known = false;
            actor->queued_goal.reset();
            actor->route_queued = false;
            actor->awaiting_route = false;
            if (actor->step_target) {
                const double radius = catalog_.units.at(actor->base).radius;
                if (!supported(*actor->step_target, radius) || !static_clear(*actor->step_target, radius))
                    actor->step_target.reset();
            }
            actor->route.clear();
            actor->moving = actor->manual_intent = false;
            actor->think_at = 0;
            actor->path_at = 0;
        }
}
std::optional<h3::Vec> World::route_waypoint(Handle handle) const {
    const auto *actor = inspect(handle);
    if (!actor || actor->waypoint >= actor->route.size() || actor->awaiting_route)
        return {};
    return nav_point(*actor, actor->route[actor->waypoint]);
}

h3::Vec World::nav_point(const Actor &actor, int index) const {
    const auto radius = catalog_.units.at(actor.base).radius;
    if (const auto it = navigation_.find(radius);
        it != navigation_.end() && index >= 0 && static_cast<std::size_t>(index) < it->second.points.size())
        return it->second.points[index];
    return terrain_.nodes().at(index).point;
}
} // namespace curved
