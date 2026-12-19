#include "sim/world.hpp"
#include "sim/route_ground.hpp"
#include "sim/route_landmarks.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace curved {
namespace {
constexpr double nav_cell = .06;
constexpr unsigned advice_connector_cache_size = 64;
}
void World::record_path_failure(const Actor &actor, h3::Vec requested, h3::Vec admitted,
                                const std::string &reason, NavigationSearchDetail detail) {
    if (!path_failure_observer_ && path_failure_details_.size() >= 16) return;
    PathFailureDetail failure{stats_.ticks, actor.handle.ref, actor.position, requested, admitted,
                              catalog_.units.at(actor.base).radius, actor.navigation_component, reason,
                              std::move(detail)};
    if (path_failure_observer_) path_failure_observer_(actor, failure);
    if (path_failure_details_.size() < 16) path_failure_details_.push_back(std::move(failure));
}
World::NavMask &World::navigation_graph(double radius) {
    auto &graph = navigation_[radius];
    if (!graph.points.empty())
        return graph;
    const auto &h = terrain_.space();
    const auto &ground = terrain_.nodes();
    graph.built_during_ruin = std::any_of(fortresses_.begin(), fortresses_.end(),
                                          [](const auto &keep) { return keep.body.handle && keep.ruined; });
    ScopedNativeTiming timer(stats_.cpu.graph_build);
    graph.points.reserve(ground.size() + 1024);
    graph.links.reserve(ground.size() + 1024);
    for (const auto &node : ground) {
        graph.points.push_back(node.point);
        auto &links = graph.links.emplace_back();
        links.reserve(node.edges.size());
        for (const auto edge : node.edges)
            links.push_back({edge.node, edge.length});
    }
    for (const auto *object : scene_objects_)
        if (object->enabled && !object->kinematic)
            for (const auto &surface : object->walk_surfaces) {
                const auto &f = object_frame(*object, h);
                const double x = std::max(0.0, surface.half[0] - radius - .06),
                             z = std::max(0.0, surface.half[2] - radius - .06);
                std::vector<std::array<double, 2>> offsets =
                    {{0, 0}, {-x, -z}, {x, -z}, {-x, z}, {x, z}, {0, -z}, {0, z}, {-x, 0}, {x, 0}};
                // A full-size surveyed ramp can be longer than two 10.5 m
                // graph links. Keep its ends and add physical intermediate
                // stations on the centre/edge lanes so its supported route
                // cannot split merely because the authored object is larger.
                const double span_x=x*std::hypot(1.,surface.rise_x),
                             span_z=z*std::hypot(1.,surface.rise_z);
                if(span_x>10.5 || span_z>10.5) {
                    const unsigned nx=std::min(256U,std::max(1U,unsigned(std::ceil(2*span_x/6.)))),
                                   nz=std::min(256U,std::max(1U,unsigned(std::ceil(2*span_z/6.))));
                    for(unsigned i=1;i<nx;++i)for(double oz:{-z,0.,z})offsets.push_back({-x+2*x*i/nx,oz});
                    for(unsigned i=1;i<nz;++i)for(double ox:{-x,0.,x})offsets.push_back({ox,-z+2*z*i/nz});
                }
                const bool inclined =
                    std::abs(surface.rise_x) >= 1e-8 || std::abs(surface.rise_z) >= 1e-8;
                std::vector<h3::Vec> samples;
                auto add_sample = [&](h3::Vec p) {
                    const bool duplicate =
                        std::any_of(samples.begin(), samples.end(),
                                    [&](h3::Vec other) { return h.dist(p, other) < .03; });
                    if (!duplicate) {
                        samples.push_back(p);
                        graph.points.push_back(p);
                        graph.links.push_back({});
                    }
                };
                for (const auto &offset : offsets) {
                    // A nominal corner can lie inside the wall or column
                    // bordering its slab. Move inward in bounded physical
                    // increments, retaining narrow legal courtyard bends.
                    for (int step = 0; step <= 24; ++step) {
                        const double ox =
                            std::copysign(std::max(0.0, std::abs(offset[0]) - step * .25), offset[0]);
                        const double oz =
                            std::copysign(std::max(0.0, std::abs(offset[1]) - step * .25), offset[1]);
                        const double sx = surface.center[0] + ox, sz = surface.center[2] + oz,
                                     sy = surface.center[1] + surface.rise_x * ox + surface.rise_z * oz;
                        const auto p = h.exp(object->position, f.east * sx + f.up * sy + f.north * sz);
                        if (!static_clear(p, radius)) {
                            if (ox == 0 && oz == 0)
                                break;
                            continue;
                        }
                        add_sample(p);
                        if (!inclined && (offset[0] == 0 || offset[1] == 0)) {
                            // An opening's first clear sample can still be
                            // inside a thick wall. Keep an inner turning
                            // point before the corridor bends sideways.
                            const double retreat = std::max(1., radius * 2);
                            const double ix = std::copysign(std::max(0., std::abs(ox) - retreat), ox),
                                         iz = std::copysign(std::max(0., std::abs(oz) - retreat), oz);
                            const auto inside =
                                h.exp(object->position, f.east * (surface.center[0] + ix) +
                                                            f.up * surface.center[1] +
                                                            f.north * (surface.center[2] + iz));
                            if (static_clear(inside, radius))
                                add_sample(inside);
                        }
                        break;
                    }
                }
                // A radius-inset slope sample starts partway up the flight;
                // a doorway sample can remain inside a narrow opening.
                // Supported points beyond the clear ends supply real turns
                // between the coarse ground graph and those approaches.
                for (int axis : {0, 2}) {
                    const double rise = axis == 0 ? surface.rise_x : surface.rise_z;
                    if (inclined && std::abs(rise) < 1e-8)
                        continue;
                    for (double sign : {-1., 1.}) {
                        auto position = surface.center;
                        position[axis] += sign * surface.half[axis];
                        position[1] += rise * sign * surface.half[axis];
                        const auto edge =
                            h.exp(object->position,
                                  f.east * position[0] + f.up * position[1] + f.north * position[2]);
                        if (!supported(edge, radius) || !static_clear(edge, radius))
                            continue;
                        if (inclined)
                            add_sample(edge);
                        const auto distances =
                            inclined ? std::array<double, 3>{.3, .6, 1.}
                                     : std::array<double, 3>{radius + .06, radius + .35, radius + .75};
                        for (double beyond : distances) {
                            auto outside = position;
                            outside[axis] += sign * beyond;
                            const auto desired =
                                h.exp(object->position,
                                      f.east * outside[0] + f.up * outside[1] + f.north * outside[2]);
                            if (const auto portal = walking_surface(desired, edge, radius)) {
                                add_sample(*portal);
                                break;
                            }
                        }
                    }
                }
            }
    for (const auto *object : scene_objects_) {
        if (!object->enabled || object->kinematic)
            continue;
        const auto &route = catalog_.visuals.at(object->base).route_points;
        for (const auto &[x, y, z] : route) {
            const auto &frame = object_frame(*object, h);
            const auto authored = h.exp(object->position, (frame.east * x + frame.up * y + frame.north * z) * object->scale);
            auto supports = support_points(authored);
            std::stable_sort(supports.begin(), supports.end(), [&](h3::Vec a, h3::Vec b) {
                return h.dist(a, authored) < h.dist(b, authored);
            });
            for (const auto point : supports)
                if (h.dist(point, authored) < .28 && static_clear(point, radius)) {
                    graph.points.push_back(point);
                    graph.links.push_back({});
                    break;
                }
        }
    }
    for (const auto *object : scene_objects_) {
        if (!object->enabled || object->kinematic || !object->walk_surfaces.empty())
            continue;
        const bool thin_barrier =
            std::any_of(object->colliders.begin(), object->colliders.end(), [&](const auto &shape) {
                const double width = 2 * std::min(shape.half[0], shape.half[2]),
                             length = 2 * std::max(shape.half[0], shape.half[2]);
                return !shape.round && length >= 3 && width <= radius * 2 && length >= width * 3;
            });
        if (!thin_barrier)
            continue;
        // Thin floorless barriers can fit between all coarse ground nodes.
        // Native ground samples around their complete physical footprint
        // supply the missing rail/fence end turns, without changing solids.
        double low_x = 1e9, high_x = -1e9, low_z = 1e9, high_z = -1e9;
        for (const auto &shape : object->colliders) {
            low_x = std::min(low_x, shape.center[0] - shape.half[0]);
            high_x = std::max(high_x, shape.center[0] + shape.half[0]);
            low_z = std::min(low_z, shape.center[2] - shape.half[2]);
            high_z = std::max(high_z, shape.center[2] + shape.half[2]);
        }
        const double cx = (low_x + high_x) * .5, cz = (low_z + high_z) * .5;
        const auto &frame = object_frame(*object, h);
        for (const auto offset : {std::array<int, 2>{-1, -1},
                                  {-1, 0},
                                  {-1, 1},
                                  {0, -1},
                                  {0, 0},
                                  {0, 1},
                                  {1, -1},
                                  {1, 0},
                                  {1, 1}})
            for (double margin : {.06, .35, .75}) {
                const double x = cx + offset[0] * ((high_x - low_x) * .5 + radius + margin),
                             z = cz + offset[1] * ((high_z - low_z) * .5 + radius + margin);
                const auto desired = h.exp(object->position, frame.east * x + frame.north * z);
                const auto point = terrain_.surface(desired);
                if (terrain_.legal(point) && static_clear(point, radius)) {
                    graph.points.push_back(point);
                    graph.links.push_back({});
                    break;
                }
            }
    }
    // Only extra structure nodes need connection discovery. Terrain keeps
    // its existing edges. Conservative chart buckets avoid all-node pairs.
    auto &buckets = graph.buckets;
    for (int i = 0; i < static_cast<int>(graph.points.size()); ++i) {
        const auto k = h.chart(graph.points[i]);
        buckets[{static_cast<int>(std::floor(k[0] / nav_cell)), static_cast<int>(std::floor(k[1] / nav_cell))}]
            .push_back(i);
    }
    for (int i = static_cast<int>(ground.size()); i < static_cast<int>(graph.points.size()); ++i) {
        double ground_join=3.5;
        const int nearest=terrain_.nearest(graph.points[i]);
        if(nearest>=0)for(const auto &edge:ground[nearest].edges)
            if(edge.length>10.5)ground_join=std::max(ground_join,std::min(32.,edge.length));
        const auto [min_x, max_x, min_z, max_z] = h.chart_window(graph.points[i], std::max(10.5,ground_join));
        for (int x = static_cast<int>(std::floor(min_x / nav_cell));
             x <= static_cast<int>(std::floor(max_x / nav_cell)); ++x)
            for (int z = static_cast<int>(std::floor(min_z / nav_cell));
                 z <= static_cast<int>(std::floor(max_z / nav_cell)); ++z) {
                auto found = buckets.find({x, z});
                if (found == buckets.end())
                    continue;
                for (int j : found->second) {
                    if (j >= i)
                        continue;
                    const double distance = h.dist(graph.points[i], graph.points[j]);
                    if (distance < .02 || distance > (j < static_cast<int>(ground.size()) ? ground_join : 10.5))
                        continue;
                    graph.links[i].push_back({j, distance});
                    graph.links[j].push_back({i, distance});
                }
            }
    }
    graph.nodes.assign(graph.points.size(), -1);
    return graph;
}
void World::prepare_navigation() {
    // Build topology outside real-time ticks for the most-used body sizes.
    // A pack can define more; unused sizes never allocate a graph.
    std::map<double, int> use;
    for (const auto &[id, unit] : catalog_.units)
        if (unit.spawn && unit.has(Capability::Move))
            ++use[unit.radius];
    std::vector<std::pair<int, double>> radii;
    for (const auto &[radius, count] : use)
        radii.push_back({-count, radius});
    std::sort(radii.begin(), radii.end());
    for (std::size_t i = 0; i < std::min<std::size_t>(4, radii.size()); ++i)
        navigation_graph(radii[i].second);
}
unsigned World::route_sweep_work(double distance) const {
    // Tight globes spend more of each sweep resolving stacked, curved supports.
    const double weight = terrain_.recipe().closed_ground ? std::max(1., 40. / terrain_.space().radius()) : 1.;
    return static_cast<unsigned>(std::lround(weight * (1 + static_cast<unsigned>(distance / 3))));
}

std::optional<std::vector<int>> World::object_path(RouteSearch &s, RouteBudget *budget) {
    const auto &h = terrain_.space();
    const auto &ground = terrain_.nodes();
    const auto [from, to, radius, component] = std::tuple{s.from, s.to, s.radius, s.component};
    auto fail = [&](const char *reason) -> std::optional<std::vector<int>> {
        s.failure = reason;
        return std::vector<int>{};
    };
    if (!s.connectors_prepared) {
        if (!supported(from, radius))
            return fail("unsupported_start");
        if (!supported(to, radius))
            return fail("unsupported_goal");
        if (!static_clear(from, radius))
            return fail("obstructed_start");
        if (!static_clear(to, radius))
            return fail("obstructed_goal");
    }
    auto &graph = navigation_graph(radius);
    const auto &recipe = terrain_.recipe();
    const bool allow_connector_retry = recipe.area_scale > 1 || recipe.layout.has_value();
    // Count physical sweep work rather than elapsed time so identical inputs
    // take the same route even on a slower machine or with timing enabled.
    auto spend_sweep = [&](double distance) {
        if (!budget)
            return true;
        const unsigned cost = route_sweep_work(distance);
        if (budget->sweeps < cost)
            return false;
        budget->sweeps -= cost;
        return true;
    };
    auto clear = [&](int id) {
        if (id < static_cast<int>(ground.size()) &&
            (!ground[id].sample.walkable || terrain_.component(id) != component))
            return false;
        if (graph.nodes[id] < 0) {
            if (id < static_cast<int>(ground.size())) {
                // Terrain sampling predates positioned slabs. Keep its graph
                // topology, but admit the real same-storey support at this
                // ground coordinate before connecting either end of an edge.
                // Normal-ray lifting preserves the existing chart bucket.
                const auto nearby = structures_.query(graph.points[id], .3);
                const bool has_floor = std::any_of(nearby.begin(), nearby.end(), [](const auto *object) {
                    return object->enabled && !object->walk_surfaces.empty();
                });
                if (!has_floor) {
                    // Terrain owns this immutable node's support and legality.
                    // A native slab can change that admission only when its
                    // conservative projected bounds meet this normal ray.
                    graph.nodes[id] = static_clear(graph.points[id], radius);
                    ++stats_.cpu.terrain_nodes_reused;
                } else {
                    std::optional<h3::Vec> support;
                    for (const auto point : support_points(graph.points[id]))
                        if (std::abs(h.height(point) - terrain_.height(point)) < .3 &&
                            static_clear(point, radius) && (!support || h.height(point) > h.height(*support)))
                            support = point;
                    if (support)
                        graph.points[id] = *support;
                    graph.nodes[id] = support.has_value();
                }
            } else
                graph.nodes[id] =
                    supported(graph.points[id], radius) && static_clear(graph.points[id], radius);
        }
        return graph.nodes[id] == 1;
    };

    const bool observe_failure = !s.advisory && path_failure_details_.size() < 16;
    auto describe_connectors = [&]() {
        if (!observe_failure)
            return;
        s.detail.graph_nodes = graph.points.size();
        for (const auto &seed : s.starts.linked)
            s.detail.starts.push_back(graph.points[seed.second]);
        for (const auto &seed : s.finishes.linked)
            s.detail.finishes.push_back(graph.points[seed.second]);
    };
    constexpr std::array ranges{2.5, 5.0, 15.0};
    auto prepare_connector = [&](RouteSearch::Connector &c, h3::Vec point, bool outgoing) {
        if (c.choices_prepared)
            return;
        ScopedNativeTiming timer(stats_.cpu.connectors);
        if (s.advisory) {
            for (const auto &cached : graph.advice_connectors) {
                const auto [t, x, y, z] = cached.point - point;
                if (t == 0. && x == 0. && y == 0. && z == 0. && cached.component == component &&
                    cached.outgoing == outgoing && cached.broad == s.broad_connectors) {
                    c.linked = cached.linked;
                    c.band = ranges.size();
                    return;
                }
            }
        }
        const double limit = ranges.back();
        const double chord = h.chord(limit);
        const auto [min_x, max_x, min_z, max_z] = h.chart_window(point, limit);
        for (int x = static_cast<int>(std::floor(min_x / nav_cell));
             x <= static_cast<int>(std::floor(max_x / nav_cell)); ++x)
            for (int z = static_cast<int>(std::floor(min_z / nav_cell));
                 z <= static_cast<int>(std::floor(max_z / nav_cell)); ++z) {
                const auto found = graph.buckets.find({x, z});
                if (found == graph.buckets.end())
                    continue;
                for (const int id : found->second) {
                    if (graph.nodes[id] == 0 || (id < static_cast<int>(ground.size()) &&
                        (!ground[id].sample.walkable || terrain_.component(id) != component)))
                        continue;
                    const auto delta = point - graph.points[id];
                    if (h.dot(delta, delta) > chord * chord + 1e-12)
                        continue;
                    const double distance = h.dist(point, graph.points[id]);
                    if (distance < limit)
                        c.choices.push_back({distance, id});
                }
            }
        std::sort(c.choices.begin(), c.choices.end());
        c.choices_prepared = true;
    };
    auto connect = [&](RouteSearch::Connector &c, h3::Vec point, bool outgoing) {
        if (c.band == ranges.size())
            return true;
        ScopedNativeTiming timer(stats_.cpu.connectors);
        const auto frame = s.broad_connectors ? h.frame(point) : h3::Frame{};
        while (c.band < ranges.size()) {
            const auto limit = ranges[c.band];
            while (c.next < c.choices.size() && c.choices[c.next].first < limit) {
                if (budget && budget->edges == 0)
                    return false;
                if (budget)
                    --budget->edges;
                const auto [distance, id] = c.choices[c.next];
                unsigned direction = 1;
                if (s.broad_connectors) {
                    const auto tangent = h.log(point, graph.points[id]);
                    const double angle = std::atan2(h.dot(tangent, frame.east), h.dot(tangent, frame.north));
                    direction = 1U << (static_cast<unsigned>(std::floor((angle + std::numbers::pi) *
                                                                       4 / std::numbers::pi)) % 8);
                }
                if (!(c.directions & direction) && clear(id)) {
                    if (!spend_sweep(distance))
                        return false;
                    const auto node = graph.points[id];
                    if (outgoing ? static_segment(point, node, radius) : static_segment(node, point, radius)) {
                        c.linked.push_back({h.dist(point, node), id});
                        c.directions |= direction;
                        if (!s.broad_connectors || c.directions == 255) {
                            // On retry, keep approaches from different sides
                            // of a doorway/rail, even if one is slightly farther.
                            c.next = std::lower_bound(c.choices.begin() + c.next, c.choices.end(),
                                                      RouteSearch::Entry{limit, 0}) - c.choices.begin();
                            break;
                        }
                    }
                }
                ++c.next;
            }
            ++c.band;
            c.directions = 0;
        }
        if (s.advisory && !c.linked.empty()) {
            NavMask::Connector cached{point, component, outgoing, s.broad_connectors, c.linked};
            if (graph.advice_connectors.size() < advice_connector_cache_size)
                graph.advice_connectors.push_back(std::move(cached));
            else
                graph.advice_connectors[graph.next_advice_connector++ % advice_connector_cache_size] = std::move(cached);
        }
        return true;
    };
    if (!s.search_prepared) {
        // Take both endpoint snapshots before admission can lift graph points.
        if (s.starts.band < ranges.size())
            prepare_connector(s.starts, from, true);
        if (s.finishes.band < ranges.size())
            prepare_connector(s.finishes, to, false);
        s.connectors_prepared = true;
        if (!connect(s.starts, from, true))
            return {};
        if (s.starts.linked.empty()) {
            describe_connectors();
            return fail("start_connector");
        }
        if (!connect(s.finishes, to, false))
            return {};
        if (s.finishes.linked.empty()) {
            describe_connectors();
            return fail("goal_connector");
        }
    }
    auto contains = [](const std::vector<std::uint64_t> &set, int id) {
        return (set[static_cast<std::size_t>(id) / 64] >> (static_cast<unsigned>(id) % 64)) & 1U;
    };
    auto describe_closed = [&](const auto &reached) {
        if (!observe_failure)
            return;
        describe_connectors();
        std::vector<RouteSearch::Entry> closest;
        for (int id = 0; id < static_cast<int>(graph.points.size()); ++id)
            if (reached(id)) {
                ++s.detail.reached_nodes;
                closest.push_back({h.dist(graph.points[id], to), id});
            }
        const auto count = std::min<std::size_t>(closest.size(), 8);
        std::partial_sort(closest.begin(), closest.begin() + count, closest.end());
        for (std::size_t i = 0; i < count; ++i)
            s.detail.closest_reached.push_back(graph.points[closest[i].second]);
    };
    ScopedNativeTiming timer(stats_.cpu.search);
    auto retry_connectors = [&]() {
        s.broad_connectors = true;
        for (auto *c : {&s.starts, &s.finishes}) {
            c->linked.clear();
            c->next = c->band = c->directions = 0;
        }
        s.search_prepared = false;
        s.open = {};
        s.expanding = -1;
        s.rejected_paths = 0;
        return object_path(s, budget);
    };
    const double heuristic_weight = budget ? 1.25 : 1;
    // A distance field only changes priority in the bounded search. Keep
    // connector admission, body clearance and the ordered native validation
    // of every candidate. No cell in this table grants a traversable edge.
    const bool long_trip = budget && !graph.guide.goals.empty() && h.dist(from,to)>36;
    const auto distances = long_trip ? graph.guide.lookup(h,to) : std::span<const route_field::Cost>{};
    static const bool mobile = !std::getenv("CURVED_FIXED_ROUTE_GOALS");
    const auto landmarks = long_trip && distances.empty() && mobile
        ? route_field::Landmarks(graph.guide,s.finishes.linked) : route_field::Landmarks{};
    const bool guided = !distances.empty() || landmarks.active();
    static const bool share = std::getenv("CURVED_SHARE_ROUTES") && !std::getenv("CURVED_DISABLE_ROUTE_SHARING");
    static const bool defer = std::getenv("CURVED_EAGER_SWEEPS") == nullptr;
    const bool corridors = share && !s.advisory && !distances.empty();
    auto admit_edge = [&](int id, NavMask::Edge &edge) -> std::optional<bool> {
        if (edge.validity >= 0)
            return edge.validity == 1;
        bool certified_terrain = false;
        if (!h.spherical() && id < static_cast<int>(ground.size()) && edge.node < static_cast<int>(ground.size()) &&
            h.dist(graph.points[id], ground[id].point) < 1e-6 &&
            h.dist(graph.points[edge.node], ground[edge.node].point) < 1e-6) {
            const auto a = ground[id].base, b = ground[edge.node].base;
            const double body_height = std::max(1.9, radius * 2);
            certified_terrain =
                structures_.query(h.interpolate(a, b, .5), h.dist(a, b) * .5 + radius + body_height).empty();
        }
        if (certified_terrain) {
            ++stats_.cpu.terrain_edges_reused;
            edge.validity = route_ground_gaps(terrain_, graph.points[id], graph.points[edge.node]);
        } else {
            if (!spend_sweep(edge.length))
                return {};
            edge.validity = static_segment(graph.points[id], graph.points[edge.node], radius);
        }
        return edge.validity == 1;
    };
    auto goal_distance = [&](int id) {
        auto &distance = s.goal_distances[id];
        if (distance < 0) {
            double estimate = h.dist(graph.points[id], to);
            if (!distances.empty() && distances[id] != route_field::infinity) {
                estimate = std::max(estimate, double(distances[id]) / route_field::units);
                ++route_fields_.estimates;
            } else if (landmarks.active()) {
                estimate = std::max(estimate, double(landmarks.estimate(id)) / route_field::units);
                ++route_fields_.estimates;
            }
            distance = estimate * heuristic_weight;
        }
        return distance;
    };
    for (;;) {
        if (!s.candidate_path.empty()) {
            for (; s.validation_edge < s.candidate_path.size(); ++s.validation_edge) {
                const int id = s.candidate_path[s.validation_edge - 1], next = s.candidate_path[s.validation_edge];
                auto &links = graph.links[id];
                auto edge = std::find_if(links.begin(), links.end(), [&](const auto &e) { return e.node == next; });
                if (edge == links.end())
                    throw std::logic_error("Navigation candidate lacks an authored adjacency");
                if (budget && budget->edges == 0)
                    return {};
                if (budget)
                    --budget->edges;
                const auto accepted = admit_edge(id, *edge);
                if (!accepted)
                    return {};
                s.candidate_blocked |= !*accepted;
            }
            if (!s.candidate_blocked) {
                if (corridors) {
                    graph.corridors.remember(s.candidate_path, component, h, graph.points);
                    route_fields_.joins += s.joined_edges != 0;
                    route_fields_.reused_edges += s.joined_edges;
                }
                return std::move(s.candidate_path);
            }
            s.candidate_path.clear();
            s.joined_edges = 0;
            s.validation_edge = 1;
            s.candidate_blocked = false;
            ++s.rejected_paths;
            s.search_prepared = false;
            s.open = {};
            s.expanding = -1;
        }
        const bool optimistic = budget && s.rejected_paths < 5;
        // When whole optimistic paths keep hitting obstacles, check the
        // cheapest pending incoming edge as its destination comes off the
        // frontier. The source has a settled cost. Retain competing parents
        // until a directed physical check succeeds. Neither an offered
        // score nor a deferred edge counts as evidence of reachability.
        const bool offer_edges = budget && !optimistic && defer && guided;
        if (!s.search_prepared) {
            if (budget) {
                ++route_fields_.lookups;
                if (guided) ++route_fields_.guided;
            }
            for (const auto &closed : graph.closed_reachable_sets) {
                const bool all_starts = std::all_of(s.starts.linked.begin(), s.starts.linked.end(),
                                                    [&](const auto &seed) { return contains(closed, seed.second); });
                const bool no_goal = std::none_of(s.finishes.linked.begin(), s.finishes.linked.end(),
                                                  [&](const auto &seed) { return contains(closed, seed.second); });
                if (all_starts && no_goal) {
                    if (!s.broad_connectors && allow_connector_retry)
                        return retry_connectors();
                    describe_closed([&](int id) { return contains(closed, id); });
                    return fail("cached_disconnected_graph");
                }
            }
            s.costs.assign(graph.points.size(), std::numeric_limits<double>::infinity());
            s.goal_distances.assign(graph.points.size(), -1);
            // Weighted A* can reopen the same node many thousands of times
            // behind an obstruction. Budgeted searches commit a parent once
            // per expansion. A new candidate search clears these marks, while
            // the graph retains proven blocked edges. Synchronous exact
            // searches keep the original unweighted relaxation behavior.
            if (budget) s.expanded.assign(graph.points.size(), 0);
            s.parents.assign(graph.points.size(), -1);
            for (const auto [distance, id] : s.starts.linked) {
                s.costs[id] = std::min(s.costs[id], distance);
                s.open.push({s.costs[id] + goal_distance(id), id});
            }
            s.search_prepared = true;
        }
        while (s.expanding >= 0 || !s.open.empty()) {
            if (budget && budget->edges == 0)
                return {};
            if (s.expanding < 0) {
                if (budget)
                    --budget->edges;
                const auto offer = s.open.top();
                const auto id = offer.node;
                if (offer.from >= 0) {
                    auto &edge = graph.links[offer.from][offer.edge];
                    const auto cost = s.costs[offer.from] + edge.length;
                    if (s.expanded[id] || cost >= s.costs[id] || edge.validity == 0) {
                        s.open.pop();
                        continue;
                    }
                    const auto accepted = admit_edge(offer.from, edge);
                    if (!accepted)
                        return {}; // Resume the same offer on a fresh sweep budget.
                    ++route_fields_.inspected;
                    if (!*accepted) {
                        s.open.pop();
                        continue;
                    }
                    s.costs[id] = cost;
                    s.parents[id] = offer.from;
                }
                s.open.pop();
                if (offer.score > s.costs[id] + goal_distance(id) + 1e-6)
                    continue;
                if (budget) {
                    if (s.expanded[id]) continue;
                    s.expanded[id] = 1;
                }
                const bool finish = std::any_of(s.finishes.linked.begin(), s.finishes.linked.end(),
                                                [&](const auto &seed) { return seed.second == id; });
                // Join only a short, already walked direction ending at one
                // of this request's own admitted connectors. Never join the
                // synchronous search or skip the normal swept validation.
                const auto suffix = !finish && corridors && optimistic
                    ? graph.corridors.suffix(id, component, goal_distance(id) + 5., s.finishes.linked, s.expanded)
                    : std::span<const int>{};
                if (finish || !suffix.empty()) {
                    std::vector<int> path;
                    for (int at = id; at >= 0; at = s.parents[at])
                        path.push_back(at);
                    std::reverse(path.begin(), path.end());
                    if (!optimistic)
                        return path;
                    s.joined_edges = suffix.size();
                    path.insert(path.end(), suffix.begin(), suffix.end());
                    // Test only edges on the candidate route before publishing
                    // it. Near castles this avoids probing scores of alternative
                    // portals which will never be used. Blocked edges remain
                    // excluded from the next search on the same geometry.
                    s.candidate_path = std::move(path);
                    break;
                }
                s.expanding = id;
                s.next_edge = 0;
            }
            const auto id = s.expanding;
            for (; s.next_edge < graph.links[id].size(); ++s.next_edge) {
                if (budget && budget->edges == 0)
                    return {};
                if (budget)
                    --budget->edges;
                auto &edge = graph.links[id][s.next_edge];
                if (budget && s.expanded[edge.node]) continue;
                if (!clear(edge.node))
                    continue;
                // The heuristic cannot exceed the cost of a lazily lifted edge.
                if (!edge.length_verified) {
                    edge.length = std::max(edge.length, h.dist(graph.points[id], graph.points[edge.node]));
                    edge.length_verified = true;
                }
                const double length = edge.length;
                if (s.costs[id] + length >= s.costs[edge.node])
                    continue;
                if (edge.validity == 0)
                    continue;
                if (!optimistic && edge.validity < 0) {
                    // Bound pending alternatives independently of the graph
                    // size. When full, admit new offers in the ordinary way.
                    if (offer_edges && s.open.size() < 32768) {
                        s.open.push({s.costs[id] + length + goal_distance(edge.node), edge.node,
                                     id, static_cast<unsigned>(s.next_edge), ++s.offer_order});
                        ++route_fields_.deferred;
                        continue;
                    }
                    const auto accepted = admit_edge(id, edge);
                    if (!accepted)
                        return {};
                    if (!*accepted)
                        continue;
                }
                s.costs[edge.node] = s.costs[id] + length;
                s.parents[edge.node] = id;
                s.open.push({s.costs[edge.node] + goal_distance(edge.node), edge.node});
            }
            s.expanding = -1;
        }
        if (s.candidate_path.empty())
            break;
    }
    // Only a completely exhausted frontier proves a directed disconnection.
    std::vector<std::uint64_t> closed((graph.points.size() + 63) / 64);
    for (std::size_t id = 0; id < s.costs.size(); ++id)
        if (std::isfinite(s.costs[id]))
            closed[id / 64] |= std::uint64_t{1} << (id % 64);
    const bool can_retry = !s.broad_connectors && allow_connector_retry;
    if (!can_retry)
        describe_closed([&](int id) { return contains(closed, id); });
    if (graph.closed_reachable_sets.size() < 64)
        graph.closed_reachable_sets.push_back(std::move(closed));
    else
        graph.closed_reachable_sets[graph.next_closed_set++ % 64] = std::move(closed);
    return can_retry ? retry_connectors() : fail("disconnected_graph");
}
} // namespace curved
