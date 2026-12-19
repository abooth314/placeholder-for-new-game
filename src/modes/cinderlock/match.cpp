#include "modes/cinderlock/match.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::cinderlock {
namespace {

constexpr std::array first_roles{0u, 1u, 2u, 3u, 4u, 5u, 0u, 1u, 2u, 5u};
constexpr std::array site_ids{"condenser", "twin_press", "sluice", "kiln"};
constexpr std::array switch_ids{"condenser_points", "return_points"};

double left(Tick deadline, Tick tick) {
    return deadline > tick ? (deadline - tick) * limits::step : 0.;
}

} // namespace

Match::Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters)
    : field_(field), rules_(catalog), world_(catalog, field.terrain, false, team_count * roster_size, std::span(field.props),
                            false, std::move(rosters)) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (world_.objects().size() != field_.props.size())
        throw std::runtime_error("Cinderlock scene has an unresolved fixture.");
    world_.set_combat_battlefield(session_id);
    policy_.bind(catalog, "cinderlock:works");
    policy_.parameter("cap", rules_.cap);
    score_.cap = rules_.cap;
    pickup_effects_.bind(world_, "cinderlock:works");
    world_.reinforce_rate = 0.;
    world_.combat = false;
    world_.enable_battleground_stealth();
    world_.set_autonomous_object_handlers([this](Handle pilot, Handle, std::vector<AutonomousObject> &objects) {
        if (phase_ == Phase::Battle) {
            const auto &space = field_.terrain.space();
            for (std::size_t team = 0; team < team_count; ++team)
                for (std::size_t slot = 0; slot < roster_size; ++slot) {
                    const auto &member = rosters_[team][slot];
                    const auto *actor = world_.inspect(member.body);
                    if (member.body != pilot || !member.exiting || !actor ||
                        space.height(actor->position) <= space.height(field_.rooms[team].gate) - 4.)
                        continue;
                    const double side = static_cast<double>(static_cast<int>(slot % 5) - 2) * 1.5;
                    const auto launch = field_.start_drop_launch(team, side);
                    const auto center = field_.start_drop_launch(team);
                    const double yaw = heading(space, field_.rooms[team].gate, center);
                    const auto lip = space.offset(launch, 0., 0., .6, yaw);
                    // Report the supported lip and a run-up point. The selected
                    // controller still decides whether and when to jump.
                    objects.push_back({.id = autonomous_object_id(AutonomousKind::Exit, team + 1),
                        .kind = AutonomousKind::Exit, .point = lip, .team = static_cast<int>(team),
                        .knowledge = AutonomousKnowledge::Public, .variant = 3, .use_radius = 1.5,
                        .approach = space.offset(launch, 0., 0., -3.75, yaw)});
                }
        }
        for (std::size_t i = 0; i < carts_.size(); ++i) {
            const auto &cart = carts_[i];
            if (cart.active) objects.push_back({.id = autonomous_object_id(AutonomousKind::Cart, i + 1),
                .kind = AutonomousKind::Cart, .point = cart.pose.point, .team = cart.control.owner(),
                .knowledge = AutonomousKnowledge::Public, .contested = cart.control.occupants[0] && cart.control.occupants[1],
                .use_radius = rules_.control_radius});
        }
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const auto &points = points_[i];
            objects.push_back({.id = autonomous_object_id(AutonomousKind::Site, i + 1), .kind = AutonomousKind::Site,
                .point = field_.points[i], .knowledge = points.operator_body == pilot ? AutonomousKnowledge::Public : AutonomousKnowledge::Landmark,
                .available = now() >= points.cooldown, .occupied = bool(points.operator_body),
                .interactable = phase_ == Phase::Battle && !points.operator_body,
                .variant = int(points.branch), .parent = points.operator_body == pilot ? pilot.ref : 0,
                .use_radius = rules_.points_reach});
        }
    }, [this](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
        const auto index = local_points(pilot);
        return pilot == body && index && id == autonomous_object_id(AutonomousKind::Site, *index + 1) && interact(pilot);
    }, [this](Handle pilot) {
        AutonomousMatchContext result;
        if (const auto *a = world_.inspect(pilot); a && a->faction >= 0 && a->faction < int(team_count)) {
            result.team_score = float(score_.totals[a->faction]); result.opposing_score = float(score_.totals[1-a->faction]);
            result.score_limit = float(score_.cap);
        }
        return result;
    });
    world_.set_mount_admission([this](Handle body) {
        return phase_ == Phase::Battle &&
               std::ranges::none_of(points_, [body](const auto &points) { return points.operator_body == body; });
    });
    std::vector<ChatSite> sites;
    for (std::size_t i = 0; i < field_.terminals.size(); ++i)
        sites.push_back({site_ids[i], field_.terminals[i], depot_names[i]});
    for (std::size_t i = 0; i < field_.points.size(); ++i)
        sites.push_back({switch_ids[i], field_.points[i], switch_names[i]});
    world_.set_team_chat_map("cinderlock", std::move(sites));
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            rosters_[team][slot].role = first_roles[slot];
            if (world_.allowed_spawn_role(static_cast<int>(team), roles, first_roles[slot], slot) &&
                !deploy(team, slot))
                throw std::runtime_error("Cinderlock could not fill a deployment slot.");
        }
}

bool Match::deploy(std::size_t team, std::size_t slot) {
    auto &member = rosters_[team][slot];
    const int faction = static_cast<int>(team);
    const auto role = world_.allowed_spawn_role(faction, roles, member.role, slot);
    if (!role || world_.team_spawn_paused(faction))
        return false;
    const auto position = field_.start_slot(team, slot);
    const auto q = field_.terrain.space().fermi(position);
    const double yaw = source_heading(field_.terrain.space(), {q[0], q[1]},
                                      historical_facing_degrees[team] * std::numbers::pi / 180.);
    const auto handle = world_.spawn(roles[*role], faction, position, yaw);
    if (!handle)
        return false;
    member = {handle, *role};
    return true;
}

const Match::Soldier *Match::soldier(Handle body) const {
    const auto *actor = world_.inspect(body);
    if (!actor || !actor->values.alive() || actor->faction < 0 ||
        actor->faction >= static_cast<int>(team_count))
        return nullptr;
    const auto &roster = rosters_[actor->faction];
    const auto found = std::ranges::find(roster, body, &Soldier::body);
    return found == roster.end() ? nullptr : &*found;
}

void Match::start() {
    if (phase_ != Phase::Deployment)
        return;
    phase_ = Phase::Preparation;
    gates_at_ = now() + rules_.prepare;
    for (std::size_t team = 0; team < team_count; ++team)
        for (const auto &member : rosters_[team])
            if (const auto *actor = world_.inspect(member.body);
                actor && actor->controller != Controller::Player && !world_.externally_controlled(member.body))
                world_.set_tactical_order(member.body, actor->position, 0., 0., true,
                                          TacticalOrder::Combat::Native, field_.rooms[team].gate);
}

bool Match::join(int team, std::size_t role) {
    if (team < 0 || team >= static_cast<int>(team_count) || role >= roles.size() ||
        !world_.spawn_class_allowed(team, roles[role]))
        return false;
    for (const auto &member : rosters_[team])
        if (member.role == role && take_control(member.body))
            return true;
    return false;
}

bool Match::take_control(Handle body) {
    const auto *member = soldier(body);
    if (!member || phase_ == Phase::Complete || !world_.possess(body))
        return false;
    player_team_ = world_.inspect(body)->faction;
    player_slot_ = static_cast<std::size_t>(member - rosters_[player_team_].data());
    player_fell_ = 0;
    player_released_ = false;
    start();
    return true;
}

void Match::watch() {
    world_.end_player_session();
    player_team_ = -1;
    player_fell_ = 0;
    player_released_ = false;
    start();
}

bool Match::fallen() const {
    return player_team_ >= 0 && !world_.possessed() && phase_ == Phase::Battle;
}

bool Match::release_to_hall() {
    if (!fallen() || player_released_)
        return false;
    player_released_ = true;
    return true;
}

double Match::gate_countdown() const {
    return left(gates_at_, now());
}
double Match::wave_countdown() const {
    return left(wave_at_, now());
}
double Match::pickup_cooldown(std::size_t pickup) const {
    return left(supply_ready_.at(pickup), now());
}
double Match::shutter_remaining(std::size_t berth) const {
    return left(shutters_close_.at(berth), now());
}
bool Match::pickup_ready(std::size_t pickup) const {
    return phase_ == Phase::Battle && now() >= supply_ready_.at(pickup);
}

void Match::set_visible(std::size_t prop, bool enabled) {
    world_.set_prop_enabled(world_.objects()[prop].handle, enabled);
}

void Match::announce(Signal signal, h3::Vec point, int team, std::string message) {
    notices_.push_back({signal, point, team});
    if (!message.empty()) {
        message_ = std::move(message);
        announce_until_ = now() + seconds(5);
    }
}

void Match::open_gates() {
    phase_ = Phase::Battle;
    world_.combat = true;
    wave_at_ = now() + rules_.wave;
    score_at_ = now() + rules_.residual;
    orders_at_ = now();
    for (const auto &room : field_.rooms) {
        set_visible(room.barrier, false);
        set_visible(room.second_barrier, false);
    }
    for (const auto id : field_.pickup_models)
        set_visible(id, true);
    for (std::size_t line = 0; line < carts_.size(); ++line) {
        carts_[line].pose = field_.tracks.stem[line].sample(field_.terrain.space(), 0.);
        carts_[line].ready = now() + rules_.opening[line];
    }
    announce(Signal::Start, {}, -1, "Gates open. Escort ore to the terminals.");
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
}

void Match::respawn() {
    const bool wave = now() >= wave_at_;
    if (wave)
        wave_at_ += rules_.wave;
    if (fallen() && !world_.inspect(rosters_[player_team_][player_slot_].body)) {
        if (!player_fell_)
            player_fell_ = now();
        if (now() >= player_fell_ + rules_.release_delay)
            release_to_hall();
    }
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &member = rosters_[team][slot];
            if (world_.inspect(member.body))
                continue;
            const bool player = player_team_ == static_cast<int>(team) && player_slot_ == slot;
            if (player && !player_released_)
                continue;
            if (wave && !member.retry)
                member.retry = now();
            if (!member.retry || now() < member.retry)
                continue;
            if (!deploy(team, slot)) {
                member.retry = now() + seconds(1);
                continue;
            }
            ++stats_.respawns[team];
            orders_at_ = now();
            if (player && take_control(member.body))
                ++stats_.player_respawns;
        }
}

bool Match::can_reach(const Actor &actor, h3::Vec point, double metres) const {
    const auto &space = field_.terrain.space();
    return actor.values.alive() && !actor.airborne && !actor.step_target && !actor.water.swimming() &&
           !(actor.handle == world_.possessed() && world_.player_noclip()) &&
           space.dist(actor.position, point) <= metres &&
           world_.visible_at(space.offset(actor.position, 0., 1.18, 0.), space.offset(point, 0., .84, 0.));
}

bool Match::can_throw(const Actor &actor, std::size_t fork) const {
    return !actor.mount.traveling() && !actor.action_disabled(world_.time()) &&
           can_reach(actor, field_.points[fork], rules_.points_reach);
}

std::optional<std::size_t> Match::local_points(Handle body) const {
    if (phase_ != Phase::Battle || !soldier(body))
        return {};
    const auto &actor = *world_.inspect(body);
    for (std::size_t fork = 0; fork < points_.size(); ++fork)
        if (can_reach(actor, field_.points[fork], rules_.points_reach))
            return fork;
    return {};
}

bool Match::interact(Handle body) {
    const auto fork = local_points(body);
    if (!fork)
        return false;
    auto &points = points_[*fork];
    const auto &actor = *world_.inspect(body);
    if (points.operator_body || now() < points.cooldown) return false;
    if (actor.mount.traveling()) world_.use_mount(body);
    if (!can_throw(actor, *fork))
        return false;
    world_.break_concealment(body);
    points.operator_body = body;
    points.origin = actor.position;
    points.ends = now() + rules_.points_cast;
    points.damage_clock = actor.health_regen_after;
    return true;
}

void Match::update_points() {
    const auto &space = field_.terrain.space();
    for (std::size_t i = 0; i < points_.size(); ++i) {
        auto &points = points_[i];
        if (!points.operator_body)
            continue;
        const auto *actor = world_.inspect(points.operator_body);
        const bool interrupted = !actor || !can_throw(*actor, i) ||
                                 space.dist(actor->position, points.origin) > .78 ||
                                 actor->health_regen_after > points.damage_clock;
        if (interrupted) {
            points.operator_body = {};
            points.cooldown = now() + rules_.points_stagger;
            announce(Signal::PointsCancel, field_.points[i], actor ? actor->faction : -1);
        } else if (now() >= points.ends) {
            points.operator_body = {};
            points.branch = 1 - points.branch;
            points.cooldown = now() + rules_.points_cooldown;
            ++stats_.throws[i];
            announce(Signal::PointsTurn, field_.points[i], actor->faction,
                     std::string(switch_names[i]) + " set for " +
                         depot_names[branch_depots[i][points.branch]] + ".");
            world_.reward_objective(world_.objective_credit(actor->handle), .18f);
        } else if (points.ends - now() == rules_.points_cast - 1) {
            announce(Signal::PointsStart, field_.points[i], actor->faction);
        }
    }
}

bool Match::in_control(const Actor &actor, const Cart &cart) const {
    if (!cart.active || actor.sneaking || !actor.values.alive() || actor.airborne || actor.water.swimming() ||
        (actor.handle == world_.possessed() && world_.player_noclip()))
        return false;
    const auto &space = field_.terrain.space();
    const auto point = cart.pose.point;
    return std::abs(space.height(actor.position) - space.height(point)) <= rules_.control_height &&
           space.dist(space.ground(actor.position), space.ground(point)) <= rules_.control_radius &&
           world_.visible_at(space.offset(actor.position, 0., 1.18, 0.), space.offset(point, 0., .93, 0.));
}

unsigned Match::destination(std::size_t line) const {
    if (line >= switch_count)
        return kiln_depot;
    const int branch = carts_[line].branch;
    return branch_depots[line][branch < 0 ? points_[line].branch : static_cast<unsigned>(branch)];
}

void Match::advance_cart(std::size_t line) {
    auto &cart = carts_[line];
    const auto &space = field_.terrain.space();
    const auto &stem = field_.tracks.stem[line];
    const double age = (now() - cart.start) * limits::step;
    if (line >= switch_count) {
        cart.distance = stem.length() * std::clamp(age / rules_.route_seconds[line][0], 0., 1.);
        cart.pose = stem.sample(space, cart.distance);
        return;
    }
    const double latch = stem.length() / rules_.approach_speed;
    if (cart.branch < 0 && age < latch) {
        cart.distance = age * rules_.approach_speed;
        cart.pose = stem.sample(space, cart.distance);
        return;
    }
    if (cart.branch < 0)
        cart.branch = static_cast<int>(points_[line].branch);
    const auto &branch = field_.tracks.branches[line][cart.branch];
    const double duration = rules_.route_seconds[line][cart.branch] - latch;
    const double elapsed = std::clamp(age - latch, 0., duration);
    // Blend to the branch speed over the first two seconds and preserve its full travel time.
    constexpr double blend = 2.;
    const double speed = (branch.length() - .5 * blend * rules_.approach_speed) / (duration - .5 * blend);
    const double local =
        elapsed <= blend
            ? elapsed * (rules_.approach_speed + .5 * (speed - rules_.approach_speed) * elapsed / blend)
            : .5 * blend * (rules_.approach_speed + speed) + (elapsed - blend) * speed;
    cart.distance = stem.length() + std::min(local, branch.length());
    cart.pose = branch.sample(space, local);
}

void Match::update_control(Cart &cart, std::size_t line) {
    cart.control.threshold = rules_.ownership;
    cart.control.bound = rules_.meter;
    cart.control.death_award = rules_.death_swing;
    cart.control.contested_rate = rules_.contested_step;
    cart.control.clear_rate = rules_.clear_step;
    const int before = cart.control.owner();
    std::array<unsigned, team_count> lost{};
    cart.control.occupants = {};
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            const auto body = rosters_[team][slot].body;
            const auto *actor = world_.inspect(body);
            auto &previous = cart.inside[team][slot];
            if (previous && !world_.inspect(previous))
                ++lost[team];
            previous = actor && in_control(*actor, cart) ? body : Handle{};
            if (previous) {
                ++cart.control.occupants[team];
                auto &member = rosters_[team][slot];
                if (!member.escorted && actor->controller != Controller::Player) {
                    ++stats_.bot_escorts[team];
                    member.escorted = true;
                }
            }
        }
    const int shift = static_cast<int>(cart.control.occupants[1] ? lost[0] : 0) -
                      static_cast<int>(cart.control.occupants[0] ? lost[1] : 0);
    stats_.death_swings += std::abs(shift);
    cart.control.advance(shift);
    const int owner = cart.control.owner();
    if (owner >= 0 && owner != before) {
        for (const auto member : cart.inside[owner])
            if (member)
                world_.reward_objective(world_.objective_credit(member), .26f);
        announce(Signal::Owned, cart.pose.point, owner,
                 world_.catalog().factions[owner].short_name + " controls the " + line_names[line] + ".");
    }
}

void Match::update_carts() {
    std::array<int, team_count> awards{};
    const bool residual = now() >= score_at_;
    if (residual)
        score_at_ += rules_.residual;
    for (std::size_t berth = 0; berth < shutters_close_.size(); ++berth)
        if (shutters_close_[berth] && now() >= shutters_close_[berth]) {
            shutters_close_[berth] = 0;
            announce(Signal::ShutterClose, field_.props[field_.shutters[berth]].position);
        }
    for (std::size_t line = 0; line < carts_.size(); ++line) {
        auto &cart = carts_[line];
        if (!cart.active) {
            if (now() < cart.ready)
                continue;
            cart = {};
            cart.active = true;
            cart.start = now();
            ++stats_.departures[line];
            advance_cart(line);
            cart.previous = cart.pose;
            announce(Signal::Arrival, cart.pose.point, -1,
                     std::string(line_names[line]) + " cart has departed.");
        } else {
            cart.previous = cart.pose;
            advance_cart(line);
        }
        update_control(cart, line);
        const int owner = cart.control.owner();
        if (residual && owner >= 0)
            ++awards[owner];
        const auto run = now() - cart.start;
        const auto branch = static_cast<unsigned>(std::max(0, cart.branch));
        if (run < static_cast<Tick>(rules_.route_seconds[line][branch] * 30.))
            continue;
        const auto terminal = destination(line);
        const auto berth = line < switch_count ? line * 2 + branch : 4;
        ++stats_.arrivals[line];
        ++stats_.berth_arrivals[berth];
        cart.active = false;
        cart.ready = now() + rules_.replacement;
        set_visible(field_.shutters[berth], false);
        shutters_close_[berth] = now() + rules_.berth_open;
        if (owner >= 0) {
            ++stats_.owned_arrivals[line];
            awards[owner] += rules_.delivery;
            for (const auto member : cart.inside[owner])
                if (member)
                    world_.reward_objective(world_.objective_credit(member), .84f);
        }
        const std::string label =
            owner < 0 ? std::string("Unclaimed ore") : world_.catalog().factions[owner].short_name;
        announce(Signal::Delivery, cart.pose.point, owner, label + " reached " + depot_names[terminal] + ".");
    }
    for (std::size_t berth = 0; berth < field_.shutters.size(); ++berth) {
        bool open = false;
        for (std::size_t other = 0; other < field_.shutters.size(); ++other)
            open |= field_.shutters[other] == field_.shutters[berth] && shutters_close_[other] > now();
        set_visible(field_.shutters[berth], !open);
    }
    if (!policy_event({"score"}, awards))
        score_.add(awards);
    for (std::size_t team = 0; team < team_count; ++team)
        if (!score_.complete && !warned_[team] && score_.totals[team] >= rules_.cap - match_number(world_.catalog(), "cinderlock:works", "warning_margin", 180)) {
            warned_[team] = true;
            announce(Signal::NearWin, {}, static_cast<int>(team),
                     world_.catalog().factions[team].short_name + " is nearing the ore target.");
        }
    if (score_.complete && phase_ != Phase::Complete)
        commit_result(score_.winner);
}

bool Match::policy_event(const MatchProgramEvent &event, const std::array<int, 2> &awards) {
    if (policy_.complete())
        return true;
    MatchPolicySnapshot snapshot{{score_.totals[0], score_.totals[1]}, {rules_.cap, rules_.cap}};
    snapshot.observed["award_0"] = awards[0];
    snapshot.observed["award_1"] = awards[1];
    for (const auto &cart : carts_)
        snapshot.owners.push_back(cart.control.owner());
    auto plan = policy_.plan(event, now(), snapshot);
    if (!plan)
        return false;
    std::copy(plan->scores.begin(), plan->scores.end(), score_.totals.begin());
    if (plan->state.complete)
        commit_result(plan->state.winner);
    policy_.commit(std::move(*plan));
    return true;
}

void Match::commit_result(int winner) {
    if (phase_ == Phase::Complete)
        return;
    score_.complete = true;
    score_.winner = winner;
    phase_ = Phase::Complete;
    world_.combat = false;
    announce(Signal::Result, {}, winner);
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    notices_.clear();
    if (phase_ == Phase::Deployment || phase_ == Phase::Complete)
        return;
    if (phase_ == Phase::Preparation) {
        // The raised starting rooms are intentionally disconnected until a
        // player drops to the mine floor. Keep the scripted teams waiting
        // during preparation instead of searching for impossible enemy routes.
        const bool ai = world_.ai;
        world_.ai = false;
        world_.step();
        world_.ai = ai;
        if (now() >= gates_at_)
            open_gates();
        return;
    }
    if (phase_ == Phase::Battle) {
        const auto &space = field_.terrain.space();
        for (std::size_t team = 0; team < team_count; ++team)
            for (std::size_t slot = 0; slot < roster_size; ++slot) {
                const auto &member = rosters_[team][slot];
                const auto *actor = world_.inspect(member.body);
                if (!member.exiting || !actor || actor->controller == Controller::Player || actor->airborne ||
                    world_.externally_controlled(member.body) || world_.learned_controls(member.body))
                    continue;
                const double side = static_cast<double>(static_cast<int>(slot % 5) - 2) * 1.5;
                const auto launch = field_.start_drop_launch(team, side);
                if (space.dist(actor->position, launch) < 1.2 && world_.jump(member.body))
                    orders_at_ = now();
            }
    }
    if (phase_ == Phase::Battle && now() >= orders_at_) {
        update_orders();
        orders_at_ = now() + 25;
    }
    world_.step();
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
    if (phase_ == Phase::Complete)
        return;
    update_hazards();
    update_points();
    update_carts();
    if (phase_ == Phase::Battle) {
        update_pickups();
        respawn();
    }
}

} // namespace curved::cinderlock
