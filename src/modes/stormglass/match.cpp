#include "modes/stormglass/match.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curved::stormglass {
namespace {

constexpr std::array starting_roles{5u, 3u, 0u, 2u, 1u, 4u, 0u, 1u, 2u, 5u, 3u, 4u, 0u, 2u, 1u};
constexpr std::array supply_cooldowns{ticks(45.), ticks(35.), ticks(55.)};
// Native ambient presentation, not measured source cadence. The simulation
// clock owns these non-colliding props, so pausing freezes the flash state.
constexpr Tick lightning_cycle=ticks(8.),lightning_flash=ticks(.10),lightning_echo=ticks(.20);

double remaining(Tick now, Tick due) {
    return static_cast<double>(due - std::min(now, due)) * limits::step;
}

bool casting_weapon(const Actor &actor) {
    return actor.weapon.phase != WeaponPhase::Idle && actor.weapon.phase != WeaponPhase::Recover;
}

} // namespace

Match::Match(const Catalog &catalog, const Battlefield &field, Rules rules, SpawnRosters rosters)
    : field_(field), rules_(prepared_rules(catalog, rules)), world_(catalog, field.terrain, false, teams * roster_size,
                                         std::span(field.props), false, std::move(rosters), roster_size) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (rules_.target <= 0 || !rules_.resource_period || !rules_.resurrection_wave || rules_.population_cap <= 0 ||
        rules_.seconds_to_capture <= 0. || rules_.abandoned_decay_seconds <= 0.)
        throw std::invalid_argument("Invalid Stormglass match rules");
    world_.set_combat_battlefield(session_id);
    policy_.bind(catalog, "stormglass:reach");
    policy_.parameter("target", rules_.target);
    pickup_effects_.bind(world_, "stormglass:reach");
    world_.reinforce_rate = 0.;
    world_.combat = false;
    world_.enable_battleground_stealth();
    world_.set_autonomous_object_handlers([this](Handle pilot, Handle, std::vector<AutonomousObject> &objects) {
        if(phase_==Phase::Battle)for(int team=0;team<teams;++team)
            for(std::size_t slot=0;slot<roster_size;++slot) {
                const auto &fighter=rosters_[team][slot];
                if(fighter.body!=pilot || fighter.launched)continue;
                const double lane=(static_cast<int>(slot%5)-2)*3.;
                objects.push_back({.id=autonomous_object_id(AutonomousKind::Exit,team+1),
                    .kind=AutonomousKind::Exit,
                    .point=field_.starts[team].point(field_.terrain.space(),lane,launch_floor,14.25),
                    .team=team,.knowledge=AutonomousKnowledge::Public,.variant=3,.use_radius=1.5,
                    .approach=field_.starts[team].point(field_.terrain.space(),lane,launch_floor,10.5)});
            }
        for (std::size_t i = 0; i < courts_.size(); ++i) {
            const auto &court = courts_[i];
            objects.push_back({.id = autonomous_object_id(AutonomousKind::Site, i + 1), .kind = AutonomousKind::Site,
                .point = field_.courts[i], .team = court.owner, .knowledge = AutonomousKnowledge::Public,
                .contested = court.contested(), .progress = float(std::abs(court.control)), .use_radius = rules_.capture_radius});
            objects.push_back({.id = autonomous_object_id(AutonomousKind::Stand, i + 1), .kind = AutonomousKind::Stand,
                .point = field_.courts[i], .team = court.owner, .knowledge = AutonomousKnowledge::Public,
                .available = court.owner >= 0, .use_radius = rules_.interact_radius});
        }
        AutonomousObject flag{.id = autonomous_object_id(AutonomousKind::Flag, 1), .kind = AutonomousKind::Flag,
            .point = flag_.point, .team = flag_.team, .knowledge = AutonomousKnowledge::Landmark,
            .available = flag_.carrier == pilot || flag_.state == FlagState::Center || flag_.state == FlagState::Dropped,
            .occupied = channel_ && channel_->actor == pilot, .carried = bool(flag_.carrier), .dropped = flag_.state == FlagState::Dropped,
            .interactable = phase_ == Phase::Battle && !channel_ && now() >= flag_.pickup_at,
            .parent = channel_ && channel_->actor == pilot ? pilot.ref : 0, .use_radius = rules_.interact_radius};
        if (flag_.carrier && flag_.carrier != pilot) flag.knowledge = AutonomousKnowledge::Local;
        if (flag_.carrier == pilot || (channel_ && channel_->actor == pilot)) flag.knowledge = AutonomousKnowledge::Public;
        objects.push_back(flag);
    }, [this](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
        return pilot == body && id == autonomous_object_id(AutonomousKind::Flag, 1) && interact(pilot);
    }, [this](Handle pilot) {
        AutonomousMatchContext result;
        if (const auto *a = world_.inspect(pilot); a && a->faction >= 0 && a->faction < teams) {
            result.team_score = float(scores_[a->faction]); result.opposing_score = float(scores_[1-a->faction]);
            result.score_limit = float(rules_.target); result.carrying = flag_.carrier == pilot;
        }
        return result;
    });
    world_.set_mount_admission([this](Handle body) {
        return (phase_ == Phase::Battle || phase_ == Phase::Preparation) && body != flag_.carrier && (!channel_ || body != channel_->actor);
    });
    std::vector<ChatSite> sites;
    for (std::size_t i = 0; i < landmarks.size(); ++i)
        sites.push_back({landmarks[i].id, field_.courts[i], std::string(site_name(i))});
    sites.push_back({"signal", field_.flag_home, "Central signal"});
    world_.set_team_chat_map("stormglass", std::move(sites));
    flag_.point = field_.flag_home;
    for(std::size_t i=0;i<field_.props.size();++i)if(field_.props[i].visual.starts_with("stormglass:rift_arc")) {
        const auto handle=world_.objects().at(i).handle;
        if(!world_.set_prop_enabled(handle,false))throw std::runtime_error("Could not bind native ambient lightning");
        lightning_.push_back({handle,(17+lightning_.size()*37)%lightning_cycle,false});
    }
    for (int team = 0; team < teams; ++team)
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &fighter = rosters_[team][slot];
            fighter.role = static_cast<std::size_t>(match_table(catalog, session_id, "starting_roles", slot, starting_roles[slot]));
            fighter.last = field_.landings[team];
            if (world_.allowed_spawn_role(team, roles, fighter.role, slot) && !deploy(team, slot, false))
                throw std::runtime_error("Could not deploy Stormglass fighter " + std::to_string(slot + 1));
        }
}

bool Match::deploy(int team, std::size_t slot, bool wave) {
    auto &fighter = rosters_[team][slot];
    const auto role = world_.allowed_spawn_role(team, roles, fighter.role, slot);
    if (!role)
        return false;
    const auto &space = field_.terrain.space();
    const int yard = wave ? respawn_site(team, fighter.last) : -1;
    const bool shelf = yard < 0;
    auto point = shelf ? field_.launch_slot(team, slot) : field_.yards[yard];
    if (!shelf) {
        const double x = (static_cast<int>(slot % 5) - 2) * 1.69;
        const double z = (static_cast<int>(slot / 5) - 1) * 1.78;
        point = field_.terrain.surface(space.offset(point, x, 0, z));
    }
    const auto yaw = shelf ? field_.starts[team].yaw : field_.heading(point, field_.flag_home);
    const auto handle = world_.spawn(roles[*role], team, point, yaw);
    if (!handle)
        return false;
    const auto at = world_.inspect(handle)->position;
    if (space.dist(at, point) > (wave ? 9. : 1.6)) {
        world_.withdraw_actor(handle);
        return false;
    }
    fighter.body = handle;
    fighter.role = *role;
    fighter.last = at;
    fighter.launched = !shelf;
    if (wave) {
        ++stats_.respawns;
        stats_.yard_respawns += yard >= 0;
        if (player_team_ == team && player_slot_ == slot)
            world_.possess(handle);
    }
    return true;
}

Handle Match::fighter(int team, std::size_t index) const {
    return world_.valid_faction(team) && index < roster_size ? rosters_[team][index].body : Handle{};
}

const Match::Fighter *Match::find(Handle handle) const {
    const auto *actor = world_.inspect(handle);
    if (!actor || !world_.valid_faction(actor->faction))
        return nullptr;
    const auto &roster = rosters_[actor->faction];
    const auto found = std::ranges::find(roster, handle, &Fighter::body);
    return found != roster.end() ? &*found : nullptr;
}

bool Match::join(int team, std::size_t role) {
    if (!world_.valid_faction(team) || role >= roles.size())
        return false;
    for (const auto &soldier : rosters_[team])
        if (soldier.role == role && world_.inspect(soldier.body))
            return possess(soldier.body);
    return false;
}

bool Match::possess(Handle handle) {
    const auto *entry = find(handle);
    if (!entry || phase_ == Phase::Complete || !world_.possess(handle))
        return false;
    player_team_ = world_.inspect(handle)->faction;
    player_slot_ = static_cast<std::size_t>(entry - rosters_[player_team_].data());
    prepare();
    return true;
}

void Match::watch() {
    world_.end_player_session();
    player_team_ = -1;
    prepare();
}

void Match::prepare() {
    if (phase_ != Phase::Deployment)
        return;
    phase_ = Phase::Preparation;
    start_at_ = now() + rules_.preparation;
    for (auto &roster : rosters_)
        for (const auto &fighter : roster)
            if (const auto *actor = world_.inspect(fighter.body))
                world_.set_tactical_order(fighter.body, actor->position, 0., 0., true);
}

void Match::open() {
    phase_ = Phase::Battle;
    world_.combat = true;
    score_at_ = now() + rules_.resource_period;
    wave_at_ = now() + rules_.resurrection_wave;
    for (const auto gate : field_.gates)
        show(gate, false);
    for (const auto bubble : field_.bubbles)
        show(bubble, false);
    for (const auto supply : field_.supply_models)
        show(supply, true);
    events_.push_back({Cue::Start});
    order_bots();
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
}

void Match::show(std::size_t prop, bool enabled) {
    world_.set_prop_enabled(world_.objects().at(prop).handle, enabled);
}

void Match::color(std::size_t prop, int team) {
    world_.set_prop_faction(world_.objects().at(prop).handle, team);
}

double Match::countdown() const {
    return phase_ == Phase::Preparation ? remaining(now(), start_at_) : 0.;
}
double Match::respawn_remaining() const {
    return player_team_ >= 0 && !world_.possessed() && phase_ == Phase::Battle ? remaining(now(), wave_at_) : 0.;
}

int Match::owned(int team) const {
    return static_cast<int>(std::ranges::count(courts_, team, &SignalCourt::owner));
}

int Match::closest_owned(int team, h3::Vec from) const {
    double best = std::numeric_limits<double>::infinity();
    int site = -1;
    for (std::size_t i = 0; i < courts_.size(); ++i)
        if (courts_[i].owner == team)
            if (const auto distance = field_.terrain.space().dist(from, field_.courts[i]); distance < best) {
                best = distance;
                site = static_cast<int>(i);
            }
    return site;
}

std::optional<h3::Vec> Match::waiting_at() const {
    if (player_team_ < 0 || world_.possessed()) return {};
    const int site = respawn_site(player_team_, rosters_[player_team_][player_slot_].last);
    return site >= 0 ? field_.yards[site] : field_.landings[player_team_];
}

int Match::respawn_site(int team, h3::Vec from) const {
    double best = std::numeric_limits<double>::infinity();
    int site = -1;
    for (std::size_t i = 0; i < courts_.size(); ++i)
        if (courts_[i].owner == team && courts_[i].population[1 - team] == 0)
            if (const auto distance = field_.terrain.space().dist(from, field_.yards[i]); distance < best) {
                best = distance;
                site = static_cast<int>(i);
            }
    return site;
}

bool Match::foot_near(const Actor &actor, h3::Vec point, double radius) const {
    return !actor.airborne && !actor.step_target && field_.terrain.space().dist(actor.position, point) <= radius;
}

void Match::record_positions() {
    const auto &space = field_.terrain.space();
    for (int team = 0; team < teams; ++team)
        for (auto &soldier : rosters_[team]) {
            const auto *actor = world_.inspect(soldier.body);
            if (!actor)
                continue;
            const auto position = actor->position;
            if (space.height(position) < void_height) {
                if (flag_.carrier == soldier.body)
                    reset_flag(true);
                if (world_.kill(soldier.body))
                    ++stats_.void_deaths;
                continue;
            }
            if (actor->airborne)
                continue;
            soldier.last = position;
            const auto &launch = field_.starts[team];
            if (space.height(position) < space.height(launch.origin) + launch_floor - 2.) {
                // Retire the observed ledge as soon as the fighter has landed
                // below the shelf. Use the same height test as the departure
                // statistic so scripting cannot keep routing back up to it.
                soldier.launched = true;
                if (!soldier.away) {
                    soldier.away = true;
                    ++stats_.departed[team];
                }
            }
            if (!soldier.reached_flag && space.dist(position, field_.flag_home) < 8.) {
                soldier.reached_flag = true;
                ++stats_.visits_to_flag[team];
            }
            if (flag_.carrier == soldier.body && world_.supported(position, .22))
                flag_footing_ = position;
        }
}

void Match::count_control() {
    const auto &space = field_.terrain.space();
    for (std::size_t i = 0; i < courts_.size(); ++i) {
        auto &court = courts_[i];
        court.population.fill(0);
        for (int team = 0; team < teams; ++team)
            for (auto &fighter : rosters_[team])
                if (const auto *a = world_.inspect(fighter.body); a && !a->sneaking && a->camouflage_until <= world_.time() &&
                    foot_near(*a, field_.courts[i], rules_.capture_radius) &&
                    std::abs(space.height(a->position) - space.height(field_.courts[i])) <= rules_.capture_height) {
                    ++court.population[team];
                    if (!fighter.visited[i]) {
                        fighter.visited[i] = true;
                        ++stats_.visitors[i];
                    }
                }
        const int advantage = std::clamp(court.population[0] - court.population[1], -rules_.population_cap,
                                         rules_.population_cap);
        if (advantage) {
            const auto delta = limits::step * advantage / (rules_.population_cap * rules_.seconds_to_capture);
            court.control = std::clamp(court.control + delta, -1., 1.);
        } else if (court.owner < 0 && !court.contested()) {
            const auto decay = limits::step / rules_.abandoned_decay_seconds;
            court.control = std::copysign(std::max(0., std::abs(court.control) - decay), court.control);
        }
        if ((court.owner == 0 && court.control <= 1e-9) || (court.owner == 1 && court.control >= -1e-9)) {
            court.owner = -1;
            ++stats_.neutralizations;
            for(const auto mast:field_.masts[i])color(mast, -1);
            color(field_.waystones[i], -1);
            events_.push_back({Cue::Neutralized, -1, static_cast<int>(i)});
        }
        const int claim = court.control >= 1. - 1e-9 ? 0 : court.control <= -1. + 1e-9 ? 1 : -1;
        if (claim >= 0 && court.owner != claim) {
            court.control = claim == 0 ? 1. : -1.;
            court.owner = claim;
            ++stats_.captures;
            for(const auto mast:field_.masts[i])color(mast, claim);
            color(field_.waystones[i], claim);
            events_.push_back({Cue::Taken, claim, static_cast<int>(i)});
        }
    }
}

FlagAction Match::flag_action(Handle body) const {
    if (phase_ != Phase::Battle || !find(body))
        return FlagAction::None;
    const auto &actor = *world_.inspect(body);
    if (flag_.carrier == body)
        return !actor.airborne && !actor.step_target ? FlagAction::Drop : FlagAction::None;
    if (channel_ && channel_->actor == body)
        return FlagAction::Cancel;
    if (channel_ || now() < flag_.pickup_at || actor.action_disabled(world_.time()) ||
        casting_weapon(actor) || actor.attack_flash > 0. ||
        (flag_.state != FlagState::Center && flag_.state != FlagState::Dropped) ||
        !foot_near(actor, flag_.point, rules_.interact_radius))
        return FlagAction::None;
    const auto &space = field_.terrain.space();
    if (!world_.visible_at(space.offset(actor.position, 0, 1.15, 0), space.offset(flag_.point, 0, .90, 0)))
        return FlagAction::None;
    return FlagAction::PickUp;
}

bool Match::interact(Handle body) {
    switch (flag_action(body)) {
    case FlagAction::PickUp: {
        const auto &actor = *world_.inspect(body);
        if (actor.mount.traveling()) world_.use_mount(body);
        channel_ = FlagChannel{body, actor.position, now(), now() + rules_.pickup, actor.health_regen_after};
        ++stats_.channels;
        return true;
    }
    case FlagAction::Cancel:
        cancel_channel();
        return true;
    case FlagAction::Drop:
        drop_flag(flag_footing_);
        return true;
    case FlagAction::None:
        return false;
    }
    return false;
}

void Match::cancel_channel() {
    if (!channel_)
        return;
    channel_.reset();
    flag_.pickup_at = now() + rules_.retry;
    ++stats_.interrupts;
}

void Match::drop_flag(h3::Vec point) {
    if (!world_.supported(point, .22) || field_.terrain.space().height(point) < void_height) {
        reset_flag(true);
        return;
    }
    const auto former = flag_.team;
    flag_ = {.state = FlagState::Dropped, .point = point, .ready_at = now() + rules_.auto_return,
             .pickup_at = now() + rules_.retry};
    ++stats_.drops;
    events_.push_back({Cue::FlagDropped, former});
}

void Match::reset_flag(bool notify) {
    cancel_channel();
    flag_ = {.point = field_.flag_home};
    if (notify) {
        ++stats_.returns;
        events_.push_back({Cue::FlagReturned});
    }
}

void Match::update_flag() {
    const auto &space = field_.terrain.space();
    if ((flag_.state == FlagState::Dropped || flag_.state == FlagState::Resetting) && now() >= flag_.ready_at)
        reset_flag(true);
    if (channel_) {
        const auto *actor = world_.inspect(channel_->actor);
        if (!actor || !foot_near(*actor, flag_.point, rules_.interact_radius) || actor->mount.traveling() ||
            actor->action_disabled(world_.time()) || casting_weapon(*actor) || actor->attack_flash > 0. ||
            (actor->ability_gesture.until > world_.time() && actor->ability_gesture.start >= channel_->began * limits::step) ||
            actor->health_regen_after != channel_->damage_stamp || space.dist(actor->position, channel_->start) > rules_.channel_drift) {
            cancel_channel();
        } else if (now() >= channel_->finishes) {
            flag_ = {FlagState::Carried, actor->position, actor->handle, actor->faction};
            flag_footing_ = actor->position;
            channel_.reset();
            world_.break_concealment(actor->handle);
            ++stats_.takes;
            events_.push_back({Cue::FlagPicked, actor->faction});
        }
    }
    if (flag_.state != FlagState::Carried)
        return;
    const auto *carrier = world_.inspect(flag_.carrier);
    if (!carrier) {
        drop_flag(flag_footing_);
        return;
    }
    flag_.point = carrier->position;
    if (carrier->sneaking || carrier->camouflage_until > world_.time())
        world_.break_concealment(carrier->handle);
    const int team = carrier->faction;
    const int site = closest_owned(team, carrier->position);
    if (site < 0 || !foot_near(*carrier, field_.courts[site], rules_.delivery_radius))
        return;
    const int before = scores_[team];
    score(team, rules_.delivery[owned(team)], "delivery");
    const int award = scores_[team] - before;
    ++stats_.deliveries;
    events_.push_back({Cue::Delivered, team, site, award});
    flag_ = {.state = FlagState::Resetting, .point = field_.flag_home, .ready_at = now() + rules_.delivery_reset};
}

bool Match::supply_available(std::size_t index) const {
    return (phase_ == Phase::Battle || phase_ == Phase::Complete) && index < supply_ready_.size() && now() >= supply_ready_[index];
}

void Match::update_supplies() {
    pickup_effects_.step();
    for (std::size_t i = 0; i < caches.size(); ++i) {
        if (!supply_available(i))
            continue;
        const auto handle = world_.objects()[field_.supply_models[i]].handle;
        world_.set_prop_enabled(handle, true);
        Handle taker;
        for (const auto &roster : rosters_)
            for (const auto &fighter : roster)
                if (const auto *actor = world_.inspect(fighter.body); actor && foot_near(*actor, field_.supplies[i], rules_.supply_radius) &&
                    (!taker || actor->handle.ref < taker.ref))
                    taker = actor->handle;
        if (!taker)
            continue;
        constexpr std::array pickup_keys{"swiftness", "renewal", "fury"};
        const auto key = match_label(world_.catalog(), "stormglass:reach", "pickup_" + std::to_string(static_cast<std::size_t>(caches[i].type)), pickup_keys[static_cast<std::size_t>(caches[i].type)]);
        const bool composed = pickup_effects_.has(key);
        if (composed && !pickup_effects_.apply(key, taker)) continue;
        const auto &actor = *world_.inspect(taker);
        if (!composed) switch (caches[i].type) {
        case Supply::Swiftness:
            world_.add_modifier(taker, {"stormglass:swiftness", Value::MoveSpeed, 0., 1.5, now() + ticks(9.)});
            break;
        case Supply::Renewal:
            world_.restore_value(taker, Value::HealthCurrent, actor.values.effective(Value::MaxHealth) * .40);
            world_.restore_value(taker, Value::ManaCurrent, actor.values.effective(Value::MaxMana) * .35);
            world_.restore_value(taker, Value::StaminaCurrent, actor.values.effective(Value::MaxStamina) * .55);
            break;
        case Supply::Fury:
            world_.add_modifier(taker, {"stormglass:fury", Value::DamageMultiplier, 0., 1.24, now() + ticks(22.)});
            break;
        }
        world_.set_prop_enabled(handle, false);
        supply_ready_[i] = now() + supply_cooldowns[static_cast<std::size_t>(caches[i].type)];
        ++stats_.pickups;
        events_.push_back({Cue::Supply, actor.faction, static_cast<int>(i)});
    }
}

void Match::score(int team, int points, std::string_view kind) {
    if (phase_ != Phase::Complete && !policy_event({"award", team, -1, unsigned(std::max(0, points)), kind}))
        scores_[team] += std::clamp(points, 0, rules_.target - scores_[team]);
}

void Match::check_result() {
    if (phase_ == Phase::Complete || policy_event({"result"}))
        return;
    if (scores_[0] < rules_.target && scores_[1] < rules_.target)
        return;
    commit_result(scores_[0] > scores_[1] ? 0 : scores_[1] > scores_[0] ? 1 : -1);
}

bool Match::policy_event(const MatchProgramEvent &event) {
    if (policy_.complete())
        return true;
    MatchPolicySnapshot snapshot{{scores_[0], scores_[1]}, {rules_.target, rules_.target}};
    for (const auto &court : courts_)
        snapshot.owners.push_back(court.owner);
    snapshot.observed["owned_0"] = owned(0);
    snapshot.observed["owned_1"] = owned(1);
    auto plan = policy_.plan(event, now(), snapshot);
    if (!plan)
        return false;
    std::copy(plan->scores.begin(), plan->scores.end(), scores_.begin());
    if (plan->state.complete)
        commit_result(plan->state.winner);
    policy_.commit(std::move(*plan));
    return true;
}

void Match::commit_result(int winner) {
    if (phase_ == Phase::Complete)
        return;
    winner_ = winner;
    phase_ = Phase::Complete;
    world_.combat = false;
    world_.player_intent({.target = {}, .cancelled = true});
    events_.push_back({Cue::Result, winner_});
}

void Match::update_lightning() {
    const Tick age=phase_==Phase::Battle?now()-start_at_:0;
    for(auto &flash:lightning_) {
        const auto phase=(age+flash.offset)%lightning_cycle;
        const bool enabled=phase_==Phase::Battle&&(phase<lightning_flash||(phase>=lightning_echo&&phase<lightning_echo+lightning_flash));
        if(enabled!=flash.enabled) {
            if(!world_.set_prop_enabled(flash.prop,enabled))throw std::runtime_error("Ambient lightning binding expired");
            flash.enabled=enabled;
        }
    }
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    events_.clear();
    if (phase_ == Phase::Complete || phase_ == Phase::Deployment)
        return;
    world_.step();
    if (phase_ == Phase::Preparation) {
        if (now() >= start_at_) {
            open();
            update_lightning();
        } else if (const auto left = start_at_ - now(); left <= ticks(3.) && left % ticks(1.) == 0)
            events_.push_back({Cue::Countdown, -1, -1, static_cast<int>(left / ticks(1.))});
        return;
    }
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
    if (phase_ == Phase::Complete) {
        update_lightning();
        return;
    }
    update_lightning();
    record_positions();
    count_control();
    update_flag();
    if (now() >= score_at_) {
        for (int team = 0; team < teams; ++team)
            score(team, rules_.resources[owned(team)]);
        ++stats_.resource_ticks;
        score_at_ += rules_.resource_period;
    }
    check_result();
    if (phase_ == Phase::Complete) {
        update_lightning();
        return;
    }
    if (now() >= wave_at_) {
        for (int team = 0; team < teams; ++team)
            for (std::size_t i = 0; i < roster_size; ++i)
                if (!world_.inspect(rosters_[team][i].body))
                    deploy(team, i, true);
        wave_at_ += rules_.resurrection_wave;
    }
    update_supplies();
    if (now() % ticks(.3) == 0 && world_.ai)
        for (const auto &roster : rosters_)
            for (const auto &fighter : roster)
                if (const auto *a = world_.inspect(fighter.body); a && a->ai && !world_.externally_controlled(fighter.body) && a->controller != Controller::Player &&
                    flag_action(fighter.body) == FlagAction::PickUp && interact(fighter.body))
                    world_.set_tactical_order(a->handle, a->position, 0., 3., true);
    if (now() % ticks(1.) == 0)
        order_bots();
}

} // namespace curved::stormglass
