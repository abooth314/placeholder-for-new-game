#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/route_target.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace curved {
namespace {
bool connected_ground(const Terrain &terrain, h3::Vec point, int component) {
    if (!terrain.legal(point))
        return false;
    const int node = terrain.nearest(point);
    return terrain.component(node) == component &&
           terrain.segment_legal(point, terrain.nodes()[node].point);
}
h3::Vec route_bearing(const h3::Space &space, h3::Vec from, h3::Vec to) {
    // The antipode has no unique local bearing. Formation placement can use
    // a stable local axis while the ground graph chooses a traversable route.
    return space.spherical() && space.dot(from, to) < -1 + 1e-12
        ? space.frame(from).north
        : space.log(from, to);
}
} // namespace
bool World::sees_actor(h3::Vec observer, h3::Vec target) const {
    const auto &space = terrain_.space();
    return line_of_sight(space.offset(observer, 0, 1.55, 0), space.offset(target, 0, 1.23, 0));
}
void World::plan_squad(Squad &s) {
    if (control_source_ && std::all_of(s.members.begin(), s.members.end(), [&](Handle h) {
            return !inspect(h) || externally_controlled(h);
        })) return;
    const auto &h = terrain_.space();
    h3::Vec sum{};
    double hp = 0, max_hp = 0;
    std::size_t count = 0;
    bool neural_controlled = false;
    std::array<const Actor *, 2> observers{};
    for (auto handle : s.members)
        if (auto *a = entities_.get(handle); a && a->controller == Controller::SquadAI && a->ai) {
            sum = sum + a->position;
            hp += a->values.health();
            max_hp += a->values.effective(Value::MaxHealth);
            neural_controlled |= combat_policy_owns(*a);
            if (!observers[0])
                observers[0] = a;
            if (observers[0] != a &&
                (!observers[1] || h.dist(observers[0]->position, observers[1]->position) <
                                     h.dist(observers[0]->position, a->position)))
                observers[1] = a;
            ++count;
        }
    if (!count)
        return;
    const double len = h.flat() ? static_cast<double>(count) :
                                 std::sqrt(std::max(1e-10, std::abs(h.dot(sum, sum))));
    auto center = sum * (1 / len);
    if (h.flat())
        center.t = 1;
    if (h.spherical() && (len < .5 * count || std::abs(center.y) >= .98))
        center = observers[0]->position;
    s.center = terrain_.underground(center) || terrain_.ground_hole(center) ? center : terrain_.surface(center);
    double friendly = 0, hostile = 0, best = std::numeric_limits<double>::infinity();
    const Actor *threat = nullptr;
    struct NearbyEnemy { const Actor *actor = nullptr; double distance = 0, strength = 0; };
    std::array<NearbyEnemy, 6> enemies{};
    for (auto handle : spatial_.query(s.center, 32, h))
        if (auto *a = entities_.get(handle)) {
            const double d = h.dist(s.center, a->position);
            if (d > 32)
                continue;
            const double strength = (.5 + std::sqrt(a->values.health() / 85)) * (d < 20 ? 1 : .5);
            const int r = relation(s.faction, a->faction);
            if (r == 1)
                friendly += strength;
            else if (r == -1) {
                if (a->sneaking && std::none_of(observers.begin(), observers.end(), [&](const Actor *observer) {
                        return observer && tracks_hostile(*observer, *a);
                    }))
                    continue;
                NearbyEnemy found{a, d, strength};
                for (auto &slot : enemies)
                    if (!slot.actor || found.distance < slot.distance) {
                        std::swap(slot, found);
                        if (!found.actor)
                            break;
                    }
            }
        }
    for (const auto &candidate : enemies) {
        if (!candidate.actor)
            break;
        const bool visible = std::any_of(observers.begin(), observers.end(), [&](const Actor *a) {
            if (!a || (a->ignored_target == candidate.actor->handle && stats_.ticks < a->ignore_target_until))
                return false;
            if (a->tactical_order && a->tactical_order->limit_contact_at_goal &&
                h.dist(a->position, candidate.actor->position) > a->tactical_order->contact_range)
                return false;
            return sees_actor(*a, *candidate.actor);
        });
        if (visible) {
            hostile += candidate.strength;
            if (!threat) {
                best = candidate.distance;
                threat = candidate.actor;
            }
        }
    }
    s.ratio = (friendly + 1) / (hostile + 1);
    s.morale = std::clamp(.35 + .32 * s.ratio + .35 * hp / std::max(1.0, max_hp), .15, 1.25);
    const auto old = s.state;
    s.state = ActorState::Advancing;
    s.engagement = {};
    if (s.outpost >= 0 && outposts_[s.outpost].garrison == s.id) {
        s.state = ActorState::Holding;
        s.objective = outposts_[s.outpost].rally;
        return;
    }
    if (s.rally_until) {
        unsigned present = 0;
        for (auto handle : s.members)
            if (const auto *a = inspect(handle); a && a->ai && a->controller == Controller::SquadAI)
                present += h.dist(a->position, s.rally_point) < 8;
        if (!threat && present < 3 && stats_.ticks < s.rally_until) {
            s.state = ActorState::Gathering;
            s.objective = s.rally_point;
            return;
        }
        s.rally_until = 0;
        if (count >= 2)
            ++stats_.sorties;
    }
    if (threat && s.ratio < .58 && !neural_controlled) {
        s.state = ActorState::Retreating;
        s.objective = deployment_position(s.faction);
        double nearest = 100;
        for (auto &other : squads_)
            if (other.id != s.id && relation(s.faction, other.faction) == 1 && other.members.size() >= 3) {
                const double d = h.dist(s.center, other.center);
                if (d > 5 && d < nearest && h.dist(other.center, threat->position) > best + 3) {
                    s.objective = other.center;
                    nearest = d;
                }
            }
        if (old != s.state)
            ++stats_.retreats;
    } else if (threat) {
        s.state = s.ratio > 1.2 ? ActorState::Advancing : ActorState::Holding;
        s.objective = threat->position;
        s.engagement = threat->handle;
        if (!patrol_sites_.empty() && s.assignment != 0 && best > 9 && s.ratio > .72) {
            if (old == ActorState::Flanking && stats_.ticks < s.flank_until && h.dist(s.center, s.flank_point) > 4 &&
                h.dist(threat->position, s.flank_anchor) < 13) {
                s.state = ActorState::Flanking;
                s.objective = s.flank_point;
            } else if (const auto flank = flank_objective(s, threat->position)) {
                s.state = ActorState::Flanking;
                s.objective = s.flank_point = *flank;
                s.flank_anchor = threat->position;
                s.flank_until = stats_.ticks + 180;
                ++stats_.flank_orders;
            }
        }
    } else {
        if (ai && plan_outpost(s))
            return;
        best = std::numeric_limits<double>::infinity();
        s.state = count < 3 ? ActorState::Gathering : ActorState::Advancing;
        s.objective = deployment_position(s.faction);
        bool enemy = false;
        if (s.raid_keep >= 0 && (fortresses_[s.raid_keep].ruined || relation(s.faction, s.raid_keep) != -1)) {
            s.raid_keep = -1;
            s.raid_route.clear();
        }
        if (s.raid_keep < 0)
            for (const auto &f : fortresses_)
                if (!f.ruined && relation(s.faction, f.faction) == -1) {
                    const double distance = h.dist(s.center, f.position);
                    const double score = distance + ((f.faction + s.id) % faction_count()) * 3.;
                    if (score < best) {
                        best = score;
                        s.raid_keep = f.faction;
                    }
                }
        if (s.raid_keep >= 0) {
            enemy = true;
            s.objective = fortresses_[s.raid_keep].position;
            s.state = ActorState::Advancing;
        }
        if (!enemy)
            s.state = ActorState::Holding;
        const bool patrol = (!enemy || s.assignment != 0) && !patrol_sites_.empty() && plan_patrol(s);
        if (enemy && !patrol && terrain_.recipe().keep_ring_fraction > 0)
            follow_company_route(s, {s.objective, terrain_.component(deployment_node(s.faction)), false}, true);
    }
    if (threat && s.patrol_site >= 0)
        s.patrol_deadline = stats_.ticks + 450; // Resume the interrupted patrol after contact.
}
Handle World::nearest_target(const Actor &actor, bool support, double range, double minimum, bool adaptive_sight) {
    if (externally_controlled(actor.handle)) return {};
    const auto &h = terrain_.space();
    const auto &unit = catalog_.units.at(actor.base);
    const auto &attack = catalog_.attacks.at(unit.attack);
    const bool autonomous_attack = !support && actor.controller == Controller::SquadAI;
    const bool finishing = actor.sneak_finish_target && stats_.ticks < actor.sneak_finish_before;
    const bool mirror_duel = combat_drill_ && combat_drill_->active_distractions() == DrillDistractions::MirrorDuels;
    const auto &order = actor.tactical_order;
    const bool leashed = order && order->leash > 0 && !combat_policy_owns(actor);
    const bool policy_owned = combat_policy_owns(actor);
    const bool flanking = autonomous_attack && unit.has(Capability::Sneak) && !order && !finishing;
    const double bow_reach = autonomous_attack && weapon_style(unit, attack) == WeaponStyle::Bow
                                 ? attack.reach(actor.values) : 0.;
    struct Candidate { const Actor *actor = nullptr; double score = 0; };
    std::array<Candidate, 6> nearby{};
    for (auto handle : spatial_.query(actor.position, range, h))
        if (auto *a = entities_.get(handle)) {
            if (handle == actor.handle || (handle == actor.ignored_target && stats_.ticks < actor.ignore_target_until))
                continue;
            if (policy_owned) {
                const auto record = std::ranges::find(actor.combat_contacts, handle.ref, &CombatContactMemory::ref);
                if (record == actor.combat_contacts.end() || record->confirmed_dead ||
                    record->last_seen != actor.combat_search.observation_tick)
                    continue;
            }
            if (mirror_duel && !combat_drill_->allows_contact(actor.handle.ref, handle))
                continue;
            if (leashed && h.dist(order->destination, a->position) > order->leash)
                continue;
            const int r = relation(actor.faction, a->faction);
            if (r != (support ? 1 : -1) || (!support && !tracks_hostile(actor, *a)))
                continue;
            double missing = 0;
            if (support) {
                if (!can_receive_healing(*a))
                    continue;
                missing = a->values.effective(Value::MaxHealth) - a->values.health() + healing_absorb(*a);
                if (missing < .1)
                    continue;
            }
            const double d = h.dist(actor.position, a->position);
            if (d > range || (minimum > 0 && h.dist(h.ground(actor.position), h.ground(a->position)) < minimum))
                continue;
            double priority = d;
            if (support) {
                priority = d - missing * .4;
            } else if (finishing && handle == actor.sneak_finish_target) {
                priority -= 3.;
            } else if (flanking && d <= 18.) {
                const auto &target_unit = catalog_.units.at(a->base);
                if (!target_unit.has(Capability::Melee) && !target_unit.has(Capability::Siege))
                    priority -= 6.;
            } else if (bow_reach > 0 && d <= bow_reach) {
                priority -= 5. * (combat_damage_factor(catalog_, attack.damage_type, a->armor) - 1.);
                if (catalog_.units.at(a->base).has(Capability::Shield) &&
                    h.dot(h.log(a->position, actor.position), h.frame(a->position, a->yaw).north) > .5 * d)
                    priority += 4.;
            }
            Candidate candidate{a, priority};
            for (auto &slot : nearby)
                if (!slot.actor || candidate.score < slot.score) {
                    std::swap(slot, candidate);
                    if (!candidate.actor)
                        break;
                }
        }
    for (const auto &candidate : nearby)
        if (candidate.actor && (support || (policy_owned ? combat_contact_visible(actor, *candidate.actor, false) :
                                               adaptive_sight ? combat_contact_visible(actor, *candidate.actor)
                                                              : sees_actor(actor, *candidate.actor))))
            return candidate.actor->handle;
    return {};
}
static std::optional<h3::Vec> bow_firing_position(const World &world, const Actor &archer, const Actor &target,
                                                   const Squad &company, double reach) {
    const auto &h = world.terrain().space();
    const auto &units = world.catalog().units;
    const double distance = h.dist(archer.position, target.position);
    if (company.members.size() < 2 || distance < 5 || distance > reach)
        return {};
    const auto aim = h.offset(target.position, 0, 1.05, 0);
    // This is a planning check for a clear lane through the company. The
    // actual arrow still follows the ballistic sweep against all bodies and solids.
    const auto blocked = [&](h3::Vec feet) {
        const auto launch = h.offset(feet, 0, 1.45, 0);
        const auto ray = h.log(launch, aim);
        const double length = h.norm(ray);
        if (length <= .8)
            return false;
        const auto direction = ray * (1 / length);
        for (auto member : company.members) {
            const auto *ally = world.inspect(member);
            if (!ally || member == archer.handle)
                continue;
            const auto chest = h.offset(ally->position, 0, 1.22 - (ally->sneaking ? sneak_crouch : 0), 0);
            const double along = h.closest_along(launch, direction, chest);
            const double radius = units.at(ally->base).radius;
            if (along > .4 && along < length - .4 && h.dist(h.exp(launch, direction * along), chest) < radius)
                return true;
        }
        return false;
    };
    if (!blocked(archer.position))
        return {};
    const auto frame = h.frame(archer.position);
    const auto bearing = h.log(archer.position, target.position);
    const double yaw = std::atan2(h.dot(bearing, frame.east), h.dot(bearing, frame.north));
    const double side = archer.handle.ref % 2 ? 1. : -1.;
    const double radius = units.at(archer.base).radius;
    for (const double direction : {side, -side}) {
        const auto offset = h.offset(archer.position, direction * 2.3, 0, 0, yaw);
        const auto footing = world.walking_surface(offset, archer.position, radius);
        if (footing && h.dist(*footing, target.position) <= reach &&
            world.position_clear(*footing, radius, archer.handle) &&
            world.visible_at(h.offset(*footing, 0, 1.45, 0), aim) && !blocked(*footing))
            return footing;
    }
    return {};
}
bool World::melee_lane_busy(const Actor &a, const Actor &target, double reach) const {
    const auto &h = terrain_.space();
    const auto own = h.log(target.position, a.position);
    const double distance = h.norm(own);
    if (distance > reach + 1.5 || distance < .01)
        return false;
    for (auto handle : spatial_.query(target.position, reach + .3, h)) {
        const auto *other = inspect(handle);
        if (!other || handle == a.handle || other->target != target.handle || relation(a.faction, other->faction) != 1 ||
            !catalog_.units.at(other->base).has(Capability::Melee))
            continue;
        const auto lane = h.log(target.position, other->position);
        const double d = h.norm(lane);
        const bool leads = d < distance - .10 || (std::abs(d - distance) <= .10 && handle.ref < a.handle.ref);
        if (leads && d <= reach && h.dot(own, lane) > .73 * distance * d)
            return true;
    }
    return false;
}
void World::route(Actor &a, h3::Vec goal, bool defer_search, Handle pursuit) {
    ScopedNativeTiming timer(stats_.cpu.routing);
    const auto &h = terrain_.space();
    const double radius = catalog_.units.at(a.base).radius;
    if (pursuit) {
        const auto *target = inspect(pursuit);
        if (!target || !sees_actor(a, *target))
            return;
        if (combat_ai_ && target->airborne) {
            // Keep the last route until the target has real footing again.
            // Its current elevation describes a flight, not a floor to route to.
            a.think_at = std::min(a.think_at, stats_.ticks + 4);
            return;
        }
    }
    if (a.path_request && a.path_at > 0 && same_route_target(h, *a.path_request, goal, defer_search ? 2.3 : .7)) {
        // Cached edges belong to static geometry and are invalidated with it.
        // Keep the actual admitted destination, not the nearest graph node.
        if (!a.path_failed && a.moving)
            return;
        if (a.path_failed && stats_.ticks - a.path_at < 60) {
            a.moving = false;
            return;
        }
    }
    a.path_request = goal;
    a.path_at = stats_.ticks;
    a.path_failed = false;
    a.traffic_until = 0;
    const int home_component = a.navigation_component >= 0 ? a.navigation_component
                                                           : terrain_.component(terrain_.nearest(a.position));
    const double level = h.height(goal) - terrain_.height(goal);
    auto admit = [&](h3::Vec desired) -> std::optional<h3::Vec> {
        // Preserve the requested storey. Comparing height above local terrain
        // still admits normal terrain slopes without snapping upper floors down.
        std::optional<h3::Vec> best;
        for (const auto point : support_points(desired))
            if (std::abs((h.height(point) - terrain_.height(point)) - level) < .3 &&
                (std::abs(level) >= .3 || connected_ground(terrain_, point, home_component)) &&
                static_clear(point, radius) && (!best || h.height(point) > h.height(*best)))
                best = point;
        return best;
    };
    std::optional<h3::Vec> admitted;
    const bool exact_goal = a.manual_intent || autonomous_policy(a.handle) || externally_controlled(a.handle);
    if (exact_goal && supported(goal, radius) && static_clear(goal, radius))
        admitted = goal;
    else if (!exact_goal)
        admitted = admit(goal);
    if (!admitted && !exact_goal) {
        // A generated formation/guard offset can land in a wall or trunk. Use a
        // bounded local admission biased toward the approaching actor; graph
        // search still has to prove that the admitted endpoint is reachable.
        const auto frame = h.frame(goal);
        const auto toward = route_bearing(h, goal, a.position);
        const double facing = std::atan2(h.dot(toward, frame.east), h.dot(toward, frame.north));
        for (double distance : {std::max(.75, radius * 1.4), std::max(1.5, radius * 2),
                                std::max(3., radius * 2.5), std::max(5., radius * 3), 8.}) {
            for (double turn : {0., .785398163397, -.785398163397, 1.570796326795, -1.570796326795,
                                2.356194490192, -2.356194490192, 3.141592653590}) {
                const auto desired = h.exp(goal, frame.east * (std::sin(facing + turn) * distance) +
                                                     frame.north * (std::cos(facing + turn) * distance));
                admitted = admit(desired);
                if (admitted)
                    break;
            }
            if (admitted)
                break;
        }
    }
    a.move_goal = admitted.value_or(goal);
    a.moving = admitted && h.dist(a.position, a.move_goal) > .35;
    if (!admitted) {
        a.route.clear();
        a.path_failed = true;
        ++stats_.paths;
        ++stats_.path_failures;
        record_path_failure(a, *a.path_request, a.move_goal, "goal_admission");
        return;
    }
    goal = *admitted;
    if (!a.moving) {
        a.route.clear();
        return;
    }
    if ((!defer_search || h.dist(a.position, goal) <= 36) && static_segment(a.position, goal, radius)) {
        a.route.clear();
        return;
    }
    if (defer_search) {
        a.awaiting_route = true;
        search_queue_.emplace_back(a.handle, a.position, goal, radius, home_component);
        search_queue_.back().pursuit = pursuit;
        a.route.clear();
        a.moving = false;
    } else {
        RouteSearch search(a.handle, a.position, goal, radius, home_component);
        finish_route(a, search, *object_path(search));
    }
}
void World::finish_route(Actor &a, RouteSearch &search, std::vector<int> result) {
    a.awaiting_route = false;
    if (search.pursuit) {
        const auto &h = terrain_.space();
        double length = 0;
        auto previous = search.from;
        for (int node : result) {
            const auto point = nav_point(a, node);
            length += h.dist(previous, point);
            previous = point;
        }
        length += h.dist(previous, search.to);
        const auto *target = inspect(search.pursuit);
        const auto direct = h.dist(search.from, search.to);
        if (!target || !sees_actor(a, *target) || result.empty() ||
            length > std::clamp(direct * 1.62 + 4, 12., 45.)) {
            a.ignored_target = search.pursuit;
            a.ignore_target_until = stats_.ticks + 90;
            if (a.target == search.pursuit)
                a.target = {};
            a.think_at = std::min(a.think_at, stats_.ticks + 1);
            a.moving = false;
            a.route.clear();
            a.path_request.reset();
            ++stats_.abandoned_pursuits;
            return;
        }
    }
    a.route = std::move(result);
    a.moving = !a.route.empty();
    a.move_goal = search.to;
    a.waypoint = 0;
    ++stats_.paths;
    if (a.route.empty()) {
        ++stats_.path_failures;
        a.path_failed = true;
        a.moving = false;
        record_path_failure(a, a.path_request.value_or(search.to), a.move_goal, search.failure,
                            std::move(search.detail));
    }
}
void World::queue_route(Actor &a, h3::Vec goal, Handle pursuit) {
    if (a.awaiting_route)
        return;
    const auto &h = terrain_.space();
    if (a.path_request && a.path_at > 0 && same_route_target(h, *a.path_request, goal) &&
        ((!a.path_failed && a.moving) || (a.path_failed && stats_.ticks - a.path_at < 60))) {
        a.queued_goal.reset();
        return;
    }
    if (!a.route_queued) {
        if (route_queue_.size() >= limits::actors)
            return;
        a.route_queued = true;
        route_queue_.push_back(a.handle);
        stats_.peak_route_queue = std::max(stats_.peak_route_queue, static_cast<unsigned>(route_queue_.size()));
    }
    a.queued_goal = goal;
    a.queued_pursuit = pursuit;
}
void World::cancel_route(Actor &a) {
    a.queued_goal.reset();
    a.queued_pursuit = {};
    if (a.awaiting_route) {
        if (active_route_ && active_route_->actor == a.handle)
            active_route_.reset();
        else
            std::erase_if(search_queue_, [&](const auto &job) { return job.actor == a.handle; });
        a.awaiting_route = false;
    }
}
void World::service_routes() {
    RouteBudget budget;
    if (!ai) {
        service_combat_terrain_routes(budget);
        return;
    }
    unsigned started = 0;
    auto eligible = [&](const Actor *a) {
        return a && a->controller == Controller::SquadAI && a->ai && !a->airborne && !a->step_target;
    };
    // Cheap direct requests can finish while a disconnected or crowded
    // search continues over multiple ticks. They don't sit behind its frontier.
    while (!route_queue_.empty() && started < limits::route_starts_per_tick) {
        const auto handle = route_queue_.front();
        route_queue_.pop_front();
        auto *a = entities_.get(handle);
        if (!a)
            continue;
        a->route_queued = false;
        const auto goal = a->queued_goal;
        const auto pursuit = a->queued_pursuit;
        a->queued_goal.reset();
        a->queued_pursuit = {};
        if (!goal || !eligible(a) || a->manual_intent)
            continue;
        ++started;
        route(*a, *goal, true, pursuit);
    }
    unsigned searches = 0;
    while (active_route_ || (!search_queue_.empty() && searches < limits::route_starts_per_tick &&
                             budget.edges > 0 && budget.sweeps >= 4)) {
        if (!active_route_) {
            active_route_.emplace(std::move(search_queue_.front()));
            search_queue_.pop_front();
        }
        auto *a = entities_.get(active_route_->actor);
        if (!eligible(a)) {
            if (a)
                a->awaiting_route = false;
            active_route_.reset();
            continue;
        }
        ++stats_.route_slices;
        ++searches;
        auto result = object_path(*active_route_, &budget);
        if (!result) {
            ++stats_.route_yields;
            break;
        }
        finish_route(*a, *active_route_, std::move(*result));
        ++stats_.route_completions;
        active_route_.reset();
    }
    stats_.peak_route_queue = std::max(stats_.peak_route_queue,
                                      static_cast<unsigned>(route_queue_.size() + search_queue_.size()));
    service_combat_terrain_routes(budget);
    stats_.peak_route_edges = std::max(stats_.peak_route_edges, limits::route_edges_per_tick - budget.edges);
    stats_.peak_route_sweep_work = std::max(stats_.peak_route_sweep_work,
                                            limits::route_sweep_work_per_tick - budget.sweeps);
}
bool World::set_tactical_order(Handle handle, h3::Vec destination, double leash, double contact_range,
                               bool hold_position, TacticalOrder::Combat combat, std::optional<h3::Vec> look_at,
                               bool limit_contact_at_goal) {
    if (!apply_tactical_order(handle, {destination, leash, contact_range, hold_position, combat, look_at,
                                      limit_contact_at_goal}))
        return false;
    chat_agents_.erase(handle.ref);
    return true;
}

bool World::apply_tactical_order(Handle handle, const TacticalOrder &order) {
    auto *actor = entities_.get(handle);
    const auto &[destination, leash, contact_range, hold_position, combat, look_at, limit_contact_at_goal] = order;
    if (!actor || !terrain_.valid_position(destination) || !std::isfinite(leash) || leash < 0 ||
        !std::isfinite(contact_range) || contact_range < 0 || (look_at && !terrain_.valid_position(*look_at)))
        return false;
    if (actor->tactical_order && actor->tactical_order->leash == leash &&
        actor->tactical_order->contact_range == contact_range &&
        actor->tactical_order->hold_position == hold_position &&
        actor->tactical_order->combat == combat &&
        actor->tactical_order->limit_contact_at_goal == limit_contact_at_goal &&
        terrain_.space().dist(actor->tactical_order->destination, destination) < .4) {
        actor->tactical_order->look_at = look_at;
        return true;
    }
    actor->tactical_order = order;
    actor->think_at = std::min(actor->think_at, stats_.ticks + 1 + (handle.ref % 8));
    return true;
}
void World::plan_actor(Actor &a) {
    if (externally_controlled(a.handle)) return;
    ScopedNativeTiming timer(stats_.cpu.planning);
    if (autonomous_policy(a.handle)) {
        // The learned slow goal and fast controls own autonomous movement.
        // Native company combat pursuit must never replace either decision.
        a.target = {};
        a.think_at = stats_.ticks + combat_ai::decision_ticks;
        return;
    }
    if (a.step_target || a.airborne || !actor_supported(a)) {
        // Finish a bounded physical transition before admitting a surface
        // route. Facing, attacks, cooldowns and falling still update normally.
        a.think_at = stats_.ticks + 1;
        return;
    }
    a.think_at = stats_.ticks + 12 + ((a.handle.ref & 0xffffffffU) % 5);
    auto *s = squad(a.squad);
    if (!s)
        return;
    const auto &h = terrain_.space();
    const auto &def = catalog_.units.at(a.base);
    const auto &atk = catalog_.attacks.at(def.attack);
    const double reach = atk.reach(a.values);
    const auto &order = a.tactical_order;
    const bool policy_owned = combat_policy_owns(a);
    const auto *site = s->outpost >= 0 && outposts_[s->outpost].garrison == s->id ? &outposts_[s->outpost] : nullptr;
    if (!site)
        a.duty = {};
    const bool posted = site || (order && (order->leash > 0 || order->hold_position));
    const bool marching = order && order->contact_range > 0 && h.dist(a.position, order->destination) > 6;
    const bool retreating = s->state == ActorState::Retreating && !posted && !marching;
    a.values.morale = std::lerp(a.values.morale,
                                std::clamp(s->morale + a.values.effective(Value::MoraleBias), .15, 1.25), .3);
    a.guard = {};
    a.manual_intent = false;
    const bool can_heal = def.has(Capability::Heal);
    const double detection = s->state == ActorState::Scouting ? 16 : 30;
    const double order_contact = order ? order->contact_limit(h, a.position) : 0.;
    const double contact = order_contact > 0 ? order_contact : std::max(detection, reach + 3);
    const bool taking_cover = a.sneaking && stats_.ticks < a.sneak_cover_until;
    const bool seek_target = combat && !taking_cover && atk.mode != AttackMode::None;
    a.target = seek_target ? nearest_target(a, can_heal, contact) : Handle{};
    if (!a.target && seek_target && atk.hostile_damage > 0)
        a.target = nearest_target(a, false, std::min(reach, contact));
    if (!policy_owned && order && order->leash > 0 && h.dist(a.position, order->destination) > order->leash)
        a.target = {};
    auto *target = entities_.get(a.target);
    if (site && target) {
        const double perimeter = h.dist(target->position, site->building->position);
        const bool on_perimeter = perimeter > site->radius * .7;
        const bool sentry = a.duty.post >= 0 && site->posts[a.duty.post].amenity < 0;
        const bool hold_position = sentry || (a.duty.post < 0 && a.duty.alerted_until <= time() &&
                                              on_perimeter && (a.handle.ref & 1));
        if (perimeter > site->radius || (hold_position && h.dist(a.position, target->position) > reach - .25)) {
            a.target = {};
            target = nullptr;
        }
    }
    if (site && !target && !order && def.has(Capability::Move)) {
        plan_garrison(a, *s, *site);
        return;
    }
    if (site && target && !order && a.duty.post >= 0 &&
        site->posts[a.duty.post].pose.activity == PostActivity::Lookout && h.dist(a.position, target->position) > 6 &&
        h.dist(a.position, site->posts[a.duty.post].approach) > .4) {
        plan_garrison(a, *s, *site);
        return;
    }
    clear_activity(a);
    a.duty.post_yaw.reset();
    const bool support = can_heal && (!target || relation(a.faction, target->faction) == 1);
    if (def.has(Capability::Sneak) && !policy_owned) {
        const bool approaching = target && s->state != ActorState::Retreating &&
                                 h.dist(a.position, target->position) < 18;
        const bool wounded = a.hurt_until > time();
        set_sneak(a, taking_cover || (approaching && !wounded));
    }
    a.state = marching ? ActorState::Advancing : posted ? ActorState::Holding : s->state;
    h3::Vec goal = s->objective;
    Handle pursuit;
    bool move_to_goal = true;
    const bool keep_flanking = !posted && !marching && s->state == ActorState::Flanking && !support &&
                               h.dist(a.position, s->objective) > 5 &&
                               (!target || h.dist(a.position, target->position) > std::min(8., reach));
    if (order && order->hold_position) {
        goal = order->destination;
        move_to_goal = h.dist(a.position, goal) > .45;
    } else if (!policy_owned && target && !support && !posted && !marching && !retreating && a.values.morale < .43 && s->ratio < .88 &&
        h.dist(a.position, target->position) < 12) {
        a.state = ActorState::Retreating;
        goal = terrain_.surface(h.interpolate(a.position, deployment_position(a.faction), .33));
    } else if (!retreating) {
        if (target && !keep_flanking &&
            !(def.radius >= .96 && terrain_.underground(target->position))) {
            const double distance = h.dist(a.position, target->position);
            const double aim_distance = atk.minimum_range > 0 ?
                h.dist(h.ground(a.position), h.ground(target->position)) : distance;
            const double desired = support                         ? reach * .7
                                   : atk.mode == AttackMode::Melee ? reach * .85
                                                                   : reach * .8;
            const double start_range = atk.mode == AttackMode::Melee ? std::max(.65, reach - .22) : reach;
            if (distance <= start_range && aim_distance >= atk.minimum_range &&
                line_of_sight(h.offset(a.position, 0, 1.5, 0), h.offset(target->position, 0, 1, 0))) {
                a.moving = false;
                a.route.clear();
                move_to_goal = false;
                a.state = support                         ? ActorState::Healing
                          : def.has(Capability::Siege)    ? ActorState::Bombarding
                          : atk.mode == AttackMode::Melee ? ActorState::Melee
                                                          : ActorState::Firing;
            } else if (combat_ai_ && target->airborne) {
                // Retain the current approach until native landing resolves.
                goal = a.moving ? a.move_goal : a.position;
                move_to_goal = a.moving;
                a.think_at = std::min(a.think_at, stats_.ticks + 4);
            } else {
                goal = target->position;
                if (!support)
                    pursuit = target->handle;
                if (atk.mode != AttackMode::Melee && distance > desired) {
                    const auto approach = terrain_.surface(
                        h.interpolate(target->position, a.position, std::min(.8, desired / distance)));
                    // Interpolation can land on a legal isolated ridge or in
                    // water. Chase the real supported target in that case;
                    // the next native think stops movement inside cast range.
                    if (connected_ground(terrain_, approach, a.navigation_component))
                        goal = approach;
                }
            }
            if (!support && atk.mode != AttackMode::Melee && aim_distance < std::max(5., atk.minimum_range + .8) &&
                a.weapon.phase == WeaponPhase::Idle) {
                const auto away = h.log(a.position, target->position);
                const auto retreat =
                    h.exp(a.position, away * (-std::max(5., atk.minimum_range + 2 - aim_distance) /
                                               std::max(.01, h.norm(away))));
                // Probe around the projected retreat height so a deck can
                // supply footing over a bank or water below it.
                const auto footing = walking_surface(retreat, retreat, def.radius);
                if (footing || terrain_.legal(retreat)) {
                    goal = footing ? *footing : terrain_.surface(retreat);
                    pursuit = {};
                    move_to_goal = true;
                }
            }
            if (atk.mode == AttackMode::Melee && melee_lane_busy(a, *target, reach)) {
                const auto frame = h.frame(target->position);
                const auto ray = h.log(target->position, a.position);
                const double yaw = std::atan2(h.dot(ray, frame.east), h.dot(ray, frame.north));
                const double side = a.handle.ref % 2 ? 1. : -1.;
                move_to_goal = false;
                for (const double direction : {side, -side}) {
                    const auto offset = h.offset(target->position, direction * 1.85, 0, .95, yaw);
                    const auto flank = walking_surface(offset, a.position, def.radius);
                    if (!flank || !position_clear(*flank, def.radius, a.handle) ||
                        !sees_actor(*flank, target->position))
                        continue;
                    goal = *flank;
                    pursuit = {};
                    a.state = ActorState::Flanking;
                    move_to_goal = true;
                    break;
                }
            }
        } else if (order) {
            goal = order->destination;
            move_to_goal = h.dist(a.position, goal) > .65;
        } else {
            if (s->engagement && s->state != ActorState::Flanking)
                goal = s->raid_keep >= 0 ? fortresses_[s->raid_keep].position : s->center;
            const double d = h.dist(s->center, s->objective);
            if (def.radius >= .96 && terrain_.underground(s->objective)) {
                goal = terrain_.surface(s->objective);
                double closest = std::numeric_limits<double>::infinity();
                for (const auto &passage : terrain_.crypt_passages()) {
                    if (passage.room != CryptRoom::Ramp)
                        continue;
                    const double distance = h.distance_key(s->objective, passage.position);
                    if (distance < closest) {
                        closest = distance;
                        goal = terrain_.surface(h.offset(passage.position, 0, 0, 15, passage.yaw));
                    }
                }
            } else if (s->rally_until) {
                const auto member = std::find(s->members.begin(), s->members.end(), a.handle) - s->members.begin();
                const auto &fort = fortresses_[deployment_site(s->faction)];
                const double gap = std::max(1.65, def.radius * 2 + .25);
                const auto slot = terrain_.surface(h.offset(s->rally_point, (static_cast<int>(member % 3) - 1) * gap,
                                                            0, -static_cast<double>(member / 3) * gap, fort.yaw));
                if (connected_ground(terrain_, slot, a.navigation_component))
                    goal = slot;
            } else if (d > 1 && s->state != ActorState::Scouting && !terrain_.sample(goal).bridge) {
                const auto v = route_bearing(h, s->center, s->objective);
                const auto f = h.frame(s->center);
                const double yaw = std::atan2(h.dot(v, f.east), h.dot(v, f.north));
                const double lateral = (static_cast<int>((a.handle.ref & 0xffffffffU) % 5) - 2) * 1.4;
                const auto anchor = goal;
                goal = terrain_.surface(h.offset(anchor, lateral, 0, def.formation_depth, yaw));
                if (!terrain_.legal(goal))
                    goal = anchor;
            } else if (s->state == ActorState::Scouting && s->patrol_site >= 0 &&
                       !patrol_sites_[s->patrol_site].interior && !terrain_.sample(goal).bridge) {
                // A loose wedge keeps outdoor scouts from using a single
                // exact point. Interior goals retain their actual floor.
                const double lateral = (static_cast<int>((a.handle.ref & 0xffffffffU) % 5) - 2) * 1.25;
                const auto offset = terrain_.surface(h.offset(goal, lateral, 0, def.formation_depth * .25));
                if (connected_ground(terrain_, offset, a.navigation_component))
                    goal = offset;
            }
        }
    }
    if (!target && combat && !marching && !retreating && (!posted || (order && !order->hold_position))) {
        if (const auto heard = investigation(a)) {
            const bool within_post = !posted || (h.dist(a.position, *heard) <= 9. &&
                (policy_owned || h.dist(order->destination, *heard) <= order->leash));
            if (within_post) {
                a.state = ActorState::Searching;
                goal = *heard;
                pursuit = {};
                move_to_goal = h.dist(a.position, goal) > .65;
            }
        }
    } else if (target && a.sneaking && !posted && !retreating && move_to_goal &&
               h.dist(a.position, target->position) > reach + .65) {
        const auto facing = h.frame(target->position, target->yaw);
        const auto toward = h.log(target->position, a.position);
        const double distance = h.norm(toward);
        const double forward = h.dot(toward, facing.north);
        if (forward > -.65 * distance) {
            const double side = h.dot(toward, facing.east) < 0 ? -1. : 1.;
            const bool in_front = forward > .28 * distance;
            const auto detour = h.offset(target->position, side * (in_front ? 6.5 : 3.4), 0,
                                         in_front ? -.8 : -2.2, target->yaw);
            if (const auto support = walking_surface(detour, target->position, def.radius)) {
                goal = *support;
                pursuit = {};
                a.state = ActorState::Flanking;
            }
        }
    }
    if (taking_cover && !posted && !marching && !retreating)
        if (const auto *watcher = inspect(nearest_target(a, false, 13.5))) {
            const auto toward = h.log(a.position, watcher->position);
            const double distance = h.norm(toward);
            if (distance > .01)
                if (const auto cover = walking_surface(h.exp(a.position, toward * (-3.5 / distance)),
                                                       a.position, def.radius)) {
                    goal = *cover;
                    pursuit = {};
                    a.state = ActorState::Retreating;
                    move_to_goal = true;
                }
        }
    if (!site && !order && !retreating && weapon_style(def, atk) == WeaponStyle::Bow &&
        (target || s->state == ActorState::Scouting || s->state == ActorState::Holding)) {
        if (const auto lookout = nearby_lookout(a, *s, target)) {
            goal = *lookout;
            pursuit = {};
            move_to_goal = h.dist(a.position, goal) > .38;
        } else if (target && a.weapon.phase == WeaponPhase::Idle) {
            if (const auto opening = bow_firing_position(*this, a, *target, *s, reach)) {
                goal = *opening;
                pursuit = {};
                move_to_goal = true;
            }
        }
    }
    if (can_heal && !site && !order && !retreating) {
        const auto *enemy = support ? inspect(s->engagement) : target;
        if (!enemy && combat)
            enemy = inspect(nearest_target(a, false, 9));
        if (enemy) {
            const Actor *frontline = nullptr;
            double nearest = std::numeric_limits<double>::infinity();
            for (auto handle : s->members)
                if (const auto *ally = inspect(handle); ally && ally != &a &&
                    catalog_.units.at(ally->base).has(Capability::Melee) && h.dist(a.position, ally->position) < 23) {
                    const double distance = h.dist(enemy->position, ally->position);
                    if (distance < nearest) {
                        frontline = ally;
                        nearest = distance;
                    }
                }
            const double distance = h.dist(a.position, enemy->position);
            const double spacing = frontline ? std::clamp(nearest + 4.5, 7.5, 14.) : 7.5;
            if (distance < spacing - .85 || (move_to_goal && h.dist(goal, enemy->position) < spacing)) {
                const auto anchor = frontline ? frontline->position : a.position;
                const auto away = route_bearing(h, anchor, enemy->position) * -1;
                if (h.norm(away) > .1) {
                    const auto rear = terrain_.surface(h.exp(anchor, h.unit(away) *
                        (frontline ? std::clamp(spacing - nearest, 4.5, 8.) : std::max(2., spacing - distance))));
                    if (connected_ground(terrain_, rear, a.navigation_component)) {
                        goal = rear;
                        pursuit = {};
                        move_to_goal = h.dist(a.position, goal) > .65;
                    }
                }
            }
        }
    }
    if (!def.behavior.empty() && lua_plans_ >= limits::lua_plans_per_tick)
        ++stats_.lua_budget_skips;
    if (!def.behavior.empty() && lua_plans_ < limits::lua_plans_per_tick) {
        ++lua_plans_;
        ++stats_.lua_calls;
        PolicyContext context{
            a.handle.ref, a.values.health(), a.values.effective(Value::MaxHealth), def.ignore_injured, {}};
        context.guard_capability = def.has(Capability::Guard);
        for (auto handle : spatial_.query(a.position, 24, h))
            if (auto *other = entities_.get(handle)) {
                const double distance = h.dist(a.position, other->position);
                const int disposition = relation(a.faction, other->faction);
                if (distance <= 24 && handle != a.handle &&
                    (disposition != -1 || sees_actor(a, *other))) {
                    context.nearby.push_back({handle.ref, distance, other->values.health(),
                                              other->values.effective(Value::MaxHealth),
                                              disposition == 1, disposition == -1,
                                              catalog_.units.at(other->base).has(Capability::Heal)});
                }
            }
        std::sort(context.nearby.begin(), context.nearby.end(), [](auto &x, auto &y) {
            return x.distance < y.distance || (x.distance == y.distance && x.ref < y.ref);
        });
        if (context.nearby.size() > limits::observations)
            context.nearby.resize(limits::observations);
        try {
            auto decision = policies_.at(def.behavior)->plan(context);
            if (decision.intent == PolicyIntent::Guard && def.has(Capability::Guard)) {
                auto handle = entities_.resolve(decision.target);
                if (auto *patient = entities_.get(handle);
                    patient && relation(a.faction, patient->faction) == 1) {
                    a.guard = handle;
                    a.state = ActorState::Guarding;
                    const auto guard = terrain_.surface(h.offset(patient->position, 2.5, 0, 0));
                    if (terrain_.legal(guard)) {
                        goal = guard;
                        pursuit = {};
                        move_to_goal = true;
                    }
                }
            } else if (decision.intent == PolicyIntent::Flank && s->state != ActorState::Retreating) {
                const auto flank =
                    terrain_.surface(h.offset(s->objective, (a.handle.ref % 2 ? 1 : -1) * 7, 0, -2));
                if (terrain_.legal(flank)) {
                    a.state = ActorState::Flanking;
                    goal = flank;
                    pursuit = {};
                    move_to_goal = true;
                }
            } else if (decision.intent == PolicyIntent::Hold) {
                a.moving = false;
                a.route.clear();
                move_to_goal = false;
            }
        } catch (const std::exception &e) {
            ++stats_.lua_errors;
            if (errors_.size() < 16)
                errors_.push_back(def.behavior + ": " + e.what());
        }
    }
    // Only the final validated intent reaches navigation. A successful Lua
    // policy must not pay for a discarded native formation search first.
    if (site && !order && h.dist(goal, site->building->position) > site->radius) {
        goal = site->rally;
        pursuit = {};
    }
    if (move_to_goal)
        queue_route(a, goal, pursuit);
    else {
        a.moving = false;
        cancel_route(a);
    }
}
void World::orient_actor(Actor &a) {
    const bool player = a.controller == Controller::Player;
    const bool mounted_route = !player && a.mount.riding() && a.moving &&
                               !combat_policy_owns(a) && !autonomous_policy(a.handle);
    if (externally_controlled(a.handle) && !a.facing_requested && !mounted_route) return;
    if (!player && (!ai || !a.ai))
        return;
    const auto &h = terrain_.space();
    const auto *target = inspect(a.target);
    const bool policy_aims = combat_policy_owns(a) || externally_controlled(a.handle);
    double desired = a.yaw;
    std::optional<h3::Vec> toward;
    if (mounted_route) {
        // A routed rider follows the next physical leg, including a passing
        // detour. A look request at the distant objective can point across
        // that leg and otherwise make the mount travel sideways for its length.
        if (a.step_target)
            toward = *a.step_target;
        else if (a.traffic_until > stats_.ticks && h.dist(a.position, a.traffic_goal) > .26)
            toward = a.traffic_goal;
        else
            toward = a.waypoint < a.route.size() ? nav_point(a, a.route[a.waypoint]) : a.move_goal;
    } else if (!player && autonomous_policy(a.handle) && !a.combat_look)
        desired = a.yaw;
    else if (!player && a.combat_look)
        desired = a.combat_look->yaw;
    else if ((player || externally_controlled(a.handle)) && a.facing_requested)
        desired = a.facing_yaw;
    else if (a.weapon.phase != WeaponPhase::Idle)
        desired = a.weapon.yaw;
    else if (target && !policy_aims && (!target->sneaking || sees_actor(a, *target)))
        toward = target->position;
    else if (a.activity && a.activity->phase != ActivityPhase::Approach)
        desired = h.transport_yaw(a.activity->pose.position, a.position, a.activity->pose.yaw);
    else if (a.duty.post_yaw)
        desired = *a.duty.post_yaw;
    else if (!a.moving && a.duty.alerted_until > time() && h.valid(a.duty.alert_point))
        toward = a.duty.alert_point;
    else if (a.moving && a.guard_raise < .2 && (!policy_aims || !target || relation(a.faction, target->faction) != -1))
        toward = a.waypoint < a.route.size() ? nav_point(a, a.route[a.waypoint]) : a.move_goal;
    else if (a.tactical_order && a.tactical_order->look_at)
        toward = a.tactical_order->look_at;
    if (toward) {
        const auto frame = h.frame(a.position);
        const auto ray = h.log(a.position, *toward);
        const double east = h.dot(ray, frame.east), north = h.dot(ray, frame.north);
        if (std::hypot(east, north) > .08)
            desired = std::atan2(east, north);
    }
    const bool holding = a.guard_raise > .15 || (player && input_.secondary && !input_.cancelled);
    const double turn = (holding ? shield_turn_speed : actor_turn_speed) * limits::step;
    const double delta = std::remainder(desired - a.yaw, 2 * std::numbers::pi);
    if (!player && a.combat_look && a.combat_look->rate_controlled) {
        const double pitch = a.combat_look->pitch - a.facing_pitch;
        const double magnitude = std::hypot(delta, pitch);
        const double fraction = magnitude > turn ? turn / magnitude : 1.;
        a.yaw = std::remainder(a.yaw + delta * fraction, 2 * std::numbers::pi);
        a.facing_pitch += pitch * fraction;
    } else {
        a.yaw = std::remainder(a.yaw + std::clamp(delta, -turn, turn), 2 * std::numbers::pi);
    }
}

void World::move(Actor &a, bool local_policy_step) {
    ScopedNativeTiming timer(stats_.cpu.movement);
    a.values.velocity = 0;
    a.velocity_tangent = {};
    if (a.moving || a.airborne)
        a.duty.post_yaw.reset();
    if (a.activity && (a.airborne || (a.moving && a.activity->phase != ActivityPhase::Approach)))
        clear_activity(a);
    if (a.handle == possessed_ && player_noclip()) {
        move_noclip(a);
        return;
    }
    const auto &h = terrain_.space();
    const auto radius = catalog_.units.at(a.base).radius;
    if (a.step_target) {
        const auto target = *a.step_target;
        const double posture = a.sneaking && !a.camouflage_until ? combat_number(catalog_, "stealth.speed", .75) :
                               a.aegis && a.aegis->until > time() ? .50 : 1.;
        const double budget = a.movement_speed() * limits::step * posture;
        const double distance = h.dist(a.position, target);
        if (!supported(target, radius) || !static_clear(target, radius) || distance > .45 || budget <= 0) {
            a.step_target.reset();
            a.stair_stall = 0;
            a.step_backtrack = false;
        } else {
            const auto previous = a.position;
            const auto next =
                distance > budget ? h.exp(previous, h.log(previous, target) * (budget / distance)) : target;
            auto safe = previous;
            const int samples = std::max(1, static_cast<int>(std::ceil(std::min(distance, budget) / .10)));
            bool completed = true;
            for (int sample = 1; sample <= samples; ++sample) {
                const auto point = sample == samples
                                       ? next
                                       : h.interpolate(previous, next, static_cast<double>(sample) / samples);
                bool clear = static_clear(point, radius);
                for (auto handle : spatial_.query(point, radius + 4.45, h))
                    if (handle != a.handle)
                        if (const auto *other = inspect(handle); other && other->solid_body) {
                            const double r = catalog_.units.at(other->base).radius;
                            clear &= !bodies_overlap(h, point, radius + .01, std::max(1.9, radius * 2),
                                                     other->position, r, std::max(1.9, r * 2));
                        }
                if (!clear) {
                    completed = false;
                    break;
                }
                safe = point;
            }
            if (h.dist(previous, safe) > 1e-7) {
                if (h.spherical())
                    a.yaw = h.transport_yaw(previous, safe, a.yaw);
                a.position = safe;
                a.support_known = false;
                a.values.velocity = h.dist(previous, safe) / limits::step;
                if (a.values.velocity >= .015)
                    a.stair_stall = 0;
                a.velocity_tangent = h.transport(previous, safe, h.log(previous, safe)) * (1 / limits::step);
                a.walk += h.dist(previous, safe) * 2.2;
            }
            if (completed && distance <= budget) {
                a.position = target;
                remember_support(a, true);
                a.step_target.reset();
                a.stair_stall = 0;
                a.step_backtrack = false;
            } else if (a.values.velocity < .015 && ++a.stair_stall >= 12) {
                // A queue may momentarily occupy the tread, but a landing
                // that stays occupied must not lock this actor to its riser.
                // Reverse toward the last supported footing using the same
                // swept per-tick budget, or let gravity own the unsupported pose.
                if (!a.step_backtrack && h.valid(a.step_origin) &&
                    h.dist(a.position, a.step_origin) <= .45 && supported(a.step_origin, radius) &&
                    static_clear(a.step_origin, radius)) {
                    a.step_target = a.step_origin;
                    a.step_backtrack = true;
                    ++stats_.stair_recoveries;
                } else {
                    a.step_target.reset();
                    a.step_backtrack = false;
                }
                a.support_known = false;
                a.stair_stall = 0;
            }
            // A temporary body queue must not discard an otherwise valid
            // raised target while the feet are still outside its footprint.
            return;
        }
    }
    if (advance_swimming(a)) {
        // Water resolves its own swept motion and returns before ground
        // traffic handling below. A route can stay geometrically valid
        // while a body or bank blocks every stroke. Report the lost leg
        // through ordinary path feedback so a pilot can steer locally.
        if (a.controller == Controller::SquadAI && !a.manual_intent) {
            const bool following = !local_policy_step && a.moving && a.path_request &&
                !a.path_failed && !a.awaiting_route && !a.route_queued &&
                h.dist(*a.path_request, a.move_goal) <= .4 && h.dist(a.position, a.move_goal) > .35 &&
                a.values.effective(Value::MoveSpeed) > 0 && !a.action_disabled(time());
            if (!following || a.values.velocity > .01) {
                a.blocked_at = 0;
            } else if (!a.blocked_at) {
                a.blocked_at = stats_.ticks;
            } else if (stats_.ticks - a.blocked_at >= 18) {
                a.route.clear();
                a.waypoint = 0;
                a.path_failed = true;
                a.path_at = stats_.ticks;
                a.moving = false;
                a.blocked_at = a.traffic_until = 0;
                a.think_at = std::min(a.think_at, stats_.ticks + 1);
            }
        }
        a.sprinting = false;
        return;
    }
    if (advance_airborne(a) || !a.moving) {
        a.sprinting = false;
        return;
    }
    auto goal = a.move_goal;
    if (!a.route.empty()) {
        while (a.waypoint < a.route.size() && h.dist(a.position, nav_point(a, a.route[a.waypoint])) < .22)
            ++a.waypoint;
        if (a.waypoint < a.route.size()) {
            goal = nav_point(a, a.route[a.waypoint]);
            if (a.controller == Controller::SquadAI && steering_check_budget_ && a.waypoint + 1 < a.route.size() &&
                (stats_.ticks + (a.handle.ref & 0xffffffffU)) % 19 == 0 && h.dist(a.position, goal) < 1.55) {
                const auto next = nav_point(a, a.route[a.waypoint + 1]);
                if (h.dist(a.position, next) < 5.) {
                    --steering_check_budget_;
                    if (static_segment(a.position, next, radius)) {
                        goal = next;
                        ++a.waypoint;
                    }
                }
            }
        } else
            a.route.clear();
    }
    const auto path_goal = goal;
    if (!local_policy_step) {
        if (a.traffic_until > stats_.ticks && h.dist(a.position, a.traffic_goal) > .26)
            goal = a.traffic_goal;
        else
            a.traffic_until = 0;
    }
    const double remaining = h.dist(a.position, goal);
    if (remaining < .12) {
        a.moving = false;
        a.sprinting = false;
        return;
    }
    const auto &definition = catalog_.units.at(a.base);
    const bool stepping_into_thrust = a.weapon.phase == WeaponPhase::Blade && a.weapon.thrust && !a.weapon.sneak_attack &&
                                    a.weapon.elapsed < thrust_windup;
    const auto frame = h.frame(a.position);
    const auto direction = h.log(a.position, goal);
    const double signed_forward =
        h.dot(direction, h.frame(a.position, a.yaw).north) / std::max(.001, h.norm(direction));
    const bool requested_sprint = a.sprinting;
    double magnitude = 1.;
    if (a.controller == Controller::Player && a.facing_requested && !a.manual_intent && !stepping_into_thrust) {
        magnitude = std::min(1.0, std::hypot(input_.east, input_.north));
    }
    if (autonomous_policy(a.handle))
        magnitude = std::min(1., std::hypot(a.autonomous_motion[0], a.autonomous_motion[1]));
    double speed = ground_propulsion(a, signed_forward, requested_sprint, magnitude);
    a.sprinting = requested_sprint && signed_forward >= -.15 && speed > 0 &&
        ground_propulsion(a, signed_forward, true, magnitude) > ground_propulsion(a, signed_forward, false, magnitude);
    if (speed == 0)
        return;
    const auto nearby = spatial_.query(a.position, definition.radius + speed * limits::step + 6.1, h);
    struct NearbyBody {
        h3::Vec position;
        double radius, height;
    };
    std::vector<NearbyBody> bodies;
    bodies.reserve(nearby.size());
    // This serial movement call cannot move or destroy another actor. Retain
    // only its already-live physical snapshot for the several candidate sweeps;
    // the next actor call gathers fresh positions after this one commits.
    for (auto handle : nearby)
        if (handle != a.handle)
            if (const auto *other = inspect(handle); other && other->solid_body && other->attached_to!=a.handle && a.attached_to!=other->handle) {
                const double r = catalog_.units.at(other->base).radius;
                bodies.push_back({other->position, r, std::max(1.9, r * 2)});
            }
    auto clear = [&](h3::Vec position, bool static_verified = false) {
        if (!static_verified && !static_clear(position, definition.radius))
            return false;
        ScopedNativeTiming timer(stats_.cpu.body_collision);
        for (const auto &other : bodies) {
            ++stats_.cpu.body_pairs;
            if (bodies_overlap(h, position, definition.radius + .01, std::max(1.9, definition.radius * 2),
                               other.position, other.radius, other.height))
                return false;
        }
        return true;
    };
    const bool allow_steep_descent = (a.controller == Controller::Player && !a.manual_intent) || autonomous_policy(a.handle);
    auto sweep = [&](h3::Vec destination) {
        auto result =
            advance_surface(a.position, destination, std::min(remaining, speed * limits::step), radius,
                            allow_steep_descent);
        if (!result.support_verified && result.point.t == a.position.t && result.point.x == a.position.x &&
            result.point.y == a.position.y && result.point.z == a.position.z)
            result.support_verified = actor_supported(a);
        const int steps = std::max(1, static_cast<int>(std::ceil(result.travelled / .10)));
        const bool rising = !result.support_verified && !supported(result.point, radius);
        h3::Vec safe = a.position;
        for (int step = 1; step <= steps; ++step) {
            const double fraction = static_cast<double>(step) / steps;
            bool static_verified = false;
            std::optional<h3::Vec> support;
            if (rising)
                support = h.interpolate(a.position, result.point, fraction);
            else {
                const auto desired = h.interpolate(h.ground(a.position), h.ground(result.point), fraction);
                support = result.terrain_path_verified
                              ? std::optional<h3::Vec>{terrain_.surface(desired)}
                              : walking_surface(desired, safe, radius, &static_verified, nullptr, allow_steep_descent);
            }
            if (!support || !clear(*support, static_verified))
                break;
            safe = *support;
        }
        if (rising && result.transition_target && h.dist(safe, *result.transition_target) > .45)
            return SurfaceMove{a.position, 0, actor_supported(a), false};
        return SurfaceMove{safe,
                           result.travelled *
                               (h.dist(a.position, result.point) > .000001
                                    ? h.dist(a.position, safe) / h.dist(a.position, result.point)
                                    : 0),
                           !rising, result.terrain_path_verified,
                           rising ? result.transition_target : std::optional<h3::Vec>{}};
    };
    auto result = sweep(goal);
    const double step_budget = std::min(remaining, speed * limits::step);
    bool stepped_off = false;
    if (allow_steep_descent && result.travelled < step_budget * .25)
        if (const auto end = ledge_step(a.position, goal, step_budget)) {
            const double distance = h.dist(a.position, *end);
            const int samples = std::max(1, static_cast<int>(std::ceil(distance / .06)));
            stepped_off = distance > 1e-7;
            for (int sample = 1; stepped_off && sample <= samples; ++sample) {
                const auto base = h.interpolate(h.ground(a.position), h.ground(*end),
                                                static_cast<double>(sample) / samples);
                const auto point = h.lift(base, h.height(a.position));
                stepped_off = static_clear(point, radius, -1, {}, nullptr, false) && clear(point, true);
            }
            if (stepped_off)
                result = {*end, distance};
        }
    if (!stepped_off && result.travelled < speed * limits::step * .25 && h.norm(direction) > .001) {
        const double x = h.dot(direction, frame.east), z = h.dot(direction, frame.north);
        const bool player = a.controller == Controller::Player || autonomous_policy(a.handle);
        const std::array<double, 4> turns = player ? std::array{.65, -.65, 1.05, -1.05}
                                                   : std::array{-.56, .56, -1.07, 1.07};
        for (double turn : turns) {
            const auto side = h.offset(a.position, x * std::cos(turn) + z * std::sin(turn), 0,
                                       z * std::cos(turn) - x * std::sin(turn));
            const auto slide = sweep(side);
            if (slide.travelled > result.travelled)
                result = slide;
            if (!player && result.travelled >= step_budget - std::max(1e-6, step_budget * 1e-5))
                break;
        }
        if (player && result.travelled < step_budget * .12 &&
            std::abs(h.height(a.position) - terrain_.height(a.position)) > .29)
            for (const double turn : {1.39, -1.39}) {
                const auto side = h.offset(a.position, x * std::cos(turn) + z * std::sin(turn), 0,
                                           z * std::cos(turn) - x * std::sin(turn));
                const auto slide = sweep(side);
                if (slide.travelled > result.travelled)
                    result = slide;
            }
        // Near-contact queues cannot separate with a forward component: every
        // shallow detour still enters the other capsule. Let AI first yield
        // sideways or backward, then resume its normal forward choices.
        // A pure FollowRoute delegates the same physical passage as a
        // squad route. Keep an autonomous stick command (including a
        // mixed route and stick) under the pilot's direct control.
        if (a.controller == Controller::SquadAI && (!local_policy_step || !autonomous_policy(a.handle)) &&
            result.travelled < speed * limits::step * .25)
            for (double turn :
                 {-1.5707963267948966, 1.5707963267948966, -2.0943951023931953, 2.0943951023931953}) {
                const auto side = h.offset(a.position, x * std::cos(turn) + z * std::sin(turn), 0,
                                           z * std::cos(turn) - x * std::sin(turn));
                const auto slide = sweep(side);
                if (slide.travelled > result.travelled)
                    result = slide;
                if (result.travelled >= speed * limits::step * .75)
                    break;
            }
    }
    const auto previous = a.position;
    const bool forward_progress = result.travelled > 1e-7 &&
                                  remaining - h.dist(result.point, goal) > step_budget * .28;
    if (result.travelled > 1e-7) {
        if (forward_progress)
            a.blocked_at = 0;
        const auto facing = h.transport(previous, result.point, h.frame(previous, a.yaw).north);
        const auto nextframe = h.frame(result.point);
        a.yaw = std::atan2(h.dot(facing, nextframe.east), h.dot(facing, nextframe.north));
        const auto to = h.transport(previous, result.point, h.log(previous, result.point));
        a.position = result.point;
        if (stepped_off) {
            a.airborne = a.stepping_off = true;
            a.support_known = false;
            a.sprinting = false;
            a.vertical_speed = 0;
            a.air_velocity = to * (1 / limits::step);
        } else if (result.support_verified)
            remember_support(a, true);
        else if (!actor_supported(a)) {
            a.step_origin = previous;
            a.step_backtrack = false;
            if (result.transition_target) {
                a.step_target = result.transition_target;
            } else {
                double nearest = .45;
                for (const auto point : support_points(a.position))
                    if (h.height(point) > h.height(a.position) && h.dist(point, a.position) < nearest) {
                        nearest = h.dist(point, a.position);
                        a.step_target = point;
                    }
            }
        }
        a.walk += result.travelled * 2.2 * (signed_forward < -.15 ? -1 : 1);
        a.values.velocity = result.travelled / limits::step;
        a.velocity_tangent = to * (1 / limits::step);
    } else {
        a.sprinting = false;
        if (a.controller != Controller::SquadAI)
            a.think_at = 0;
    }
    if (!forward_progress && a.controller == Controller::SquadAI && !a.step_target && !local_policy_step) {
        if (!a.blocked_at)
            a.blocked_at = stats_.ticks;
        else if (stats_.ticks - a.blocked_at >= 18 && !a.traffic_until && steering_check_budget_) {
            a.blocked_at = stats_.ticks;
            --steering_check_budget_;
            if (!static_segment(a.position, path_goal, radius)) {
                a.route.clear();
                a.path_request.reset();
                a.path_at = 0;
                a.think_at = std::min(a.think_at, stats_.ticks + 1);
            } else if (!bodies.empty() && remaining > 1.6) {
                // Find a short passing place and commit long enough to get
                // around the same body instead of alternating every tick.
                const auto f = h.frame(a.position);
                const auto ray = h.log(a.position, path_goal);
                const auto yaw = std::atan2(h.dot(ray, f.east), h.dot(ray, f.north));
                const double lateral = std::max(1.8, radius * 2.4);
                for (const double side : {-1., 1.}) {
                    const auto p = h.offset(a.position, side * lateral, 0, 1.05, yaw);
                    const auto corner = walking_surface(p, a.position, radius);
                    if (!steering_check_budget_)
                        break;
                    if (!corner || !position_clear(*corner, radius, a.handle))
                        continue;
                    --steering_check_budget_;
                    if (static_segment(a.position, *corner, radius)) {
                        a.traffic_goal = *corner;
                        a.traffic_until = stats_.ticks + 26 + ((a.handle.ref & 0xffffffffU) % 7);
                        ++stats_.traffic_detours;
                        break;
                    }
                }
            }
        }
    }
}
} // namespace curved
