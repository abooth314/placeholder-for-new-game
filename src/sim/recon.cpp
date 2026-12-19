#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace curved {
void World::create_patrol_sites() {
    if (terrain_.recipe().generate_scenery && terrain_.recipe().area_scale <= 1 && outposts_.empty())
        return;
    const auto &h = terrain_.space();
    const int network = terrain_.component(terrain_.homes()[0]);
    auto add = [&](h3::Vec p, bool interior = false) {
        const auto &node = terrain_.nodes()[terrain_.nearest(p, network)];
        if (!terrain_.legal(p) || !terrain_.segment_legal(p, node.point))
            p = node.point;
        // Patrol orders are destinations on the real terrain or an authored
        // floor. Each actor still admits a route for its own body radius.
        if (h.dist(p, node.point) <= 4 && supported(p, .6) && static_clear(p, .6) &&
            std::none_of(patrol_sites_.begin(), patrol_sites_.end(),
                         [&](const auto &site) { return h.dist(p, site.point) < 3; }))
            patrol_sites_.push_back({p, network, interior});
    };
    for (const auto &object : objects_)
        if (object.base == "core:frontier_hall" || object.base == "core:caravan_lodge") {
            add(h.offset(object.position, 0, .12, 0, object.yaw), true);
            add(terrain_.surface(h.offset(object.position, 0, 0, 14 * object.scale, object.yaw)));
            add(terrain_.surface(h.offset(object.position, 0, 0, -14 * object.scale, object.yaw)));
        }
    if (terrain_.recipe().crypt) {
        for (const auto p : {terrain_.crypt_floor(), terrain_.crypt_remote_floor()})
            if (supported(p, .58) && static_clear(p, .58))
                patrol_sites_.push_back({p, network, true, true});
    }
    for (int river = 0; river < terrain_.recipe().rivers; ++river) {
        const double u = (river - (terrain_.recipe().rivers - 1) * .5) * terrain_.river_spacing();
        for (const double v : terrain_.crossings())
            for (const double side : {-5.5, 5.5})
                add(terrain_.surface(h.from_fermi(u + side * terrain_.feature_scale(), v)));
    }
    const int spokes = 3 * static_cast<int>(faction_count());
    for (const double band : {.30, .43, .56, .69, .81, .91})
        for (int spoke = 0; spoke < spokes; ++spoke) {
            const double yaw = terrain_.home_angle(0) + (spoke + band) * 2 * std::numbers::pi / spokes;
            add(terrain_.surface(h.point(terrain_.playable_radius() * band, yaw)));
        }
}

bool World::plan_patrol(Squad &s) {
    const auto &h = terrain_.space();
    if (s.patrol_site >= 0) {
        const auto &site = patrol_sites_[s.patrol_site];
        const double d = h.dist(s.center, site.point);
        unsigned available = 0, nearby = 0;
        for (const auto member : s.members)
            if (const auto *a = inspect(member); a && a->ai && a->controller == Controller::SquadAI) {
                ++available;
                nearby += h.dist(a->position, site.point) < (site.interior ? 3 : 6) &&
                          (!site.passage || terrain_.underground(a->position));
            }
        if (nearby < std::max(1U, available / 3)) {
            if (d + 2.5 < s.patrol_best) {
                s.patrol_best = d;
                s.patrol_deadline = stats_.ticks + 450;
            }
            if (stats_.ticks < s.patrol_deadline) {
                s.state = ActorState::Scouting;
                follow_company_route(s, site);
                return true;
            }
        } else {
            ++s.patrol_visits;
            ++stats_.scouting_arrivals;
            if (h.dist(h3::origin(), h.ground(site.point)) > terrain_.recipe().radius * terrain_.feature_scale()) {
                s.seen_frontier = true;
                ++stats_.frontier_arrivals;
            }
        }
        s.recent_sites[s.next_recent_site++ % s.recent_sites.size()] = s.patrol_site;
        s.patrol_site = -1;
        s.patrol_route.clear();
    }
    const auto center = h.ground(s.center);
    const double radial = h.dist(h3::origin(), center), angle = std::atan2(center.z, center.x);
    const double direction = (s.id + s.assignment) % 2 == 0 ? 1 : -1;
    const int network = terrain_.component(deployment_node(s.faction));
    const bool light_company = std::any_of(s.members.begin(), s.members.end(), [&](Handle member) {
        const auto *a = inspect(member);
        return a && a->ai && a->controller == Controller::SquadAI && catalog_.units.at(a->base).radius < .96;
    });
    double best = std::numeric_limits<double>::infinity();
    for (int i = 0; i < static_cast<int>(patrol_sites_.size()); ++i) {
        const auto &site = patrol_sites_[i];
        if (site.component != network || (site.passage && !light_company) ||
            std::find(s.recent_sites.begin(), s.recent_sites.end(), i) != s.recent_sites.end())
            continue;
        const double d = h.dist(s.center, site.point);
        if (d < 8 || d > 48)
            continue;
        const double site_radial = h.dist(h3::origin(), h.ground(site.point));
        const double advance = direction * std::remainder(std::atan2(site.point.z, site.point.x) - angle,
                                                           2 * std::numbers::pi);
        double score = std::abs(d - 20) * .9 + std::max(0., d - 34) + (advance < -.04 ? 8 : 0);
        if (!s.seen_frontier && (s.assignment == 1 || s.patrol_visits < 2))
            score -= std::clamp(site_radial - radial, -27., 27.) * .88;
        else
            score -= std::min(8., std::max(0., advance) * 22);
        if (site.interior && d < 34)
            score -= 12;
        if (site.passage && d < 37)
            score -= 9;
        for (const auto &other : squads_)
            if (other.id != s.id && other.patrol_site == i)
                score += 27;
        if (score < best) {
            best = score;
            s.patrol_site = i;
        }
    }
    if (s.patrol_site < 0)
        return false;
    s.state = ActorState::Scouting;
    const auto &site = patrol_sites_[s.patrol_site];
    s.patrol_best = h.dist(s.center, site.point);
    s.patrol_deadline = stats_.ticks + 450;
    ++stats_.scouting_orders;
    follow_company_route(s, site);
    return true;
}

void World::follow_company_route(Squad &s, const PatrolSite &site, bool raid) {
    const auto &h = terrain_.space();
    if (site.passage && h.dist(s.center, site.point) < 36) {
        s.objective = site.point;
        return;
    }
    // The company shares its coarse terrain route. Native actor searches
    // handle the short legs and exact geometry (including doorways/floors).
    auto &route = raid ? s.raid_route : s.patrol_route;
    auto &waypoint_index = raid ? s.raid_waypoint : s.patrol_waypoint;
    if (route.empty()) {
        if (h.dist(s.center, site.point) < 14 && terrain_.segment_legal(s.center, site.point)) {
            s.objective = site.point;
            return;
        }
        if (patrol_route_budget_ == 0) {
            s.objective = s.center;
            s.plan_due = true;
            return;
        }
        --patrol_route_budget_;
        route = terrain_.path(terrain_.nearest(s.center, site.component), terrain_.nearest(site.point, site.component));
        waypoint_index = 0;
    }
    const auto &nodes = terrain_.nodes();
    auto waypoint = [&](std::size_t i) { return nodes[route[i]].point; };
    if (route.empty()) {
        s.objective = site.point;
        return;
    }
    auto lead = s.center;
    for (const auto member : s.members)
        if (const auto *a = inspect(member); a && a->ai && a->controller == Controller::SquadAI &&
            !a->airborne && h.dist(a->position, s.center) < 13 &&
            h.dist(a->position, waypoint(waypoint_index)) < h.dist(lead, waypoint(waypoint_index)))
            lead = a->position;
    if (h.dist(lead, waypoint(waypoint_index)) < 2 && waypoint_index + 1 < route.size())
        ++waypoint_index;
    if (h.dist(lead, waypoint(waypoint_index)) < 5.8) {
        while (waypoint_index + 1 < route.size()) {
            const auto next = waypoint(waypoint_index + 1);
            if (h.dist(lead, next) > 10 || !terrain_.segment_legal(lead, next))
                break;
            ++waypoint_index;
        }
    }
    s.objective = waypoint_index + 1 >= route.size() ? site.point : waypoint(waypoint_index);
}

std::optional<h3::Vec> World::flank_objective(const Squad &s, h3::Vec threat) const {
    const auto &h = terrain_.space();
    const auto a = h.fermi(s.center), b = h.fermi(threat);
    const double direction = (s.id + s.assignment) % 2 == 0 ? 1 : -1;
    auto clear_goal = [&](h3::Vec p) {
        return terrain_.legal(p) && supported(p, .6) && static_clear(p, .6);
    };
    for (int river = 0; river < terrain_.recipe().rivers; ++river) {
        const double u = (river - (terrain_.recipe().rivers - 1) * .5) * 20;
        if ((a[0] - u) * (b[0] - u) >= 0)
            continue;
        const double lane = std::lerp(a[1], b[1], (u - a[0]) / (b[0] - a[0]));
        std::optional<h3::Vec> best;
        double score = 66;
        for (const double crossing : terrain_.crossings()) {
            if (std::abs(crossing - lane) < 8)
                continue;
            const auto exit = terrain_.surface(h.from_fermi(u + std::copysign(5.5, b[0] - u), crossing));
            const double cost = h.dist(s.center, exit) + .25 * h.dist(exit, threat) +
                                ((crossing - lane) * direction < 0 ? 11 : 0);
            if (cost < score && clear_goal(exit)) {
                score = cost;
                best = exit;
            }
        }
        if (best)
            return best;
        break;
    }
    const auto frame = h.frame(threat);
    const auto facing = h.spherical() && h.dot(threat, s.center) < -1 + 1e-12 ? frame.north : h.log(threat, s.center);
    const double yaw = std::atan2(h.dot(facing, frame.east), h.dot(facing, frame.north));
    for (const double offset : {12.0 * direction, -12.0 * direction, 7.0 * direction}) {
        const auto p = terrain_.surface(h.offset(threat, offset, 0, 3.5, yaw));
        if (clear_goal(p))
            return p;
    }
    return {};
}
} // namespace curved
