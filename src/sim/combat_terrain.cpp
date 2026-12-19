#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <cmath>
#include <limits>
#include <numbers>

namespace curved {
namespace {
using namespace combat_ai;
constexpr double direct_range = 18;
constexpr unsigned probes_per_tick = 8, queued_routes = 8;
constexpr unsigned route_advice_cache_size = 32;
constexpr unsigned reply_ticks = 60;
constexpr double same_floor = .02;

float bounded(double value, double scale) { return static_cast<float>(value / (scale + std::abs(value))); }

bool same_point(h3::Vec a, h3::Vec b) { return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z; }

void update_travel_time(const Actor &actor, CombatTerrainReply &reply) {
    const double speed = actor.values.effective(Value::MoveSpeed);
    reply.travel_time = speed > 0 ? reply.length / speed : 0.;
}

void identity(Observation &out, unsigned first, std::uint64_t value) {
    for (unsigned part = 0; part < 4; ++part)
        out[first + part] = static_cast<float>((value >> (part * 16)) & 0xffff) / 65536.f;
}

void observe_point(const h3::Space &space, const h3::Frame &frame, h3::Vec origin, h3::Vec point,
                   float *out) {
    const auto displacement = space.log(origin, point);
    out[PointPresent] = 1;
    out[PointRight] = bounded(space.dot(displacement, frame.east), 16.);
    out[PointForward] = bounded(space.dot(displacement, frame.north), 16.);
    out[PointUp] = bounded(space.height(point) - space.height(origin), 4.);
}

bool path_turn(const h3::Space &space, h3::Vec previous, h3::Vec point, h3::Vec next) {
    const auto at = space.ground(point);
    const auto in = space.log(at, space.ground(previous)), out = space.log(at, space.ground(next));
    const double scale = space.norm(in) * space.norm(out);
    return scale > .02 && space.dot(in, out) > -.866 * scale;
}

int support_layer(const Terrain &terrain, h3::Vec point) {
    const double level = terrain.space().height(point) - terrain.height(point);
    return level > .35 ? 1 : level < -.35 ? -1 : 0;
}

struct RouteMarkers {
    std::optional<h3::Vec> turn, floor;
    double turn_distance = 0, floor_distance = 0, length = 0;
};

RouteMarkers route_markers(const Terrain &terrain, std::span<const h3::Vec> points) {
    RouteMarkers result;
    const auto &space = terrain.space();
    const double start_height = space.height(points.front());
    const int layer = support_layer(terrain, points.front());
    for (std::size_t i = 1; i < points.size(); ++i) {
        const auto point = points[i];
        result.length += space.dist(points[i - 1], point);
        if (!result.turn && i + 1 < points.size() && path_turn(space, points[i - 1], point, points[i + 1])) {
            result.turn = point;
            result.turn_distance = result.length;
        }
        if (!result.floor && (support_layer(terrain, point) != layer || std::abs(space.height(point) - start_height) > .8)) {
            result.floor = point;
            result.floor_distance = result.length;
        }
    }
    return result;
}

void write_terrain_reply(const Terrain &terrain, const Actor &actor, const CombatTerrainReply &reply,
                         std::uint64_t tick, Observation &out) {
    const auto &space = terrain.space();
    const auto frame = space.frame(actor.position, actor.yaw);
    out[TerrainResultKind] = static_cast<unsigned>(reply.request.kind) - static_cast<unsigned>(SenseKind::Floor) + 1;
    out[TerrainResultStatus] = static_cast<unsigned>(reply.status) / static_cast<float>(TerrainReply::Count);
    out[TerrainResultAge] = bounded((tick - reply.tick) * limits::step, 1.);
    if (terrain.valid_position(reply.request.point))
        observe_point(space, frame, actor.position, reply.request.point, out.data() + TerrainResultPoint);
    out[TerrainResultHasBelow] = reply.below.has_value();
    out[TerrainResultHasAbove] = reply.above.has_value();
    if (reply.below || reply.above) {
        const auto below = reply.below ? *reply.below : *reply.above;
        out[TerrainResultBelow] = bounded(space.height(below), 32.);
        out[TerrainResultAbove] = bounded(space.height(reply.above.value_or(below)), 32.);
    }
    if (reply.direct)
        out[TerrainResultDirect] = *reply.direct ? 1.f : -1.f;
    if (reply.visible)
        out[TerrainResultVisible] = *reply.visible ? 1.f : -1.f;
    out[TerrainResultCover] = reply.cover;
    out[TerrainResultLength] = bounded(reply.length, 32.);
    out[TerrainResultTravelTime] = bounded(reply.travel_time, 20.);
    for (unsigned i = 0; i < reply.path.size(); ++i)
        if (reply.path[i])
            observe_point(space, frame, actor.position, *reply.path[i], out.data() + terrain_path_offset(i));
}
} // namespace

void World::set_combat_battlefield(std::string_view mode) {
    combat_map_id_ = combat_ai::hash_bytes(std::as_bytes(std::span(terrain_.recipe().id)));
    combat_mode_id_ = combat_ai::hash_bytes(std::as_bytes(std::span(mode)));
}

void World::observe_combat_terrain(Actor &actor, const Actor *enemy, combat_ai::SenseRequest request,
                                  combat_ai::Sample &sample) {
    using namespace combat_ai;
    const auto &space = terrain_.space();
    if (actor.combat_terrain && (actor.combat_terrain->request.geometry_revision != geometry_revision_ ||
        (actor.combat_terrain->status == TerrainReply::Pending && stats_.ticks - actor.combat_terrain->tick > reply_ticks))) {
        const auto old_request = actor.combat_terrain->request;
        const auto old_origin = actor.combat_terrain->origin;
        auto &stale = actor.combat_terrain.emplace();
        stale.request = old_request;
        stale.request.geometry_revision = geometry_revision_;
        stale.status = TerrainReply::Stale;
        stale.tick = stats_.ticks;
        stale.origin = old_origin;
    }
    if (terrain_sense(request.kind))
        request_combat_terrain(actor, request);

    auto &out = sample.input.observation;
    const auto [x, y, z] = space.fermi(actor.position);
    out[MapX] = bounded(x, 64.);
    out[MapY] = bounded(y, 64.);
    out[MapZ] = bounded(z, 32.);
    out[MapYawSin] = static_cast<float>(std::sin(actor.yaw));
    out[MapYawCos] = static_cast<float>(std::cos(actor.yaw));
    // The current metric is isotropic. Keep distinct plane inputs so future
    // directional metrics can supply all three without changing the policy layout.
    out[CurvatureXY] = out[CurvatureXZ] = out[CurvatureYZ] = bounded(space.curvature(), 1. / (48. * 48.));
    out[MapClosedGround] = terrain_.recipe().closed_ground;
    identity(out, MapId0, combat_map_id_);
    identity(out, ModeId0, combat_mode_id_);
    if (arena_match_) {
        out[ArenaContext] = 1;
        const int seconds = arena_match_->seconds_left(stats_.ticks);
        out[ArenaTimeLeft] = seconds == ArenaRules::unlimited ? -1.f : bounded(seconds, 60.);
        if (const auto *fighter = arena_match_->fighter(actor.handle))
            out[ArenaLives] = fighter->lives_left == ArenaRules::unlimited ? -1.f : bounded(fighter->lives_left, 4.);
    }

    const auto frame = space.frame(actor.position, actor.yaw);
    auto &points = sample.terrain_points;
    const auto put = [&](TerrainTarget slot, h3::Vec point) {
        if (terrain_.valid_position(point))
            points[static_cast<unsigned>(slot)] = point;
    };
    if (actor.moving && !actor.awaiting_route) {
        std::array<h3::Vec, 10> route;
        unsigned count = 0;
        route[count++] = actor.position;
        for (auto i = actor.waypoint; i < actor.route.size() && count + 1 < route.size(); ++i)
            route[count++] = nav_point(actor, actor.route[i]);
        if (actor.route.size() <= actor.waypoint + count - 1)
            route[count++] = actor.move_goal;
        const auto marks = route_markers(terrain_, std::span(route).first(count));
        put(TerrainTarget::Waypoint, route[1]);
        observe_point(space, frame, actor.position, route[1], out.data() + ActiveWaypoint);
        out[ActiveTurnDistance] = bounded(marks.turn_distance, 16.);
        out[ActiveFloorDistance] = bounded(marks.floor_distance, 16.);
    }
    if (actor.combat_objective.duty != CombatDuty::None)
        put(TerrainTarget::Objective, actor.combat_objective.point);
    else if (actor.tactical_order)
        put(TerrainTarget::Objective, actor.tactical_order->destination);
    else if (actor.path_request)
        put(TerrainTarget::Objective, *actor.path_request);

    if (enemy) {
        put(TerrainTarget::Contact, enemy->position);
        sample.terrain_view = space.offset(enemy->position, 0, 1.4 - (enemy->sneaking ? sneak_crouch : 0), 0);
    } else {
        const CombatContactMemory *recent = nullptr;
        for (const auto &contact : actor.combat_contacts)
            if (contact.relation < 0 && contact.last_seen && stats_.ticks - contact.last_seen <= contact_life &&
                (!recent || contact.last_seen > recent->last_seen))
                recent = &contact;
        if (recent) {
            put(TerrainTarget::Contact, recent->seen_point);
            sample.terrain_view = space.offset(recent->seen_point, 0, 1.4, 0);
        }
    }
    const auto nearby = [&](double right, double forward) {
        return space.lift(space.ground(space.offset(actor.position, right, 0, forward, actor.yaw)), z);
    };
    put(TerrainTarget::Ahead, nearby(0, 4.));
    put(TerrainTarget::Left, nearby(-3., 1.));
    put(TerrainTarget::Right, nearby(3., 1.));
    sample.terrain_revision = geometry_revision_;

    bool waiting = false;
    if (const auto &reply = actor.combat_terrain;
        reply && (reply->status == TerrainReply::Pending || stats_.ticks - reply->tick <= reply_ticks)) {
        write_terrain_reply(terrain_, actor, *reply, stats_.ticks, out);
        waiting = reply->status == TerrainReply::Pending;
        if (reply->below)
            put(TerrainTarget::Below, *reply->below);
        if (reply->above && (!reply->below || space.dist(*reply->above, *reply->below) > same_floor))
            put(TerrainTarget::Above, *reply->above);
    }
    const bool ready = !waiting && (!actor.combat_terrain || stats_.ticks - actor.combat_terrain->tick >= 6);
    out[CanProbeTerrain] = ready;
    out[CanProbeRoute] = ready && !actor.airborne && !actor.step_target;
    out[CanProbeView] = ready && sample.terrain_view.has_value();
    for (unsigned i = 0; i < points.size(); ++i)
        if (points[i])
            observe_point(space, frame, actor.position, *points[i], out.data() + terrain_target_offset(i));
}

void World::request_combat_terrain(Actor &actor, combat_ai::SenseRequest request) {
    using namespace combat_ai;
    if (actor.combat_terrain && actor.combat_terrain->status == TerrainReply::Pending)
        return;
    auto &reply = actor.combat_terrain.emplace();
    reply.request = request;
    reply.status = TerrainReply::Ready;
    reply.tick = stats_.ticks;
    reply.origin = actor.position;
    const auto &space = terrain_.space();
    if (request.geometry_revision != geometry_revision_) {
        reply.status = TerrainReply::Stale;
        reply.request.geometry_revision = geometry_revision_;
        return;
    }
    const bool route = request.kind == SenseKind::Route;
    if (!terrain_.valid_position(request.point) || !probe_in_range(space,actor.position,request.point,route)) {
        reply.status = TerrainReply::OutOfRange;
        return;
    }
    const auto &unit = catalog_.units.at(actor.base);
    if (route) {
        if (actor.airborne || actor.step_target) {
            reply.status = TerrainReply::Busy;
            return;
        }
        for (const auto &cached : terrain_route_advice_)
            if (same_point(cached.from, actor.position) && same_point(cached.reply.request.point, request.point) &&
                cached.radius == unit.radius && cached.component == actor.navigation_component) {
                reply = cached.reply;
                reply.request = request;
                reply.tick = stats_.ticks;
                reply.origin = actor.position;
                update_travel_time(actor, reply);
                ++stats_.cpu.terrain_route_cache_hits;
                return;
            }
        if (terrain_route_queue_.size() >= queued_routes) {
            reply.status = TerrainReply::Busy;
            return;
        }
    }
    if (terrain_probes_this_tick_ >= probes_per_tick) {
        reply.status = TerrainReply::Busy;
        return;
    }
    ++terrain_probes_this_tick_;
    const double asked_height = space.height(request.point);
    double best_below = -std::numeric_limits<double>::infinity(), best_above = -best_below;
    std::optional<h3::Vec> exact;
    for (auto floor : support_points(request.point)) {
        if (!static_clear(floor, unit.radius))
            continue;
        const double height = space.height(floor);
        if (std::abs(height - asked_height) <= same_floor) {
            if (!exact || std::abs(height - asked_height) < std::abs(space.height(*exact) - asked_height))
                exact = floor;
        } else if (height < asked_height && height > best_below) {
            best_below = height;
            reply.below = floor;
        } else if (height > asked_height && height < best_above) {
            best_above = height;
            reply.above = floor;
        }
    }
    if (exact) {
        reply.goal = *exact;
        if (!reply.below)
            reply.below = exact;
        if (!reply.above)
            reply.above = exact;
    } else if (!reply.below && !reply.above) {
        reply.status = TerrainReply::NoSupport;
        return;
    } else {
        reply.goal = reply.above && (!reply.below || best_above - asked_height < asked_height - best_below)
            ? *reply.above : *reply.below;
    }
    if (!route && !actor.airborne && !actor.step_target && space.dist(actor.position, reply.goal) <= direct_range)
        reply.direct = static_segment(actor.position, reply.goal, unit.radius);

    if (request.kind == SenseKind::View && space.valid(request.view_from)) {
        const auto eye = space.offset(reply.goal, 0, 1.55 - (actor.sneaking ? sneak_crouch : 0), 0);
        reply.visible = combat_cover_clear(eye, request.view_from, CombatProbe::Requested);
        reply.cover = combat_cover_amount(request.view_from, reply.goal, actor.sneaking, CombatProbe::Requested).value_or(0.f);
        if (!reply.visible)
            reply.status = TerrainReply::Busy;
    }
    if (route) {
        reply.status = TerrainReply::Pending;
        terrain_route_queue_.emplace_back(actor.handle, reply.tick);
    }
}

void World::finish_combat_terrain_route(Actor &actor, h3::Vec start, std::span<const int> nodes) {
    using namespace combat_ai;
    auto &reply = *actor.combat_terrain;
    const auto &space = terrain_.space();
    std::vector<h3::Vec> path;
    path.reserve(nodes.size() + 2);
    path.push_back(start);
    for (const auto node : nodes)
        path.push_back(nav_point(actor, node));
    path.push_back(reply.goal);
    constexpr std::size_t max_retained_vertices = 4096;
    reply.route.assign(path.begin(), path.begin() + std::min(path.size(), max_retained_vertices));
    reply.route_complete = path.size() <= max_retained_vertices;
    const auto markers = route_markers(terrain_, path);
    reply.length = markers.length;
    update_travel_time(actor, reply);
    reply.path[path_samples] = markers.turn;
    reply.path[path_samples + 1] = markers.floor;
    const double radius = catalog_.units.at(actor.base).radius;
    unsigned sample = 0;
    double walked = 0;
    for (std::size_t i = 1; i < path.size() && sample < path_samples; ++i) {
        const double length = space.dist(path[i - 1], path[i]);
        if (length <= .001)
            continue;
        while (sample < path_samples && (2U << sample) <= walked + length) {
            const double part = ((2U << sample) - walked) / length;
            const auto ground = space.interpolate(space.ground(path[i - 1]), space.ground(path[i]), part);
            const double height = std::lerp(space.height(path[i - 1]), space.height(path[i]), part);
            auto point = path[i];
            double error = .8;
            for (const auto floor : support_points(space.lift(ground, height))) {
                const double difference = std::abs(space.height(floor) - height);
                if (difference < error && static_clear(floor, radius)) {
                    point = floor;
                    error = difference;
                }
            }
            reply.path[sample++] = point;
        }
        walked += length;
    }
    if (sample < path_samples)
        reply.path[sample] = reply.goal;
    reply.status = TerrainReply::Ready;
    reply.tick = stats_.ticks;
}

CombatRouteDrawing World::combat_route_drawing(Handle handle) const {
    CombatRouteDrawing drawing;
    const auto *actor = inspect(handle);
    if (!actor || !actor->combat_terrain)
        return drawing;
    const auto &reply = *actor->combat_terrain;
    if (reply.request.kind != combat_ai::SenseKind::Route || reply.status != combat_ai::TerrainReply::Ready ||
        reply.request.geometry_revision != geometry_revision_ || reply.route.empty())
        return drawing;
    const auto &space = terrain_.space();
    const double radius = catalog_.units.at(actor->base).radius;
    constexpr std::size_t max_points = 4096;
    drawing.points.reserve(std::min(max_points, reply.route.size() * 8));
    drawing.points.push_back(reply.route.front());
    drawing.complete = reply.route_complete;
    // Use the same native normal-ray admission and 0.2 m ground lattice as
    // static_segment's supported route validation. This traces its actual
    // support surfaces, including stacked floors, without changing movement.
    for (std::size_t edge = 1; edge < reply.route.size(); ++edge) {
        const auto from = reply.route[edge - 1], to = reply.route[edge];
        const auto base = space.ground(from), destination = space.ground(to);
        const double distance = space.dist(base, destination);
        if (space.spherical() && distance >= (std::numbers::pi - 1e-6) * space.radius()) {
            drawing.complete = false;
            break;
        }
        const auto direction = space.log(base, destination);
        const auto panels = std::max(1U, static_cast<unsigned>(std::ceil(distance / .2)));
        auto previous = from;
        for (unsigned i = 1; i <= panels; ++i) {
            if (drawing.points.size() == max_points) {
                drawing.complete = false;
                return drawing;
            }
            const auto desired = space.exp(base, direction * (static_cast<double>(i) / panels));
            const auto support = walking_surface(desired, previous, radius);
            if (!support) {
                drawing.complete = false;
                return drawing;
            }
            drawing.points.push_back(*support);
            previous = *support;
        }
        if (space.dist(previous, to) > .05) {
            drawing.complete = false;
            break;
        }
        drawing.points.back() = to;
    }
    return drawing;
}

void World::service_combat_terrain_routes(RouteBudget &remaining) {
    using namespace combat_ai;
    if (!terrain_route_ && terrain_route_queue_.empty())
        return;
    ScopedNativeTiming timer(stats_.cpu.terrain_route_advice);
    const RouteBudget available{std::min(remaining.edges, limits::route_edges_per_tick / 4),
                                std::min(remaining.sweeps, limits::route_sweep_work_per_tick / 2)};
    RouteBudget budget = available;
    const auto pending = [](const Actor *actor, std::uint64_t tick) {
        return actor && actor->combat_terrain && actor->combat_terrain->status == TerrainReply::Pending &&
               actor->combat_terrain->tick == tick;
    };
    const auto stale = [&](Actor &actor) {
        auto &reply = *actor.combat_terrain;
        if (reply.request.geometry_revision != geometry_revision_ || !ai || !combat || actor.airborne || actor.step_target ||
            stats_.ticks - reply.tick > reply_ticks || !combat_policy_owns(actor) ||
            !combat_ai_controller(actor.faction)->senses_terrain()) {
            reply.status = TerrainReply::Stale;
            reply.tick = stats_.ticks;
            return true;
        }
        return false;
    };
    const auto &space = terrain_.space();
    unsigned started = 0;
    while (terrain_route_ || !terrain_route_queue_.empty()) {
        if (!terrain_route_) {
            const auto [handle, tick] = terrain_route_queue_.front();
            auto *actor = entities_.get(handle);
            if (!pending(actor, tick) || stale(*actor)) {
                terrain_route_queue_.pop_front();
                continue;
            }
            if (!budget.edges || !budget.sweeps || started == limits::route_starts_per_tick / 2)
                break;
            terrain_route_queue_.pop_front();
            ++started;
            const double radius = catalog_.units.at(actor->base).radius;
            auto &job = terrain_route_.emplace(TerrainRouteJob{
                RouteSearch(handle, actor->position, actor->combat_terrain->goal, radius, actor->navigation_component), tick});
            job.search.advisory = true;
        }
        auto &[search, request_tick] = *terrain_route_;
        auto *actor = entities_.get(search.actor);
        if (!pending(actor, request_tick) || stale(*actor)) {
            terrain_route_.reset();
            continue;
        }
        auto &reply = *actor->combat_terrain;
        if (space.dist(actor->position, search.from) > 6.) {
            reply.status = TerrainReply::Stale;
            reply.tick = stats_.ticks;
            terrain_route_.reset();
            continue;
        }
        if (!budget.edges)
            break;
        if (!search.connectors_prepared && !reply.direct) {
            const double length = space.dist(search.from, search.to);
            if (length <= direct_range) {
                const unsigned work = route_sweep_work(length);
                if (budget.sweeps < work)
                    break;
                budget.sweeps -= work;
                reply.direct = static_segment(search.from, search.to, search.radius);
            }
        }
        if (reply.direct.value_or(false)) {
            finish_combat_terrain_route(*actor, search.from, {});
        } else {
            const auto result = object_path(search, &budget);
            if (!result)
                break;
            if (!result->empty())
                finish_combat_terrain_route(*actor, search.from, *result);
            else {
                reply.status = TerrainReply::Unreachable;
                reply.tick = stats_.ticks;
            }
        }
        const TerrainRouteAdvice advice{search.from, search.radius, search.component, reply};
        if (terrain_route_advice_.size() < route_advice_cache_size)
            terrain_route_advice_.push_back(advice);
        else
            terrain_route_advice_[next_terrain_route_advice_++ % route_advice_cache_size] = advice;
        terrain_route_.reset();
    }
    remaining.edges -= available.edges - budget.edges;
    remaining.sweeps -= available.sweeps - budget.sweeps;
}
} // namespace curved
