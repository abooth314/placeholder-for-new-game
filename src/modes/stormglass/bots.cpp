#include "modes/stormglass/match.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::stormglass {
namespace {

constexpr double turn = 2 * std::numbers::pi;

} // namespace

void Match::order_bots() {
    if (!world_.ai)
        return;
    const auto &space = field_.terrain.space();
    for (int team = 0; team < teams; ++team) {
        const int enemy = 1 - team;
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &fighter = rosters_[team][slot];
            const auto body = fighter.body;
            const auto *actor = world_.inspect(body);
            if (!actor || !actor->ai || world_.externally_controlled(body) || actor->controller == Controller::Player || actor->airborne)
                continue;
            const auto from = actor->position;
            // The observed exit supplies the script with a takeoff point.
            // record_positions retires it after an actual grounded descent.
            if (!fighter.launched)
                continue;
            const double north = space.fermi(from)[1];
            if (channel_ && channel_->actor == body)
                continue;
            const bool carrying = flag_.carrier == body;
            const auto *carrier = world_.inspect(flag_.carrier);
            const bool runner = slot < static_cast<std::size_t>(match_number(world_.catalog(), session_id, "runner_slots", 3));
            const bool raider = slot >= static_cast<std::size_t>(match_number(world_.catalog(), session_id, "raider_slot", 10));
            const int wing = (slot == 14 ? int((now() / match_ticks(world_.catalog(), session_id, "wing_period_ticks", ticks(60.))) % 2) : static_cast<int>(slot % 2));
            int site = home_courts[team][wing];
            const int away = home_courts[enemy][wing];
            const int delivery = carrying ? closest_owned(team, from) : -1;
            const bool central = runner && !carrying && flag_.state != FlagState::Resetting;
            auto duty = CombatDuty::Hold;
            auto goal = field_.courts[site];
            bool strict = true;
            if (carrying) {
                duty = CombatDuty::Carry;
                site = delivery >= 0 ? delivery : site;
                goal = field_.courts[site];
            } else if (raider && (courts_[site].owner == team || north * (team == 0 ? 1. : -1.) < match_number(world_.catalog(), session_id, "raid_depth", -20.))) {
                site = away;
                goal = field_.courts[site];
                duty = CombatDuty::Assault;
                strict = false;
            } else if (central) {
                site = -1;
                duty = CombatDuty::Recover;
                if (carrier && carrier->faction == team) {
                    duty = CombatDuty::Escort;
                    const auto goal_site = closest_owned(team, carrier->position);
                    goal = goal_site >= 0 ? field_.courts[goal_site] : field_.courts[home_courts[team][wing]];
                } else if (carrier && world_.sees_actor(*actor, *carrier)) {
                    goal = carrier->position;
                    strict = false;
                } else if (flag_.state == FlagState::Dropped || flag_.state == FlagState::Center) {
                    goal = flag_.point;
                } else {
                    goal = field_.flag_home;
                }
            } else if (courts_[site].owner != team) {
                duty = CombatDuty::Assault;
            }
            if (!carrying && (site >= 0 || duty == CombatDuty::Escort || slot != 0)) {
                const double angle = turn * (slot * .382 + team * .24);
                const double spread = site >= 0 || duty == CombatDuty::Escort ? match_number(world_.catalog(), session_id, "goal_spread", 3.8) : match_number(world_.catalog(), session_id, "signal_spread", 1.65);
                const auto dispersed = space.offset(goal, spread * std::cos(angle), 0., spread * std::sin(angle));
                const auto support = world_.walking_surface(dispersed, goal, world_.catalog().units.at(actor->base).radius);
                if (support)
                    goal = *support;
            }
            // A reference delivery coordinate may sit inside the conservative
            // native flag-stand envelope. Navigate to its supported top or a
            // nearby clear approach while keeping the rule anchor unchanged.
            const double radius=world_.catalog().units.at(actor->base).radius;
            if(!world_.walking_surface(goal,goal,radius)) {
                const auto anchor=goal;
                bool found=false;
                if(const auto top=world_.walking_surface(anchor,space.offset(anchor,3.2,0,0),radius)) {
                    goal=*top;found=true;
                }
                for(int ring=1;ring<=3&&!found;++ring)for(int j=0;j<16&&!found;++j) {
                    const double angle=turn*(j/16.+slot*.382);
                    const auto desired=space.offset(anchor,ring*std::sin(angle),0,ring*std::cos(angle));
                    if(const auto p=world_.walking_surface(desired,anchor,radius)) { goal=*p;found=true; }
                }
            }
            if(site>=0) {
                // Prefer a clear sampled footing near the control anchor.
                // An isolated valid point between coarse ground cells can
                // otherwise cause repeated goal-connector failures.
                const auto &nodes=field_.terrain.nodes();
                const int nearest=field_.terrain.nearest(goal);
                std::vector<int> candidates{nearest};
                for(const auto edge:nodes[nearest].edges)candidates.push_back(edge.node);
                std::stable_sort(candidates.begin(),candidates.end(),[&](int a,int b) {
                    return space.dist(nodes[a].point,goal)<space.dist(nodes[b].point,goal);
                });
                for(const int node:candidates)if(const auto p=world_.walking_surface(nodes[node].point,goal,radius)) {
                    const double reach=carrying?rules_.delivery_radius-.25:rules_.capture_radius-2.;
                    if(space.dist(*p,field_.courts[site])<=reach&&
                       std::abs(space.height(*p)-space.height(field_.courts[site]))<=rules_.capture_height) {
                        goal=*p;break;
                    }
                }
            }

            auto route_goal = goal;
            // Commit each flanking group to its own supported bridge. Use the
            // same native navigation and collision as an ordinary move order.
            if (raider && site == away) {
                const auto &bridge = field_.bridges[wing];
                const double direction = team == 0 ? -1. : 1.;
                const double side = (static_cast<int>(slot % 3) - 1) * 1.23;
                const auto near = bridge.deck(space, -direction * (bridge.half_length - 1.), side);
                const auto far = bridge.deck(space, direction * (bridge.half_length - 1.), side);
                const auto log = space.log(bridge.pose.origin, from);
                const auto axes = space.frame(bridge.pose.origin, bridge.pose.yaw);
                const double along = space.dot(log, axes.north), across = space.dot(log, axes.east);
                const bool on_span = std::abs(along) < bridge.half_length + .1 && std::abs(across) < spans[wing].width * .5;
                const bool crossed = along * direction > bridge.half_length - 2.5;
                if (!crossed) {
                    route_goal = on_span ? far : near;
                    strict = true;
                }
            }
            const auto &attack = world_.catalog().attacks.at(world_.catalog().units.at(actor->base).attack);
            const auto control = carrying ? TacticalOrder::Combat::Native : TacticalOrder::Combat::Adaptive;
            const double contact = carrying ? match_number(world_.catalog(), session_id, "carrying_contact", .5) : central ? match_number(world_.catalog(), session_id, "central_contact", 7.) : (strict ? 7. : std::max(10., attack.reach(actor->values) + 2.));
            const ChatDuty chat{site >= 0 ? landmarks[site].id : "signal", 1U, false, carrying, {}};
            world_.set_battleground_order(body, {route_goal, 0., contact, strict, control, {}, true}, chat);
            world_.set_combat_objective(body, {goal, duty, site >= 0 && courts_[site].contested(),
                flag_.ready_at, channel_ ? channel_->actor.ref : 0, channel_ ? channel_->finishes : 0,
                site >= 0 ? courts_[site].owner : -1, float(scores_[team]) / rules_.target,
                float(scores_[enemy]) / rules_.target, central ? rules_.interact_radius + 2. : 0.});
        }
    }
}

} // namespace curved::stormglass
