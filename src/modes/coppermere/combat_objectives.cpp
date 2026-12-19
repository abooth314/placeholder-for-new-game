#include "modes/coppermere/match.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace curved::coppermere {
double Match::relief_distance(h3::Vec from, std::size_t site) {
    const auto &terrain = field_.terrain;
    const auto &space = terrain.space();
    auto &distance = relief_distances_[site];
    const auto &nodes = terrain.nodes();
    if (distance.empty()) {
        distance.assign(nodes.size(), std::numeric_limits<double>::infinity());
        const auto flag = field_.objectives[site].flag;
        const int goal = terrain.nearest(flag);
        using Entry = std::pair<double, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> search;
        distance[goal] = space.dist(nodes[goal].point, flag);
        search.emplace(distance[goal], goal);
        while (!search.empty()) {
            const auto [length, node] = search.top();
            search.pop();
            if (length > distance[node])
                continue;
            for (const auto &edge : nodes[node].edges) {
                const double next = length + edge.length;
                if (next < distance[edge.node]) {
                    distance[edge.node] = next;
                    search.emplace(next, edge.node);
                }
            }
        }
    }
    const int start = terrain.nearest(from);
    return distance[start] + space.dist(from, nodes[start].point);
}

void Match::plan_combat_relief(std::size_t team) {
    const auto &space = field_.terrain.space();
    auto &roster = rosters_[team];
    struct Threat {
        unsigned count = 0, demand = 0;
        double deadline = 0, age = 0;
        bool contested = false;
    };
    std::array<Threat, site_count> threats{};
    for (std::size_t site = 0; site < site_count; ++site) {
        const auto &control = rules_.sites()[site];
        auto &threat = threats[site];
        threat.count = incoming(int(team), site);
        threat.contested = control.owner == int(team) && control.attacker >= 0 && control.capture_at > now();
        if (threat.count) {
            const auto &warning = warnings_[team][site];
            Tick latest = warning.expires > now() ? warning.last_seen : 0;
            for (const auto &signal : world_.chat_signals(int(team)))
                if (signal.site == chat_objectives[site] && signal.expires > now() &&
                    (signal.kind == ChatKind::Incoming || signal.kind == ChatKind::Threat))
                    latest = std::max(latest, signal.tick);
            threat.age = (now() - latest) * limits::step;
            threat.deadline = 27. - threat.age;
            threat.demand = std::clamp(threat.count + 1, 2U, 6U);
        }
        if (threat.contested) {
            threat.deadline = (control.capture_at - now()) * limits::step - channel_time * limits::step;
            threat.demand = std::clamp(threat.count + 2, 3U, 6U);
        }
    }

    std::array<unsigned, site_count> guards{}, healers{}, present{}, responding{}, arrivals{};
    std::array<const Actor *, roster_size> bodies{};
    std::array<bool, roster_size> arrived_now{};
    unsigned committed = 0;
    for (unsigned i = 0; i < roster.size(); ++i) {
        auto &entry = roster[i];
        const auto *actor = bodies[i] = world_.inspect(entry.body);
        const bool available = actor && actor->ai && actor->controller != Controller::Player;
        if (entry.relief_site) {
            const auto site = *entry.relief_site;
            const bool arrived = actor && space.dist(actor->position, field_.objectives[site].flag) <= 24.;
            const bool failed = !arrived && actor && actor->path_failed && actor->path_request &&
                                space.dist(*actor->path_request, field_.objectives[site].flag) < 18.;
            if (!actor || !can_defend(team, site) || failed || (!arrived && now() > entry.relief_arrive_by) ||
                (!available && !entry.channel) || (now() >= entry.relief_until && !threats[site].demand)) {
                if (!actor || failed || (!arrived && now() > entry.relief_arrive_by))
                    world_.reward_objective(entry.relief_credit, -.65f);
                entry.relief_site.reset();
                entry.relief_credit = {};
            } else {
                if (arrived && !entry.relief_arrived) {
                    entry.relief_arrived = arrived_now[i] = true;
                    ++arrivals[site];
                    entry.relief_until = std::max(entry.relief_until, now() + seconds(6));
                }
                ++committed;
                responding[site] += !arrived;
            }
        }
        if (!actor)
            continue;
        for (std::size_t site = 0; site < site_count; ++site)
            if ((!entry.relief_site || *entry.relief_site == site) &&
                space.dist(actor->position, field_.objectives[site].flag) <= 26.)
                ++present[site];
        const auto *chat = world_.chat_assignment(entry.body);
        const bool staying = !chat || chat->response.empty() || chat->destination == chat_objectives[entry.order];
        if (!entry.relief_site && staying && can_defend(team, entry.order) &&
            space.dist(actor->position, field_.objectives[entry.order].flag) <= 35.) {
            ++guards[entry.order];
            healers[entry.order] += world_.catalog().units.at(actor->base).has(Capability::Heal);
        }
    }

    std::array<unsigned, site_count> arrival_slots{};
    for (std::size_t site = 0; site < site_count; ++site) {
        const unsigned previous = present[site] - arrivals[site];
        if (threats[site].demand > previous)
            arrival_slots[site] = threats[site].demand - previous;
    }
    for (std::size_t i = 0; i < roster.size(); ++i) {
        if (!arrived_now[i])
            continue;
        const auto &entry = roster[i];
        auto &slots = arrival_slots[*entry.relief_site];
        if (slots > 0) {
            --slots;
            world_.reward_objective(entry.relief_credit, .20f);
        }
    }

    for (unsigned i = 0; i < roster.size(); ++i) {
        auto &entry = roster[i];
        const auto *actor = bodies[i];
        const auto *chat = world_.chat_assignment(entry.body);
        CombatRotation best;
        double priority = -std::numeric_limits<double>::infinity();
        if (actor && actor->ai && actor->controller != Controller::Player && !entry.relief_site && !entry.channel &&
            !actor->airborne && actor->hurt_until <= world_.time() && committed < 6 &&
            !(actor->target && world_.inspect(actor->target)) &&
            (actor->weapon.phase == WeaponPhase::Idle || actor->weapon.phase == WeaponPhase::Recover) &&
            !(chat && !chat->response.empty())) {
            const auto &unit = world_.catalog().units.at(actor->base);
            const bool healer = unit.has(Capability::Heal);
            const auto &home = threats[entry.order];
            const bool at_post = can_defend(team, entry.order) &&
                space.dist(actor->position, field_.objectives[entry.order].flag) <= 35.;
            const bool needed = at_post && (guards[entry.order] <= 2 || home.contested || home.count ||
                                (healer && healers[entry.order] <= 1 && guards[entry.order] <= 3));
            if (!needed) {
                for (std::size_t site = 0; site < site_count; ++site) {
                    const auto &threat = threats[site];
                    const unsigned coverage = present[site] + responding[site];
                    if (site == entry.order || !threat.demand || coverage >= threat.demand || threat.deadline <= 0.)
                        continue;
                    const auto flag = field_.objectives[site].flag;
                    const double speed = std::max(.5, actor->values.effective(Value::MoveSpeed));
                    if (space.dist(actor->position, flag) > (threat.deadline + 1.) * speed)
                        continue;
                    const double travel = relief_distance(actor->position, site) / speed;
                    if (travel > threat.deadline)
                        continue;
                    const double score = (threat.contested ? 100. : 34.) + 8. * (threat.demand - coverage) -
                                         travel - (at_post ? 6. : 0.);
                    if (score <= priority)
                        continue;
                    priority = score;
                    best = {static_cast<unsigned>(site + 1), flag, travel, threat.deadline, threat.age,
                            threat.count, guards[entry.order], responding[site], present[site],
                            healers[entry.order], threat.contested, rules_.sites()[site].owner == int(team)};
                }
            }
        }
        if (best.site) {
            const auto site = best.site - 1;
            // A contest with time for a response gets a dispatcher even before
            // a learned policy volunteers. Both respect the same reserves.
            const auto volunteer = world_.take_combat_rotation(entry.body, best.site);
            if (volunteer || (best.contested && responding[site] == 0 && present[site] == 0)) {
                entry.relief_site = site;
                entry.relief_until = now() + seconds(10);
                entry.relief_arrive_by = now() + static_cast<Tick>((best.travel + 12.) / limits::step);
                entry.relief_credit = volunteer.value_or(combat_ai::Credit{});
                entry.relief_arrived = false;
                const double from_post = space.dist(actor->position, field_.objectives[entry.order].flag);
                if (from_post <= 35.) {
                    if (guards[entry.order])
                        --guards[entry.order];
                    if (healers[entry.order] && world_.catalog().units.at(actor->base).has(Capability::Heal))
                        --healers[entry.order];
                    if (from_post <= 26. && present[entry.order])
                        --present[entry.order];
                }
                ++committed;
                ++responding[site];
                ++relief_orders_;
                world_.record_combat_rotation(entry.body);
                best = {};
            }
        }
        if (actor && actor->combat_rotation.site && actor->combat_rotation.site != best.site)
            if (const auto abandoned = world_.take_combat_rotation(entry.body, actor->combat_rotation.site))
                world_.reward_objective(*abandoned, 0.f);
        world_.set_combat_rotation(entry.body, best);
    }
}

void Match::refresh_combat_objectives() {
    for (std::size_t team = 0; team < team_count; ++team) {
        if (!world_.adaptive_combat(static_cast<int>(team)))
            continue;
        std::array<Handle, site_count> channelers{};
        std::array<Tick, site_count> finishes{};
        for (const auto &entry : rosters_[team])
            if (entry.channel) {
                channelers[entry.channel->site] = entry.body;
                finishes[entry.channel->site] = entry.channel->finish;
            }
        for (auto &entry : rosters_[team]) {
            const auto *actor = world_.inspect(entry.body);
            if (!actor || !actor->tactical_order || actor->tactical_order->combat != TacticalOrder::Combat::Adaptive)
                continue;
            const auto site = entry.relief_site.value_or(entry.order);
            const auto &control = rules_.sites()[site];
            const auto duty = entry.relief_site ? CombatDuty::Recover :
                              control.owner == int(team) ? CombatDuty::Hold : CombatDuty::Assault;
            world_.set_combat_objective(entry.body, {field_.objectives[site].flag, duty, control.attacker >= 0,
                control.capture_at, channelers[site].ref, finishes[site], control.owner,
                float(rules_.scores()[team].resources) / goal_score,
                float(rules_.scores()[1 - team].resources) / goal_score});
        }
    }
}

void Match::reward_relief(int team, std::size_t site, float value) {
    if (!world_.adaptive_combat(team))
        return;
    const auto point = field_.objectives[site].flag;
    const auto &space = field_.terrain.space();
    std::array<combat_ai::Credit, roster_size> responders{};
    for (std::size_t i = 0; i < roster_size; ++i) {
        auto &entry = rosters_[team][i];
        if (entry.relief_site == site) {
            if (const auto *actor = world_.inspect(entry.body); value < 0 || (entry.relief_arrived && actor &&
                actor->controller == Controller::SquadAI && space.dist(actor->position, point) <= 26.))
                responders[i] = entry.relief_credit;
            entry.relief_credit = {};
        }
    }
    world_.reward_objective_pool(responders, value);
}
} // namespace curved::coppermere
