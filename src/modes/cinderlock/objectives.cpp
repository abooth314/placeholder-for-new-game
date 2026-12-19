#include "modes/cinderlock/match.hpp"
#include <algorithm>
#include <cmath>

namespace curved::cinderlock {
namespace {

constexpr std::array departure{"condenser", "sluice", "kiln"};
constexpr std::array points_site{"condenser_points", "return_points"};

} // namespace

void Match::update_pickups() {
    pickup_effects_.step();
    const auto &space = field_.terrain.space();
    for (std::size_t i = 0; i < field_.pickups.size(); ++i) {
        if (!pickup_ready(i))
            continue;
        if (now() == supply_ready_[i])
            set_visible(field_.pickup_models[i], true);
        Soldier *closest = nullptr;
        double nearest = pickup_reach + 1e-6;
        for (auto &roster : rosters_)
            for (auto &member : roster) {
                const auto *actor = world_.inspect(member.body);
                if (!actor)
                    continue;
                const double distance = space.dist(actor->position, field_.pickups[i]);
                if (distance < nearest && can_reach(*actor, field_.pickups[i], pickup_reach)) {
                    closest = &member;
                    nearest = distance;
                }
            }
        if (!closest)
            continue;
        const auto key = match_label(world_.catalog(), "cinderlock:works", i < 2 ? "pickup_2" : "pickup_1", i < 2 ? "fury" : "renewal");
        const bool composed = pickup_effects_.has(key);
        if (composed && !pickup_effects_.apply(key, closest->body)) continue;
        if (!composed) {
        if (i < 2) {
            const auto expiry = now() + rules_.fury_duration;
            world_.add_modifier(closest->body,
                                {"cinderlock:berserking", Value::DamageMultiplier, 0., 1.30, expiry});
            world_.add_modifier(closest->body,
                                {"cinderlock:exposure", Value::DamageTakenMultiplier, 0., 1.10, expiry});
        } else {
            closest->restore = now() + seconds(1);
            closest->restore_end = now() + rules_.restoration_duration;
        }
        }
        supply_ready_[i] = now() + (i < 2 ? rules_.fury_respawn : rules_.restoration_respawn);
        set_visible(field_.pickup_models[i], false);
        ++stats_.pickups[i];
        const auto *actor = world_.inspect(closest->body);
        announce(Signal::Supply, field_.pickups[i], actor->faction,
                 closest->body == world_.possessed()
                     ? std::string(pickup_names[i]) + (i < 2 ? " increases damage dealt and taken."
                                                             : " restores health and mana over time.")
                     : std::string{});
    }
    for (auto &roster : rosters_)
        for (auto &member : roster)
            if (member.restore && now() == member.restore && now() <= member.restore_end)
                if (const auto *actor = world_.inspect(member.body)) {
                    world_.restore_value(member.body, Value::HealthCurrent,
                                         actor->values.effective(Value::MaxHealth) * .10);
                    world_.restore_value(member.body, Value::ManaCurrent,
                                         actor->values.effective(Value::MaxMana) * .10);
                    member.restore += seconds(1);
                }
}

void Match::update_hazards() {
    const auto &space = field_.terrain.space();
    for (const auto body : world_.actors()) {
        const auto *actor = world_.inspect(body);
        if (!actor || (body == world_.possessed() && world_.player_noclip()))
            continue;
        const auto position = actor->position;
        const double height = space.height(position);
        if (!field_.terrain.within_boundary(position) || height < -75. || height > 290.) {
            world_.kill(body);
        } else if (now() % 15 == 0 && height <= slag_plane + .22) {
            const auto at = space.fermi(position);
            if (in_slag({at[0], at[1]}) &&
                world_.damage_actor(body, actor->values.effective(Value::MaxHealth) * .12))
                ++stats_.slag_hits;
        }
    }
}

h3::Vec Match::objective_goal(const Actor &actor, std::size_t slot, const Cart &cart) const {
    const auto &space = field_.terrain.space();
    const double lateral = static_cast<double>(static_cast<int>(slot % 5) - 2) * 1.61;
    const double forward = slot % 2 ? -1.75 : 3.7;
    const auto wanted = space.offset(cart.pose.point, lateral, 0., forward, cart.pose.yaw);
    const auto &unit = world_.catalog().units.at(actor.base);
    const auto on_floor = world_.walking_surface(wanted, cart.pose.point, unit.radius);
    return on_floor.value_or(cart.pose.point);
}

void Match::update_orders() {
    const auto &space = field_.terrain.space();
    const auto rotation = (now() - gates_at_) / seconds(77);
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &member = rosters_[team][slot];
            const auto *actor = world_.inspect(member.body);
            if (!actor || actor->controller == Controller::Player)
                continue;
            auto duty = CombatDuty::Assault;
            ChatDuty chat{};
            h3::Vec goal{};
            int objective_owner = -2;
            bool contested = false;
            std::uint64_t channeler = 0;
            Tick channel_finish = 0;
            const auto &room = field_.rooms[team];
            const bool above_passage = space.height(actor->position) > space.height(room.gate) - 4.;
            // A separately installed controller owns its pilots' decisions.
            // Keep the mode's escape accounting, but do not secretly issue its
            // native tactical orders or throw a switch on the script's behalf.
            if (world_.externally_controlled(member.body)) {
                if (member.exiting && !above_passage) {
                    member.exiting = false;
                    ++stats_.escapes[team];
                }
                continue;
            }
            if (member.exiting && above_passage) {
                const double side = static_cast<double>(static_cast<int>(slot % 5) - 2);
                goal = actor->airborne ? room.muster : field_.start_drop_launch(team, side * 1.5);
            } else {
                if (member.exiting) {
                    member.exiting = false;
                    ++stats_.escapes[team];
                }
                const std::size_t line = (slot + rotation) % cart_count;
                const auto &cart = carts_[line];
                const auto &track = field_.tracks.stem[line];
                goal = cart.active ? objective_goal(*actor, slot, cart)
                                   : track.sample(space, 1.8 + slot % 3).point;
                objective_owner = cart.active ? cart.control.owner() : -1;
                contested = cart.active && cart.control.occupants[0] && cart.control.occupants[1];
                duty = objective_owner == static_cast<int>(team) ? CombatDuty::Escort : CombatDuty::Assault;
                chat = {departure[line], 1U, contested, slot < 3, {}};
                const bool specialist = slot >= roster_size - 2;
                const auto fork = (slot + rotation) % switch_count;
                const auto &points = points_[fork];
                const auto &other_cart = carts_[fork];
                const int next_owner = other_cart.control.owner();
                const unsigned desired = next_owner == 1 - static_cast<int>(team) ? 1U : 0U;
                const bool at_points = points.operator_body == member.body;
                if (specialist &&
                    (at_points || (other_cart.active && other_cart.branch < 0 && next_owner >= 0 &&
                                   points.branch != desired && now() >= points.cooldown &&
                                   space.dist(actor->position, field_.points[fork]) < 31.))) {
                    goal = at_points ? points.origin : field_.points[fork];
                    duty = CombatDuty::Hold;
                    chat = {points_site[fork], 0U, false, true, {}};
                    if (!at_points)
                        interact(member.body);
                    if (points.operator_body == member.body) {
                        channeler = member.body.ref;
                        channel_finish = points.ends;
                    }
                } else if (specialist && actor->values.effective(Value::HealthCurrent) <
                                             actor->values.effective(Value::MaxHealth) * .63) {
                    double nearest = 22.;
                    for (std::size_t i = 2; i < field_.pickups.size(); ++i) {
                        const double distance = space.dist(actor->position, field_.pickups[i]);
                        if (pickup_ready(i) && distance < nearest) {
                            nearest = distance;
                            goal = field_.pickups[i];
                            duty = CombatDuty::Recover;
                        }
                    }
                }
            }
            const auto &attack = world_.catalog().attacks.at(world_.catalog().units.at(actor->base).attack);
            const auto combat =
                member.exiting || channeler ? TacticalOrder::Combat::Native : TacticalOrder::Combat::Adaptive;
            world_.set_battleground_order(member.body,
                                          {goal,
                                           0.,
                                           channeler ? 0. : std::max(6., attack.reach(actor->values) + 1.),
                                           channeler != 0 || member.exiting,
                                           combat,
                                           {},
                                           true},
                                          chat);
            world_.set_combat_objective(member.body,
                                        {goal, duty, contested, 0, channeler, channel_finish, objective_owner,
                                         static_cast<float>(score_.totals[team]) / rules_.cap,
                                         static_cast<float>(score_.totals[1 - team]) / rules_.cap,
                                         rules_.control_radius * .7});
        }
}

} // namespace curved::cinderlock
