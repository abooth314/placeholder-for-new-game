#include "modes/arena/match.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curved {
namespace {
constexpr auto second = static_cast<std::uint64_t>(1. / limits::step);

bool eligible(const World &world, const Actor &actor) {
    const auto &unit = world.catalog().units.at(actor.base);
    return actor.role == ActorRole::Field && !actor.airborne && !actor.mount.traveling() &&
           !actor.sneaking && !actor.action_disabled(world.time()) && !unit.has(Capability::Siege);
}
}

void ArenaMatch::begin_objectives(World &world) {
    for (const auto &control : controls_)
        for (const auto credit : control.contributors) world.release_objective_credit(credit);
    controls_.clear();
    next_orders_ = world.stats().ticks;
    next_control_score_ = world.stats().ticks + 2 * second;
    const auto &terrain = world.terrain();
    // Reset banner colors even when this round's rules disable the posts.
    for (const auto &recipe : terrain.recipe().arena_controls) {
        const auto &building = terrain.recipe().buildings.at(recipe.building);
        const auto point = terrain.building_sites().at(recipe.building);
        const auto prop = std::ranges::find_if(world.objects(), [&](const auto &object) {
            return object.name == building.name && terrain.space().dist(object.position, point) < .1;
        });
        if (prop == world.objects().end() || !terrain.legal(point) || !world.static_clear(point, .7))
            throw std::invalid_argument("Arena control needs a clear, supported center: " + building.name);
        world.set_prop_faction(prop->handle, -1);
        if (rules_.control_points > 0)
            controls_.push_back({.name = building.name, .building = prop->handle, .point = point,
                                 .radius = recipe.radius,
                                 .duration = static_cast<std::uint64_t>(std::lround(recipe.capture_seconds / limits::step)),
                                 .contributors = {}});
    }
}

void ArenaMatch::plan_objectives(World &world) {
    if (controls_.empty() || !ready_)
        return;
    const auto tick = world.stats().ticks;
    const auto &space = world.terrain().space();
    const bool assign = world.ai && tick >= next_orders_;
    if (assign) {
        next_orders_ = tick + second;
        for (unsigned team = 0; team < world.faction_count(); ++team) {
            std::vector<unsigned> assigned(controls_.size());
            for (const auto &entry : fighters_)
                if (entry.team == static_cast<int>(team) && entry.objective < controls_.size() && world.inspect(entry.body))
                    ++assigned[entry.objective];
            for (auto &entry : fighters_) {
                auto *actor = world.entities_.get(entry.body);
                if (!actor || entry.team != static_cast<int>(team) || actor->controller == Controller::Player ||
                    !actor->ai || world.autonomous_policy(entry.body) || world.externally_controlled(entry.body))
                    continue;
                if (entry.objective < controls_.size())
                    --assigned[entry.objective];
                // Stable commitments leave time to ride, capture, and defend.
                unsigned chosen = entry.objective;
                if (chosen >= controls_.size() || tick >= entry.ordered_until) {
                    double best = std::numeric_limits<double>::infinity();
                    for (unsigned site = 0; site < controls_.size(); ++site) {
                        const auto &control = controls_[site];
                        const bool friendly = control.owner == entry.team;
                        const double score = space.dist(actor->position, control.point) + assigned[site] * 24. +
                            (friendly && assigned[site] >= 2 ? 85. : friendly ? 8. : 0.) -
                            (friendly && control.contested ? 35. : 0.) - (site == entry.objective ? 12. : 0.);
                        if (score < best) {
                            best = score;
                            chosen = site;
                        }
                    }
                    const double travel = space.dist(actor->position, controls_[chosen].point) /
                                          std::max(.5, actor->movement_speed());
                    entry.ordered_until = tick + static_cast<std::uint64_t>(std::ceil(1.4 * travel + 8.)) * second;
                }
                entry.objective = chosen;
                ++assigned[chosen];
                const auto &control = controls_[chosen];
                const auto ordinal = static_cast<double>(&entry - fighters_.data());
                const double angle = ordinal * 2.3999632297;
                const double spread = control.radius * .48;
                auto goal = world.terrain().surface(space.offset(control.point, spread * std::cos(angle), 0,
                                                                  spread * std::sin(angle)));
                if (!world.terrain().legal(goal) || !world.static_clear(goal, world.catalog().units.at(actor->base).radius))
                    goal = control.point;
                world.set_tactical_order(entry.body, goal, 0, 24, false, TacticalOrder::Combat::Adaptive, {}, true);
                // Scripted riders demonstrate the same admitted cast and dismount as a player.
                // Learn and Frozen retain their own mount action.
                if (!world.combat_policy_owns(*actor)) {
                    const double distance = space.dist(actor->position, control.point);
                    if (actor->mount.riding() && distance <= control.radius + 2.)
                        world.use_mount(entry.body);
                    else if (!actor->mount.traveling() && distance > 38. && world.mount_ready(*actor)) {
                        actor->moving = false;
                        world.use_mount(entry.body);
                    }
                    if (actor->mount.casting())
                        actor->moving = false;
                }
            }
        }
    }
    for (const auto &entry : fighters_) {
        const auto *actor = world.inspect(entry.body);
        if (!actor || entry.objective >= controls_.size() || world.autonomous_policy(entry.body))
            continue;
        const auto &control = controls_[entry.objective];
        const auto own = static_cast<float>(scores_[entry.team]) / std::max(1, rules_.score_limit);
        std::int64_t opposing = 0;
        for (unsigned team = 0; team < world.faction_count(); ++team)
            if (team != static_cast<unsigned>(entry.team))
                opposing = std::max(opposing, scores_[team]);
        world.set_combat_objective(entry.body, {.point = control.point,
            .duty = control.owner == entry.team ? CombatDuty::Hold : CombatDuty::Assault,
            .contested = control.contested,
            .deadline = control.attacker >= 0 ? tick + control.duration - control.progress : 0,
            .owner = control.owner, .score = own,
            .opposing_score = static_cast<float>(opposing) / std::max(1, rules_.score_limit),
            .dismount_radius = control.owner != entry.team || control.contested ? control.radius : 0.});
        if (!world.ai || actor->controller == Controller::Player || !actor->ai || world.combat_policy_owns(*actor))
            continue;
        // Native scripted movement pauses throughout its stationary mount cast.
        if (auto *mutable_actor = world.entities_.get(entry.body); mutable_actor->mount.casting()) {
            mutable_actor->moving = false;
            mutable_actor->think_at = tick + 1;
        }
    }
}

void ArenaMatch::advance_objectives(World &world) {
    if (controls_.empty())
        return;
    const auto tick = world.stats().ticks;
    const auto &space = world.terrain().space();
    const bool score = tick >= next_control_score_;
    if (score)
        next_control_score_ += 2 * second;
    for (auto &control : controls_) {
        std::array<unsigned, max_factions> present{};
        std::vector<const Actor *> nearby;
        for (const auto &entry : fighters_)
            if (const auto *actor = world.inspect(entry.body); actor && eligible(world, *actor) &&
                space.dist(actor->position, control.point) <= control.radius) {
                ++present[entry.team];
                nearby.push_back(actor);
            }
        unsigned teams = 0;
        int claimant = -1;
        for (unsigned team = 0; team < world.faction_count(); ++team)
            if (present[team]) {
                ++teams;
                claimant = static_cast<int>(team);
            }
        const bool advancing = teams == 1 && claimant != control.owner;
        control.contested = teams > 1 || (advancing && control.owner >= 0);
        if (control.attacker >= 0 && (!advancing || claimant != control.attacker)) {
            // Pay only the progress actually lost, once for this interrupted attempt.
            world.reward_objective_pool(control.contributors,
                -.20f * static_cast<float>(control.progress) / control.duration);
            for (const auto credit : control.contributors) world.release_objective_credit(credit);
            control.contributors.clear();
            if (teams == 1 && claimant == control.owner && control.progress > 0) {
                std::vector<combat_ai::Credit> defenders;
                for (const auto *actor : nearby)
                    defenders.push_back(world.objective_credit(actor->handle));
                world.reward_objective_pool(defenders, .45f * static_cast<float>(control.progress) / control.duration);
            }
            control.progress = 0;
            control.attacker = -1;
        }
        if (advancing) {
            control.attacker = claimant;
            ++control.progress;
            for (const auto *actor : nearby) {
                const auto credit = world.objective_credit(actor->handle);
                if (credit && std::ranges::none_of(control.contributors, [&](auto prior) {
                        return prior.source == actor->handle.ref;
                    }))
                    if (const auto retained = world.retain_objective_credit(credit))
                        control.contributors.push_back(retained);
            }
            if (control.progress >= control.duration) {
                control.owner = claimant;
                ++control.captures;
                control.attacker = -1;
                control.progress = 0;
                control.contested = false;
                world.set_prop_faction(control.building, claimant);
                world.reward_objective_pool(control.contributors, 2.f, nearby);
                for (const auto credit : control.contributors) {
                    note_contribution(world, credit);
                    world.release_objective_credit(credit);
                }
                control.contributors.clear();
                next_orders_ = tick;
            }
        }
        if (score && control.owner >= 0 && !control.contested) {
            scores_[control.owner] += rules_.control_points;
            // Holding an empty post scores for the team; only actual defenders learn from the pulse.
            std::vector<combat_ai::Credit> defenders;
            for (const auto *actor : nearby)
                if (actor->faction == control.owner)
                    defenders.push_back(world.objective_credit(actor->handle));
            world.reward_objective_pool(defenders, .06f, nearby);
        }
    }
}
} // namespace curved
