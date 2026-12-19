#include "modes/gulch/match.hpp"
#include "modes/starting_area.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curved::gulch {
namespace {
constexpr std::array starting_roles{5u, 3u, 0u, 2u, 1u, 4u, 0u, 1u, 2u, 5u};
constexpr std::array supply_cooldowns{seconds(150), seconds(20), seconds(120)};
constexpr std::array<const char *, 3> buff_sources{"gulch:speed", "gulch:restoration", "gulch:fury"};
constexpr double flag_reach = 4.25;
constexpr double capture_reach = 3.7;
constexpr double support_range = 7.;
constexpr std::array chat_flag_rooms{"moonwood_flag", "ember_flag"};

bool hall_guard(std::size_t slot) {
    return slot == 6 || slot == 7;
}

double remaining(Tick until, Tick now) {
    return until > now ? (until - now) * limits::step : 0.;
}

void release_flag_credits(World &world, Flag &flag) {
    world.release_objective_credit(flag.carrier_credit);
    flag.carrier_credit = {};
    for (auto &credit : flag.assist_credits) {
        world.release_objective_credit(credit);
        credit = {};
    }
}
} // namespace

Match::Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters)
    : field_(field),
      world_(catalog, field.terrain, false, team_count * roster_size, std::span(field.props), false, std::move(rosters)) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    captures_to_win_ = static_cast<int>(tuning("captures_to_win", default_captures_to_win));
    policy_.bind(catalog, "gulch:timberline");
    world_.set_combat_battlefield("gulch:timberline");
    world_.set_autonomous_object_handlers(
        [this](Handle pilot, Handle body, auto &objects) { observe_autonomous(pilot, body, objects); },
        [this](Handle pilot, Handle body, auto id, auto credit) { return use_autonomous(pilot, body, id, credit); },
        [this](Handle pilot) {
            const auto *actor = world_.inspect(pilot);
            if (!actor || actor->faction < 0 || actor->faction >= team_count) return AutonomousMatchContext{};
            const int team = actor->faction;
            return AutonomousMatchContext{.team_score = float(scores_[team]), .opposing_score = float(scores_[1 - team]),
                .score_limit = float(captures_to_win_), .carrying = flags_[1 - team].carrier == pilot,
                .active = phase_ == Phase::Battle};
        });
    pickup_effects_.bind(world_, "gulch:timberline");
    world_.reinforce_rate = 0.;
    world_.combat = false;
    world_.enable_battleground_stealth();
    world_.set_mount_admission([this](Handle actor) {
        return std::ranges::none_of(flags_, [actor](const auto &flag) {
            return flag.state == FlagState::Carried && flag.carrier == actor;
        });
    });
    world_.set_team_chat_map("timberline", {
        {chat_flag_rooms[0], field_.flags[0], "Moonwood flag room"}, {chat_flag_rooms[1], field_.flags[1], "Ember flag room"},
        {"moonwood_tunnel", field_.tunnel_mouths[0], "Moonwood tunnel"}, {"ember_tunnel", field_.tunnel_mouths[1], "Ember tunnel"},
        {"moonwood_ramp", field_.approach_point(0, Lane::Ramp, ramp_entry_leg), "Moonwood outer ramp"},
        {"ember_ramp", field_.approach_point(1, Lane::Ramp, ramp_entry_leg), "Ember outer ramp"},
        {"midfield", field_.surface(0., 0.), "Midfield"}});
    for (int team = 0; team < team_count; ++team) {
        flags_[team].point = field_.flags[team];
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            soldiers_[team][slot].role = static_cast<std::size_t>(tuning_table("starting_roles", slot, starting_roles[slot]));
            if (world_.allowed_spawn_role(team, roles, static_cast<std::size_t>(tuning_table("starting_roles", slot, starting_roles[slot])), slot) && !deploy(team, slot, false))
                throw std::runtime_error("Could not deploy Gulch roster slot " + std::to_string(slot + 1));
        }
    }
}

Match::~Match() {
    for (auto &flag : flags_) release_flag_credits(world_, flag);
}

bool Match::deploy(int team, std::size_t slot, bool respawn) {
    auto &soldier = soldiers_[team][slot];
    const double lane = (static_cast<int>(slot % 5) - 2) * 2.38;
    const auto &space = field_.terrain.space();
    const bool guard = match_slot(world_.catalog(), "gulch:timberline", "guards", slot, hall_guard(slot));
    auto at = field_.hall_point(team, lane, .17, slot < 5 ? 4.4 : 1.1);
    if (respawn)
        at = guard ? field_.guard_spawns[team][slot - 6]
                   : field_.terrain.surface(space.offset(field_.yards[team], lane, 0, slot < 5 ? 0. : 2.8,
                                                         bases[team].yaw));
    const auto yaw = respawn ? field_.heading(at, field_.surface(0., 0.)) : bases[team].yaw;
    const auto role = world_.allowed_spawn_role(team, roles, soldier.role, slot);
    if (!role)
        return false;
    const auto body = world_.spawn(roles[*role], team, at, yaw);
    if (!body)
        return false;
    soldier = {body, *role};
    soldier.yard_exit_leg = respawn ? (guard ? graveyard_return(team).size() - 1 : 1) : 0;
    soldier.yard_retry_at = respawn ? now() + tuning_ticks("yard_retry_ticks", seconds(7)) : 0;
    soldier.orders_after = respawn && !guard ? now() + tuning_ticks("yard_orders_ticks", seconds(2)) : 0;
    world_.set_value(body, Value::MoveSpeed, run_speed);
    world_.set_value(body, Value::SprintMultiplier, 1.60);
    return true;
}

void Match::start() {
    if (phase_ != Phase::Deployment)
        return;
    phase_ = Phase::Preparation;
    gates_at_ = now() + tuning_ticks("preparation_ticks", battleground_preparation_ticks);
    for (int team = 0; team < team_count; ++team)
        for (std::size_t i = 0; i < roster_size; ++i) {
            const auto body = soldiers_[team][i].body;
            const auto *actor = world_.inspect(body);
            if (actor && actor->controller != Controller::Player)
                world_.set_tactical_order(body, actor->position, 0., 0., true, TacticalOrder::Combat::Native,
                                          field_.gates[team]);
        }
}

bool Match::join(int team, std::size_t role) {
    if (team < 0 || team >= team_count || role >= roles.size() || phase_ == Phase::Complete ||
        !world_.spawn_class_allowed(team, roles[role]))
        return false;
    for (const auto &soldier : soldiers_[team])
        if (soldier.role == role && world_.inspect(soldier.body))
            return take_control(soldier.body);
    return false;
}

const Match::Soldier *Match::find_soldier(Handle body) const {
    const auto *actor = world_.inspect(body);
    if (!actor || !actor->values.alive() || actor->faction < 0 || actor->faction >= team_count)
        return nullptr;
    const auto &roster = soldiers_[actor->faction];
    const auto entry =
        std::find_if(roster.begin(), roster.end(), [body](const auto &s) { return s.body == body; });
    return entry == roster.end() ? nullptr : &*entry;
}

bool Match::take_control(Handle body) {
    const auto *soldier = find_soldier(body);
    if (!soldier || phase_ == Phase::Complete || !world_.possess(body))
        return false;
    player_team_ = world_.inspect(body)->faction;
    player_slot_ = static_cast<std::size_t>(soldier - soldiers_[player_team_].data());
    start();
    return true;
}

void Match::watch() {
    world_.end_player_session();
    player_team_ = -1;
    start();
}

void Match::show(std::size_t prop, bool enabled) {
    world_.set_prop_enabled(world_.objects()[prop].handle, enabled);
}

void Match::announce(std::string text) {
    message_ = std::move(text);
    message_until_ = now() + tuning_ticks("notice_ticks", seconds(5));
    ++notice_;
}

void Match::open_gates() {
    phase_ = Phase::Battle;
    wave_at_ = now() + tuning_ticks("wave_ticks", wave_time);
    world_.combat = true;
    for (int team = 0; team < team_count; ++team) {
        for (const auto barrier : field_.barriers[team])
            show(barrier, false);
        set_flag_home(team);
    }
    for (const auto prop : field_.pickup_models)
        show(prop, true);
    objective_signals_.post("gulch:notice:0");
    announce("The gates are open.");
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
    update_result();
}

bool Match::on_foot(const Actor &actor) const {
    return !actor.airborne && !actor.step_target && (actor.handle != world_.possessed() || !world_.player_noclip());
}

bool Match::within(const Actor &actor, h3::Vec point, double radius) const {
    const auto &space = field_.terrain.space();
    return on_foot(actor) && space.dist(actor.position, point) <= radius &&
           world_.visible_at(space.offset(actor.position, 0, 1.25, 0), space.offset(point, 0, .85, 0));
}

FlagAction Match::flag_action(Handle body) const {
    if (phase_ != Phase::Battle || !find_soldier(body))
        return FlagAction::None;
    const auto &actor = *world_.inspect(body);
    if (body == world_.possessed() && world_.player_noclip())
        return FlagAction::None;
    const auto &own = flags_[actor.faction], &other = flags_[1 - actor.faction];
    if (own.state == FlagState::Dropped && within(actor, own.point, tuning("flag_reach", flag_reach)))
        return FlagAction::Return;
    if ((other.state == FlagState::Home || other.state == FlagState::Dropped) &&
        (body != other.last_dropper || now() >= other.pickup_at) && within(actor, other.point, tuning("flag_reach", flag_reach)))
        return FlagAction::Take;
    return other.carrier == body ? FlagAction::Drop : FlagAction::None;
}

bool Match::interact(Handle body, combat_ai::Credit decision) {
    return apply_flag_action(body, flag_action(body), decision);
}

bool Match::interact_object(Handle body, std::uint64_t id, combat_ai::Credit decision) {
    if (phase_ != Phase::Battle || !find_soldier(body)) return false;
    const auto &actor = *world_.inspect(body);
    if (body == world_.possessed() && world_.player_noclip()) return false;
    const int own = actor.faction, enemy = 1 - own;
    FlagAction action = FlagAction::None;
    if (id == autonomous_object_id(AutonomousKind::Flag, own + 1)) {
        if (flags_[own].state == FlagState::Dropped && within(actor, flags_[own].point, tuning("flag_reach", flag_reach)))
            action = FlagAction::Return;
    } else if (id == autonomous_object_id(AutonomousKind::Flag, enemy + 1)) {
        const auto &flag = flags_[enemy];
        if (flag.state == FlagState::Carried && flag.carrier == body)
            action = FlagAction::Drop;
        else if ((flag.state == FlagState::Home || flag.state == FlagState::Dropped) &&
                 (body != flag.last_dropper || now() >= flag.pickup_at) &&
                 within(actor, flag.point, tuning("flag_reach", flag_reach)))
            action = FlagAction::Take;
    }
    return apply_flag_action(body, action, decision);
}

bool Match::apply_flag_action(Handle body, FlagAction action, combat_ai::Credit decision) {
    if (action == FlagAction::None)
        return false;
    const auto &actor = *world_.inspect(body);
    if (actor.mount.traveling()) world_.use_mount(body);
    const int team = actor.faction, enemy = 1 - team;
    const auto &name = world_.catalog().factions[team].short_name;
    if (action == FlagAction::Return) {
        ++stats_.returns;
        ++stats_.returns_by_team[team];
        const auto credit = decision ? decision : world_.objective_credit(body);
        world_.reward_objective(credit, 1.55f);
        record_flag_assist(team, body.ref, credit);
        set_flag_home(team);
        objective_signals_.post("gulch:return");
        announce(name + " returned their flag.");
    } else if (action == FlagAction::Take) {
        if (actor.sneaking) {
            world_.break_concealment(body);
            if (actor.sneaking)
                return false;
        }
        auto &flag = flags_[enemy];
        const auto credit = decision ? decision : world_.objective_credit(body);
        if (flag.state == FlagState::Home)
            world_.reward_objective(credit, .95f);
        flag.state = FlagState::Carried;
        flag.carrier = body;
        flag.carrier_credit = world_.retain_objective_credit(credit);
        flag.last_dropper = {};
        flag.point = actor.position;
        flag.ready_at = flag.pickup_at = 0;
        ++stats_.takes;
        ++stats_.takes_by_team[team];
        show(field_.standards[enemy], false);
        objective_signals_.post("gulch:take", enemy == 1);
        announce(name + " took the enemy flag.");
    } else {
        drop_flag(enemy, flags_[enemy].point);
    }
    orders_at_ = now();
    return true;
}

void Match::set_flag_home(int owner) {
    release_flag_credits(world_, flags_[owner]);
    flags_[owner] = {FlagState::Home, {}, {}, field_.flags[owner]};
    carrier_sightings_[owner] = {};
    show(field_.standards[owner], true);
}

void Match::drop_flag(int owner, h3::Vec point) {
    auto &flag = flags_[owner];
    world_.set_combat_objective(flag.carrier, {});
    flag.state = FlagState::Dropped;
    flag.last_dropper = flag.carrier;
    flag.carrier = {};
    world_.release_objective_credit(flag.carrier_credit);
    flag.carrier_credit = {};
    flag.point = point;
    flag.ready_at = now() + tuning_ticks("flag_return_ticks", flag_return_time);
    flag.pickup_at = now() + tuning_ticks("pickup_retry_ticks", seconds(1));
    carrier_sightings_[owner] = {};
    ++stats_.drops;
    objective_signals_.post("gulch:drop");
    announce(world_.catalog().factions[owner].short_name + " flag dropped.");
    orders_at_ = now();
}

bool Match::set_captures(int team, int captures) {
    if (team < 0 || team >= team_count || captures < 0)
        return false;
    scores_[team] = captures;
    policy_.reopen();
    update_result();
    return true;
}

bool Match::set_captures_to_win(int captures) {
    if (captures != unlimited_captures && captures < 1)
        return false;
    captures_to_win_ = captures;
    policy_.reopen();
    update_result();
    return true;
}

void Match::update_result() {
    if (phase_ != Phase::Battle && phase_ != Phase::Complete)
        return;
    if (policy_.complete() || policy_event({"result"}))
        return;
    const int leader = scores_[1] > scores_[0] ? 1 : 0;
    const int result = captures_to_win_ != unlimited_captures && scores_[leader] >= captures_to_win_ &&
                               scores_[leader] > scores_[1 - leader]
                           ? leader
                           : -1;
    commit_result(result, result >= 0);
}

bool Match::policy_event(const MatchProgramEvent &event) {
    if (policy_.complete())
        return true;
    policy_.parameter("captures_to_win", captures_to_win_);
    MatchPolicySnapshot snapshot{{scores_[0], scores_[1]}, {1000000, 1000000}};
    snapshot.observed["flag_state_0"] = int(flags_[0].state);
    snapshot.observed["flag_state_1"] = int(flags_[1].state);
    auto plan = policy_.plan(event, now(), snapshot);
    if (!plan)
        return false;
    std::copy(plan->scores.begin(), plan->scores.end(), scores_.begin());
    commit_result(plan->state.winner, plan->state.complete);
    policy_.commit(std::move(*plan));
    return true;
}

void Match::commit_result(int result, bool complete) {
    if (!complete && phase_ != Phase::Complete)
        return;
    if (complete && phase_ == Phase::Complete && result == winner_)
        return;
    winner_ = result;
    if (!complete) {
        winner_ = -1;
        phase_ = Phase::Battle;
        world_.combat = combat_before_result_;
        orders_at_ = now();
        announce("Battle resumed.");
    } else {
        if (phase_ != Phase::Complete)
            combat_before_result_ = world_.combat;
        phase_ = Phase::Complete;
        world_.combat = false;
        objective_signals_.post(winner_ < 0 ? "gulch:draw" : "gulch:notice:1", winner_ == 1);
        announce(winner_ < 0 ? "The battle is a draw." : world_.catalog().factions[winner_].name + " wins!");
    }
}

void Match::score(int team) {
    const auto &enemy_flag = flags_[1 - team];
    const auto delivery_credit = enemy_flag.carrier_credit ? enemy_flag.carrier_credit
        : world_.autonomous_policy(enemy_flag.carrier) ? world_.objective_credit(enemy_flag.carrier) : combat_ai::Credit{};
    world_.reward_objective(delivery_credit, 2.4f);
    world_.reward_objective_pool(enemy_flag.assist_credits, 1.5f);
    objective_signals_.post("gulch:capture", team == 1);
    if (!policy_event({"capture", team, 1 - team, 1}) && scores_[team] < std::numeric_limits<int>::max())
        ++scores_[team];
    for (int owner = 0; owner < team_count; ++owner) {
        world_.set_combat_objective(flags_[owner].carrier, {});
        release_flag_credits(world_, flags_[owner]);
        flags_[owner] = {FlagState::Resetting, {}, {}, field_.flags[owner], now() + tuning_ticks("flag_reset_ticks", flag_reset_time)};
        carrier_sightings_[owner] = {};
        show(field_.standards[owner], false);
    }
    update_result();
    if (phase_ == Phase::Battle)
        announce(world_.catalog().factions[team].name + " captured a flag.");
    orders_at_ = now();
}

void Match::update_flags() {
    // Resolve both flags' deaths and timers before deciding whether a capture
    // is possible on this tick. Either team can score on the return tick.
    for (int owner = 0; owner < team_count; ++owner) {
        auto &flag = flags_[owner];
        if (flag.state == FlagState::Carried) {
            if (const auto *actor = world_.inspect(flag.carrier); actor && actor->values.alive()) {
                if (actor->sneaking) {
                    world_.break_concealment(actor->handle);
                    if (actor->sneaking) {
                        drop_flag(owner, flag.point);
                        continue;
                    }
                }
                if (on_foot(*actor))
                    flag.point = actor->position;
                observe_flag_assists(1 - owner, *actor);
            } else {
                RefId attacker = 0;
                const auto credit = world_.damage_combat_credit(flag.carrier, &attacker);
                record_flag_assist(owner, attacker, credit);
                const auto corpse =
                    std::find_if(world_.corpses().rbegin(), world_.corpses().rend(),
                                 [&](const auto &body) { return body.ref == flag.carrier.ref; });
                const auto point =
                    corpse != world_.corpses().rend() && world_.supported(corpse->position, .58)
                        ? corpse->position
                        : flag.point;
                drop_flag(owner, point);
            }
        } else if ((flag.state == FlagState::Dropped || flag.state == FlagState::Resetting) &&
                   now() >= flag.ready_at) {
            if (flag.state == FlagState::Resetting && owner == 0)
                objective_signals_.post("gulch:standards-ready");
            if (flag.state == FlagState::Dropped) {
                ++stats_.automatic_returns;
                objective_signals_.post("gulch:return");
                announce(world_.catalog().factions[owner].short_name + " flag returned.");
            }
            set_flag_home(owner);
            orders_at_ = now();
        }
    }
    for (int team = 0; team < team_count; ++team)
        if (flags_[team].state == FlagState::Home && flags_[1 - team].state == FlagState::Carried)
            if (const auto *carrier = world_.inspect(flags_[1 - team].carrier);
                carrier && within(*carrier, field_.flags[team], tuning("capture_reach", capture_reach))) {
                score(team);
                return;
            }
}

void Match::record_flag_assist(int team, RefId source, combat_ai::Credit credit) {
    auto &flag = flags_[1 - team];
    if (!credit || !source || (flag.state != FlagState::Carried && flag.state != FlagState::Dropped) ||
        flag.carrier.ref == source)
        return;
    for (std::size_t slot = 0; slot < roster_size; ++slot)
        if (soldiers_[team][slot].body.ref == source && !flag.assist_credits[slot]) {
            flag.assist_credits[slot] = world_.retain_objective_credit(credit);
            break;
        }
}

void Match::observe_flag_assists(int team, const Actor &carrier) {
    if (!world_.adaptive_combat())
        return;
    RefId source = 0;
    const auto healing = world_.healing_combat_credit(carrier.handle, &source);
    record_flag_assist(team, source, healing);
    const auto &space = field_.terrain.space();
    for (const auto &enemy : soldiers_[1 - team]) {
        const auto damage = world_.damage_combat_credit(enemy.body, &source);
        if (!damage)
            continue;
        const auto *threat = world_.inspect(enemy.body);
        if (threat && (threat->target == carrier.handle ||
            (space.dist(threat->position, carrier.position) <= 18. && world_.sees_actor(*threat, carrier)) ||
            within(*threat, field_.flags[team], tuning("flag_reach", flag_reach)))) {
            record_flag_assist(team, source, damage);
        } else if (!threat) {
            const auto corpse = std::find_if(world_.corpses().rbegin(), world_.corpses().rend(),
                [&](const auto &body) { return body.ref == enemy.body.ref; });
            if (corpse != world_.corpses().rend() && space.dist(corpse->position, carrier.position) <= 18. &&
                world_.visible_at(space.offset(corpse->position, 0, 1.35, 0),
                                  space.offset(carrier.position, 0, 1.35, 0)))
                record_flag_assist(team, source, damage);
        }
    }
}

void Match::deploy_wave() {
    for (int team = 0; team < team_count; ++team)
        for (std::size_t slot = 0; slot < roster_size; ++slot)
            if (!world_.inspect(soldiers_[team][slot].body) && deploy(team, slot, true)) {
                ++stats_.respawns;
                if (player_team_ == team && player_slot_ == slot && world_.possess(soldiers_[team][slot].body))
                    ++stats_.possession_transfers;
                orders_at_ = now();
            }
}

void Match::observe_carrier(int team) {
    auto &sighting = carrier_sightings_[team];
    const auto *carrier = world_.inspect(flags_[team].carrier);
    if (!carrier || carrier->handle != sighting.carrier || now() >= sighting.expires)
        sighting = {};
    if (!carrier)
        return;
    const auto &space = field_.terrain.space();
    for (const auto &soldier : soldiers_[team])
        if (const auto *ally = world_.inspect(soldier.body);
            ally && space.dist(ally->position, carrier->position) < 46. && world_.sees_actor(*ally, *carrier)) {
            // Share sightings of the carrier through the team. Keep the last
            // supported contact while the target ducks behind cover or jumps.
            sighting = {carrier->handle, flags_[team].point, now() + tuning_ticks("sighting_ticks", seconds(8))};
            break;
        }
}

std::optional<h3::Vec> Match::wave_route(int team, std::size_t slot, const Actor &actor) {
    auto &soldier = soldiers_[team][slot];
    if (soldier.yard_exit_leg == 0)
        return {};
    const auto route = graveyard_exit(team);
    const auto &space = field_.terrain.space();
    const double lateral = (static_cast<int>(slot % 5) - 2) * 1.45;
    auto goal = field_.yard_exit_point(team, soldier.yard_exit_leg, lateral);
    if (space.dist(actor.position, goal) > 37.) {
        // A bot can inherit a soldier the player already led out of the yard.
        soldier.yard_exit_leg = 0;
        return {};
    }
    if (now() >= soldier.yard_retry_at)
        goal = field_.surface(route[soldier.yard_exit_leg]);
    if (space.dist(actor.position, goal) < 2.6) {
        if (++soldier.yard_exit_leg == route.size()) {
            soldier.yard_exit_leg = 0;
            return {};
        }
        soldier.yard_retry_at = now() + tuning_ticks("yard_retry_ticks", seconds(7));
        goal = field_.yard_exit_point(team, soldier.yard_exit_leg, lateral);
    }
    return goal;
}

std::optional<h3::Vec> Match::guard_return(int team, std::size_t slot, const Actor &actor) {
    auto &leg = soldiers_[team][slot].yard_exit_leg;
    if (leg == 0)
        return {};
    const auto path = graveyard_return(team);
    const auto &space = field_.terrain.space();
    auto goal = field_.surface(path[leg - 1]);
    if (space.dist(actor.position, goal) > 37.) {
        leg = 0;
        return {};
    }
    if (space.dist(actor.position, goal) < 3.) {
        if (--leg == 0)
            return {};
        goal = field_.surface(path[leg - 1]);
    }
    return goal;
}

h3::Vec Match::escort_goal(const Actor &escort, const Actor &carrier, h3::Vec footing, double side) const {
    const auto &space = field_.terrain.space();
    const double separation = space.dist(escort.position, footing);
    if (separation >= 16.)
        return footing;
    const auto &unit = world_.catalog().units.at(escort.base);
    const auto flank = space.offset(footing, 2.65 * side, 0., -2.2, carrier.yaw);
    if (const auto support = world_.walking_surface(flank, footing, unit.radius);
        support && world_.visible_at(space.offset(footing, 0., 1.4, 0.), space.offset(*support, 0., 1.2, 0.))) {
        if (space.dist(escort.position, *support) <= 2.4)
            return escort.position;
        if (world_.visible_at(space.offset(escort.position, 0., 1.4, 0.), space.offset(*support, 0., 1.2, 0.)))
            return *support;
    }
    const bool close = separation <= tuning("support_range", support_range) &&
                       world_.visible_at(space.offset(escort.position, 0., 1.4, 0.),
                                         space.offset(footing, 0., 1.2, 0.));
    return close ? escort.position : footing;
}

void Match::update_orders() {
    if (!world_.ai)
        return;
    bool order = now() >= orders_at_;
    const bool try_flags = now() % 9 == 0;
    if (!order && !try_flags)
        return;
    if (try_flags)
        for (const auto &roster : soldiers_)
            for (const auto &soldier : roster)
                if (const auto *actor = world_.inspect(soldier.body);
                    actor && actor->ai && actor->controller != Controller::Player &&
                    !world_.autonomous_policy(soldier.body) && !world_.externally_controlled(soldier.body)) {
                    const auto action = flag_action(soldier.body);
                    if ((action == FlagAction::Take || action == FlagAction::Return) && interact(soldier.body))
                        order = true;
                }
    if (!order)
        return;
    orders_at_ = now() + tuning_ticks("orders_ticks", seconds(2));
    const auto &space = field_.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const int enemy = 1 - team;
        observe_carrier(team);
        const auto &own = flags_[team], &other = flags_[enemy];
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            const auto &soldier = soldiers_[team][slot];
            const auto body = soldier.body;
            const auto *actor = world_.inspect(body);
            if (!actor || !actor->ai || actor->controller == Controller::Player || world_.autonomous_policy(body) || world_.externally_controlled(body))
                continue;
            const bool runner = match_slot(world_.catalog(), "gulch:timberline", "runners", slot, slot < 2 || slot == 9);
            const bool defender = match_slot(world_.catalog(), "gulch:timberline", "guards", slot, hall_guard(slot));
            const bool recovering_both_away = other.state == FlagState::Carried &&
                                              match_slot(world_.catalog(), "gulch:timberline", "recoverers", slot, slot < 3 || slot == 6 || slot == 8 || slot == 9);
            const bool recovery = slot == 6 || slot == 7 || recovering_both_away;
            const bool escort = match_slot(world_.catalog(), "gulch:timberline", "escorts", slot, slot == 3 || slot == 5);
            const bool carrying = other.carrier == body;
            if (now() < soldier.orders_after && !carrying) {
                world_.set_tactical_order(body, actor->position, 0., 6., true);
                continue;
            }
            const double formation = static_cast<int>(slot % 5) - 2;
            auto goal = field_.surface(formation * 15., team == 0 ? 24. : -24.);
            auto objective = defender ? CombatDuty::Hold : CombatDuty::Assault;
            bool move_directly = runner;
            if (!carrying && !(own.state == FlagState::Dropped && space.dist(actor->position, own.point) < 12.))
                if (const auto exit = defender ? guard_return(team, slot, *actor) : wave_route(team, slot, *actor)) {
                    world_.set_tactical_order(body, *exit, 0., 6., true, TacticalOrder::Combat::Native, {}, true);
                    continue;
                }
            if (carrying) {
                objective = CombatDuty::Carry;
                const auto [across, rise, along] = field_.hall_coordinates(team, actor->position);
                const bool in_hall = across > -23. && across < 15. && along > -14. && along < 19.;
                goal = own.state == FlagState::Home ? field_.hall_point(team, 0, .17, -9.8)
                                                    : field_.hall_point(team, 0, .17, -6.);
                if (own.state != FlagState::Home && in_hall) {
                    if (rise > hall::connector_floor + 1.)
                        goal = field_.roofs[team];
                    else if (rise > hall::connector_floor - .3)
                        goal = field_.balconies[team];
                    else if (space.dist(actor->position, goal) < 1.4)
                        goal = actor->position;
                }
                move_directly = true;
            } else if (own.state == FlagState::Dropped &&
                       (recovery || space.dist(actor->position, own.point) < 38.)) {
                objective = CombatDuty::Recover;
                goal = own.point;
                move_directly = space.dist(actor->position, own.point) < 12.;
            } else if (own.state == FlagState::Carried && recovery) {
                objective = CombatDuty::Recover;
                const auto &sighting = carrier_sightings_[team];
                if (sighting.carrier == own.carrier) {
                    goal = sighting.point;
                } else if (slot == 6 || recovering_both_away) {
                    const double lateral = (static_cast<int>(slot % 4) - 1.5) * 2.6;
                    goal = field_.hall_point(enemy, lateral, .17, slot % 2 == 0 ? -6. : -9.5);
                } else {
                    const auto enemy_ramp = approach(enemy, Lane::Ramp);
                    goal = field_.surface(enemy_ramp[enemy_ramp.size() - 3]);
                }
                move_directly = false;
            } else if (other.state == FlagState::Carried && escort) {
                if (const auto *carrier = world_.inspect(other.carrier)) {
                    objective = CombatDuty::Escort;
                    goal = escort_goal(*actor, *carrier, other.point, slot == 3 ? -1. : 1.);
                    move_directly = false;
                }
            } else if (defender) {
                goal = field_.hall_point(team, slot == 6 ? -6.3 : 6.3, .17, -3.6);
                move_directly = own.state == FlagState::Home;
            } else if (runner && (other.state == FlagState::Home || other.state == FlagState::Dropped)) {
                goal = other.state == FlagState::Home
                           ? field_.hall_point(enemy, (slot % 3 - 1.) * 1.9, .17, -9.8)
                           : other.point;
            } else if (other.state == FlagState::Carried) {
                goal = field_.surface(formation * 11., team == 0 ? 63. : -63.);
            }
            const auto &attack = world_.catalog().attacks.at(world_.catalog().units.at(actor->base).attack);
            const bool at_own_drop = own.state == FlagState::Dropped && space.dist(actor->position, own.point) < 38.;
            const bool escorting = escort && other.state == FlagState::Carried;
            const bool essential = carrying || at_own_drop || escorting ||
                                   (recovery && (own.state == FlagState::Dropped || own.state == FlagState::Carried));
            const ChatDuty duty{defender ? chat_flag_rooms[team] : std::string_view{}, defender ? 1U : 0U,
                                false, essential, {}};
            const auto combat = carrying && world_.adaptive_combat(team) ? TacticalOrder::Combat::Native
                                                                          : TacticalOrder::Combat::Adaptive;
            world_.set_battleground_order(body, {goal, 0., std::max(6., attack.reach(actor->values) + 2.),
                                                  move_directly, combat, {}, true}, duty);
            const bool own_goal = objective == CombatDuty::Hold || objective == CombatDuty::Recover ||
                                  objective == CombatDuty::Carry;
            const auto &flag = own_goal ? own : other;
            const float own_score = captures_to_win_ > 0 ? std::min(1.f, float(scores_[team]) / captures_to_win_) : 0.f;
            const float enemy_score = captures_to_win_ > 0 ? std::min(1.f, float(scores_[enemy]) / captures_to_win_) : 0.f;
            world_.set_combat_objective(body, {goal, objective, own.state == FlagState::Carried,
                flag.state == FlagState::Dropped ? flag.ready_at : 0, 0, 0, own_goal ? team : enemy,
                own_score, enemy_score});
        }
    }
}

void Match::observe_autonomous(Handle pilot, Handle body, std::vector<AutonomousObject> &objects) const {
    if (phase_ != Phase::Battle || pilot != body || !find_soldier(pilot))
        return;
    const auto &observer = *world_.inspect(pilot);
    for (int owner = 0; owner < team_count; ++owner) {
        const auto &flag = flags_[owner];
        const auto flag_id = autonomous_object_id(AutonomousKind::Flag, owner + 1);
        AutonomousObject stand{.id = autonomous_object_id(AutonomousKind::Stand, owner + 1),
            .kind = AutonomousKind::Stand, .point = field_.flags[owner], .team = owner,
            .knowledge = AutonomousKnowledge::Public};
        stand.variant = static_cast<int>(flag.state);
        stand.use_radius = tuning("capture_reach", capture_reach);
        // A socket is mounted above the hall floor. Keep its real interaction
        // point, but offer both controllers a legal place to put their feet.
        const auto radius = world_.catalog().units.at(observer.base).radius;
        const auto reach = std::min(stand.use_radius, tuning("flag_reach", flag_reach));
        for (const auto candidate : {stand.point, field_.hall_point(owner, 0., hall::floor, -9.8)}) {
            const auto floor = world_.walking_surface(candidate, candidate, radius);
            if (floor && field_.terrain.space().dist(*floor, stand.point) <= reach) {
                stand.approach = *floor;
                break;
            }
        }
        objects.push_back(stand);

        // A publicly known flag state does not reveal an unseen carrier's
        // current position. Dropped flags use the same sight/memory boundary
        // as any other local object; the home stand remains map knowledge.
        const bool self_carrier = flag.state == FlagState::Carried && flag.carrier == pilot;
        AutonomousObject objective{.id = flag_id, .kind = AutonomousKind::Flag,
            .point = flag.state == FlagState::Dropped ? flag.point : self_carrier ? observer.position : field_.flags[owner],
            .team = owner,
            .knowledge = flag.state == FlagState::Dropped ? AutonomousKnowledge::Local : AutonomousKnowledge::Public};
        objective.available = flag.state == FlagState::Home || flag.state == FlagState::Dropped || self_carrier;
        objective.carried = flag.state == FlagState::Carried;
        objective.dropped = flag.state == FlagState::Dropped;
        objective.interactable = self_carrier || (owner != observer.faction && objective.available) || objective.dropped;
        objective.variant = static_cast<int>(flag.state);
        objective.seconds = static_cast<float>(remaining(flag.ready_at, now()));
        objective.use_radius = tuning("flag_reach", flag_reach);
        if (flag.state == FlagState::Home)
            objective.approach = stand.approach;
        objects.push_back(objective);
        if (flag.state == FlagState::Carried)
            if (const auto *carrier = world_.inspect(flag.carrier)) {
                AutonomousObject moving{.id = autonomous_object_id(AutonomousKind::Carrier, carrier->handle.ref),
                    .kind = AutonomousKind::Carrier, .point = carrier->position, .team = carrier->faction,
                    .knowledge = carrier->faction == observer.faction ? AutonomousKnowledge::Public : AutonomousKnowledge::Local};
                moving.carried = true;
                moving.parent = flag_id;
                moving.velocity = carrier->velocity_tangent;
                moving.health = static_cast<float>(carrier->values.health() / carrier->values.effective(Value::MaxHealth));
                objects.push_back(moving);
            }
    }
    for (std::size_t i = 0; i < supplies.size(); ++i) {
        AutonomousObject pickup{.id = autonomous_object_id(AutonomousKind::Pickup, i + 1),
            .kind = AutonomousKind::Pickup, .point = field_.pickups[i], .team = -1,
            .knowledge = AutonomousKnowledge::Landmark};
        pickup.available = supply_available(i);
        pickup.variant = static_cast<int>(supplies[i].type);
        pickup.seconds = static_cast<float>(remaining(supply_ready_[i], now()));
        pickup.use_radius = supply_reach;
        objects.push_back(pickup);
    }
}

bool Match::use_autonomous(Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit decision) {
    if (phase_ != Phase::Battle || pilot != body || !find_soldier(pilot))
        return false;
    const auto *actor = world_.inspect(pilot);
    if (!actor || actor->action_disabled(world_.time()) || actor->mount.traveling())
        return false;
    return interact_object(pilot, id, decision);
}

bool Match::supply_available(std::size_t i) const {
    return phase_ == Phase::Battle && now() >= supply_ready_.at(i);
}

void Match::update_supplies() {
    pickup_effects_.step();
    for (std::size_t i = 0; i < supplies.size(); ++i) {
        if (!supply_available(i))
            continue;
        if (supply_ready_[i] == now())
            show(field_.pickup_models[i], true);
        const auto type = supplies[i].type;
        const auto kind = static_cast<std::size_t>(type);
        bool taken = false;
        for (auto &roster : soldiers_) {
            for (auto &soldier : roster) {
                const auto *actor = world_.inspect(soldier.body);
                if (!actor || !actor->values.alive() || !within(*actor, field_.pickups[i], supply_reach))
                    continue;
                constexpr std::array pickup_keys{"swiftness", "renewal", "fury"};
                const auto key = match_label(world_.catalog(), "gulch:timberline", "pickup_" + std::to_string(kind), pickup_keys[kind]);
                const bool composed = pickup_effects_.has(key);
                if (composed && !pickup_effects_.apply(key, soldier.body)) continue;
                if (!composed) {
                if (type == Supply::Speed)
                    world_.add_modifier(soldier.body,
                                        {buff_sources[kind], Value::MoveSpeed, 0., 2., now() + tuning_ticks("speed_ticks", seconds(10))});
                else if (type == Supply::Fury) {
                    world_.add_modifier(soldier.body, {buff_sources[kind], Value::DamageMultiplier, 0., 1.30,
                                                       now() + tuning_ticks("fury_ticks", seconds(60))});
                    world_.add_modifier(soldier.body, {"gulch:fury_exposure", Value::DamageTakenMultiplier,
                                                       0., 1.10, now() + tuning_ticks("fury_ticks", seconds(60))});
                } else {
                    soldier.restore_at = now() + seconds(1);
                    soldier.restore_until = now() + tuning_ticks("renewal_ticks", seconds(10));
                }
                }
                show(field_.pickup_models[i], false);
                supply_ready_[i] = now() + static_cast<Tick>(tuning_table("pickup_cooldowns", kind, supply_cooldowns[kind]));
                ++stats_.pickups;
                ++stats_.pickups_by_team[actor->faction];
                if (world_.autonomous_policy(soldier.body) &&
                    world_.autonomous_goal(soldier.body) == autonomous_object_id(AutonomousKind::Pickup, i + 1))
                    world_.reward_objective(world_.autonomous_goal_credit(soldier.body), .15f);
                taken = true;
                break;
            }
            if (taken)
                break;
        }
    }
    for (auto &roster : soldiers_)
        for (auto &soldier : roster)
            if (soldier.restore_at == now() && now() <= soldier.restore_until)
                if (const auto *actor = world_.inspect(soldier.body)) {
                    world_.restore_value(soldier.body, Value::HealthCurrent,
                                         .10 * actor->values.effective(Value::MaxHealth));
                    world_.restore_value(soldier.body, Value::ManaCurrent,
                                         .10 * actor->values.effective(Value::MaxMana));
                    soldier.restore_at += seconds(1);
                }
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (phase_ == Phase::Deployment || phase_ == Phase::Complete)
        return;
    world_.step();
    if (phase_ == Phase::Preparation && now() >= gates_at_)
        open_gates();
    if (phase_ != Phase::Battle)
        return;
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
    if (phase_ != Phase::Battle)
        return;
    update_flags();
    if (phase_ == Phase::Complete)
        return;
    if (now() >= wave_at_) {
        deploy_wave();
        wave_at_ = now() + tuning_ticks("wave_ticks", wave_time);
    }
    update_supplies();
    update_orders();
}

double Match::countdown() const {
    return phase_ == Phase::Preparation ? remaining(gates_at_, now()) : 0.;
}

double Match::respawn_remaining() const {
    return player_team_ >= 0 && !world_.possessed() && phase_ == Phase::Battle ? remaining(wave_at_, now())
                                                                               : 0.;
}

std::array<double, 3> Match::remaining_buffs() const {
    std::array<double, 3> buffs{};
    const auto *actor = world_.inspect(world_.possessed());
    if (!actor || player_team_ < 0)
        return buffs;
    buffs[1] = remaining(soldiers_[player_team_][player_slot_].restore_until, now());
    for (const auto &modifier : actor->values.modifiers())
        for (std::size_t i = 0; i < buff_sources.size(); ++i)
            if (modifier.source == buff_sources[i])
                buffs[i] = remaining(modifier.expires, now());
    buffs[1] = std::max(buffs[1], pickup_effects_.remaining("renewal", world_.possessed()));
    return buffs;
}

} // namespace curved::gulch
