#include "modes/valley/match.hpp"
#include "modes/valley/landform.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace curved::valley {
namespace {
// Center, east and west companies, then the reserve. Every company can
// fight at range, defend a position and heal.
constexpr std::array<unsigned, field_size> opening_roles{
    3, 2, 1, 0, 4, 5, 0, 3, 1, 2, 4, 0, 5, 1, 3, 4, 2, 0,
    2, 3, 0, 1, 1, 4, 5, 0,
    0, 1, 2, 5, 4, 3, 2, 1,
    2, 1, 3, 4, 5, 0};
constexpr std::array general_units{"valley:halvek", "valley:sereva"};
constexpr const char *tower_wards = "valley:tower-wards";
constexpr std::uint64_t guard_recovery = 45 * 30;
constexpr std::array chat_landmarks{
    std::pair{"Driftstone Cemetery", "driftstone"}, std::pair{"Coppervein Mine", "coppervein"},
    std::pair{"Emberdeep Mine", "emberdeep"}, std::pair{"Pinewatch Tower", "pinewatch"},
    std::pair{"Whitecap Tower", "whitecap"}, std::pair{"Icefall Cemetery", "icefall"},
    std::pair{"Ashdrift Cemetery", "ashdrift"}};

double cave_lane(std::size_t slot) {
    return (static_cast<int>(slot % 8) - 3.5) * 2.07;
}

double approach_contact(std::size_t slot) {
    if (slot < 18)
        return 12;
    return slot < 34 ? 6.5 : 8.5;
}
int spend_reinforcements(TeamStatus &team, int amount) {
    const int previous = team.reinforcements;
    if (team.reinforcements != unlimited_reinforcements)
        team.reinforcements = std::max(0, team.reinforcements - amount);
    return previous - team.reinforcements;
}
} // namespace

std::uint64_t assault_duration(SiteKind kind) {
    switch (kind) {
    case SiteKind::Graveyard:
        return 15 * 30;
    case SiteKind::Tower:
        return 25 * 30;
    case SiteKind::Mine:
        return 10 * 30;
    }
    return 0;
}

Match::Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters)
    : field_(field), world_(catalog, field.terrain, false,
                            2 * (field_size + 6) + 4 * static_cast<unsigned>(field.sites.size()),
                            std::span(field.props), false, std::move(rosters)) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    world_.set_combat_battlefield("valley:rimegate");
    policy_.bind(catalog, "valley:rimegate");
    place_stable_mounts(world_, field.mounts, mounts_faction);
    world_.reinforce_rate = 0;
    world_.combat = false;
    world_.enable_battleground_stealth();
    world_.set_mount_admission([this](Handle body) {
        if (body == world_.possessed() && interacting_) return false;
        return std::ranges::none_of(controls_, [body](const auto &site) {
            return site.claimant == body && site.channelled > 0;
        });
    });
    world_.set_autonomous_object_handlers([this](Handle pilot, Handle, std::vector<AutonomousObject> &objects) {
        const auto *actor = world_.inspect(pilot);
        if (!actor || actor->faction < 0 || actor->faction >= team_count) return;
        for (std::size_t i = 0; i < controls_.size(); ++i) {
            const auto &state = controls_[i];
            AutonomousObject object{.id = autonomous_object_id(AutonomousKind::Site, i + 1),
                .kind = AutonomousKind::Site, .point = field_.sites[i].flag, .team = state.active_owner(),
                .knowledge = AutonomousKnowledge::Public, .available = !state.destroyed,
                .occupied = bool(state.claimant), .contested = state.contested,
                .interactable = countdown() <= 0 && result_.reason == EndReason::Running && can_take(i, actor->faction),
                .progress = static_cast<float>(double(state.channelled) / std::max<std::uint64_t>(1, tuning_ticks("channel_ticks", channel_ticks))),
                .variant = static_cast<int>(field_.sites[i].kind), .use_radius = tuning("flag_reach", flag_reach)};
            objects.push_back(object);
        }
    }, [this](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
        const auto *actor = world_.inspect(pilot);
        if (pilot != body || !actor || actor->faction < 0 || actor->faction >= team_count || countdown() > 0 ||
            result_.reason != EndReason::Running) return false;
        for (std::size_t i = 0; i < controls_.size(); ++i)
            if (id == autonomous_object_id(AutonomousKind::Site, i + 1)) return can_take(i, actor->faction) && within_flag(*actor, i);
        return false;
    }, [this](Handle pilot) {
        AutonomousMatchContext result;
        const auto *actor = world_.inspect(pilot);
        if (actor && actor->faction >= 0 && actor->faction < team_count) {
            result.team_score = static_cast<float>(teams_[actor->faction].reinforcements);
            result.opposing_score = static_cast<float>(teams_[1 - actor->faction].reinforcements);
            result.score_limit = static_cast<float>(teams_[actor->faction].reinforcement_cap);
        }
        return result;
    });
    std::vector<ChatSite> chat_sites{
        {"northwatch", field_.strongholds[0].general, "Northwatch Keep"},
        {"cinderhold", field_.strongholds[1].general, "Cinderhold"},
        {"frostbrook_bridge", field_.terrain.space().from_fermi(frostbrook_bridge_east, 0, frostbrook_floor + .085),
         "Frostbrook bridge"}};
    for (const auto &site : field_.sites)
        for (const auto &[name, id] : chat_landmarks)
            if (site.name == name)
                chat_sites.push_back({id, site.flag, site.name});
    world_.set_team_chat_map("rimegate", std::move(chat_sites));
    for (const auto &site : field.sites)
        controls_.push_back({.owner = site.owner,
                             .income_at = site.kind == SiteKind::Mine && site.owner >= 0 ? tuning_ticks("mine_ticks", mine_ticks) : 0});

    for (int team = 0; team < team_count; ++team) {
        const auto &home = field_.strongholds[team];
        const auto &start = field_.starts[team];
        auto &status = teams_[team];
        status.reinforcements = status.reinforcement_cap = static_cast<int>(tuning("initial_reinforcements", initial_reinforcements));
        const int guards = guard_faction(team);
        status.captain = officer("core:oathkeeper", guards, home.captain, 10, 305, 1.35);
        status.general = post_officer(general_definition(team), guards, home.general, 9.5);
        for (std::size_t i = 0; i < status.marshals.size(); ++i)
            status.marshals[i] = officer(i % 2 ? "core:archer" : "core:swordsman", guards,
                                         home.marshal_posts[i], 7.5, 148, 1.12);
        update_general(team);
        for (std::size_t i = 0; i < field_size; ++i) {
            const auto origin = start.point(field_.terrain, cave_lane(i), -11. - 2.9 * (i / 8));
            auto &troop = troops_[team][i];
            troop.last_position = origin;
            troop.base = playable_roles[static_cast<unsigned>(tuning_table("starting_roles", i, opening_roles[i]))];
            const auto role = world_.allowed_spawn_role(team, playable_roles, static_cast<unsigned>(tuning_table("starting_roles", i, opening_roles[i])), i);
            if (!role) {
                troop.ready = 1;
                continue;
            }
            troop.base = playable_roles[*role];
            troop.body = world_.spawn(troop.base, team, origin, start.heading(field_.terrain, origin));
            if (!troop.body)
                throw std::runtime_error("Could not deploy " + world_.catalog().factions[team].short_name +
                                         " soldier " + std::to_string(i + 1));
            troop.last_position = world_.inspect(troop.body)->position;
        }
    }
    for (std::size_t i = 0; i < controls_.size(); ++i)
        deploy_guards(i);
    update_orders();
}

bool Match::set_reinforcements(int team, int amount) {
    if (team < 0 || team >= team_count || amount < unlimited_reinforcements)
        return false;
    teams_[team].reinforcements = teams_[team].reinforcement_cap = amount;
    return true;
}

const UnitDef &Match::general_definition(int team) const {
    return world_.catalog().units.at(general_units.at(team));
}

Handle Match::post_officer(const UnitDef &definition, int team, h3::Vec post, double leash) {
    const auto footing = world_.walking_surface(post, post, definition.radius).value_or(post);
    const auto body = world_.spawn(definition.id, team, footing, {}, ActorRole::Npc);
    if (!body || !world_.set_tactical_order(body, footing, leash))
        throw std::runtime_error("Could not deploy " + definition.name);
    return body;
}

Handle Match::officer(const std::string &base, int team, h3::Vec post, double leash, double health,
                      double damage) {
    const auto &definition = world_.catalog().units.at(base);
    const auto body = post_officer(definition, team, post, leash);
    if (!world_.set_value(body, Value::MaxHealth, health) ||
        !world_.restore_value(body, Value::HealthCurrent, health) ||
        !world_.set_value(body, Value::DamageMultiplier, damage))
        throw std::runtime_error("Could not set officer values for " + definition.name);
    return body;
}

bool Match::join(int team, std::string_view role) {
    if (team < 0 || team >= team_count || result_.reason != EndReason::Running || !world_.spawn_class_allowed(team, role))
        return false;
    if (team == player_team_ && role == player_role())
        return true;

    const auto *previous = world_.inspect(world_.possessed());
    const auto &space = field_.terrain.space();
    std::optional<std::size_t> live, waiting;
    double closest = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < field_size; ++i) {
        const auto &troop = troops_[team][i];
        if (troop.base != role)
            continue;
        if (const auto *actor = world_.inspect(troop.body)) {
            const auto distance = previous ? space.dist(previous->position, actor->position) : 0.;
            if (distance < closest) {
                closest = distance;
                live = i;
            }
        } else if (!waiting || troop.ready < troops_[team][*waiting].ready)
            waiting = i;
    }
    if (live)
        return take_control(troops_[team][*live].body);
    if (!waiting)
        return false;
    observe();
    player_team_ = team;
    player_slot_ = *waiting;
    return true;
}

std::optional<std::size_t> Match::field_slot(Handle body) const {
    const auto *actor = world_.inspect(body);
    if (!actor || actor->faction < 0 || actor->faction >= team_count)
        return {};
    const auto &roster = troops_[actor->faction];
    const auto found = std::find_if(roster.begin(), roster.end(), [body](const Soldier &s) { return s.body == body; });
    return found == roster.end() ? std::nullopt
                                 : std::optional{static_cast<std::size_t>(found - roster.begin())};
}

bool Match::can_control(Handle body) const {
    return result_.reason == EndReason::Running && field_slot(body).has_value();
}

bool Match::take_control(Handle body) {
    const auto slot = field_slot(body);
    if (!slot || result_.reason != EndReason::Running)
        return false;
    const int team = world_.inspect(body)->faction;
    if (body != world_.possessed() && !world_.possess(body))
        return false;
    player_team_ = team;
    player_slot_ = *slot;
    cancel_interaction();
    update_orders();
    return true;
}

void Match::observe() {
    world_.end_player_session();
    player_team_ = -1;
    player_slot_ = 0;
    cancel_interaction();
    if (result_.reason == EndReason::Running)
        update_orders();
}

std::string_view Match::player_role() const {
    return player_team_ < 0 ? std::string_view{} : std::string_view{troops_[player_team_][player_slot_].base};
}

double Match::countdown() const {
    const auto tick = world_.stats().ticks;
    return tick < tuning_ticks("preparation_ticks", battleground_preparation_ticks) ? (tuning_ticks("preparation_ticks", battleground_preparation_ticks) - tick) * limits::step : 0.;
}

unsigned Match::field_alive(int team) const {
    return static_cast<unsigned>(
        std::count_if(troops_.at(team).begin(), troops_.at(team).end(),
                      [&](const Soldier &s) { return world_.inspect(s.body) != nullptr; }));
}

double Match::respawn_remaining() const {
    if (player_team_ < 0 || world_.possessed() || result_.reason != EndReason::Running)
        return 0;
    const auto ready = troops_[player_team_][player_slot_].ready;
    return ready > world_.stats().ticks ? (ready - world_.stats().ticks) * limits::step : 0;
}

bool Match::within_flag(const Actor &actor, std::size_t index) const {
    const auto &space = field_.terrain.space();
    const auto flag = field_.sites[index].flag;
    return !actor.airborne && -space.dot(actor.position, flag) <= space.distance_limit(tuning("flag_reach", flag_reach)) &&
           std::abs(space.height(actor.position) - space.height(flag)) < 2.0 &&
           world_.visible_at(space.offset(actor.position, 0, 1.35, 0), space.offset(flag, 0, 1.45, 0));
}

bool Match::can_take(std::size_t site, int team) const {
    const auto &control = controls_[site];
    return !control.destroyed && (control.assault >= 0 ? control.assault != team : control.owner != team);
}

std::optional<std::size_t> Match::nearby_flag() const {
    const auto *actor = world_.inspect(world_.possessed());
    if (!actor || countdown() > 0 || result_.reason != EndReason::Running)
        return {};
    std::optional<std::size_t> nearest;
    double distance = tuning("flag_reach", flag_reach);
    for (std::size_t i = 0; i < controls_.size(); ++i)
        if (can_take(i, actor->faction) && within_flag(*actor, i)) {
            const double candidate = field_.terrain.space().dist(actor->position, field_.sites[i].flag);
            if (candidate <= distance) {
                nearest = i;
                distance = candidate;
            }
        }
    return nearest;
}

bool Match::interact() {
    interacting_ = nearby_flag();
    if (interacting_ && world_.inspect(world_.possessed())->mount.traveling())
        world_.use_mount(world_.possessed());
    return interacting_.has_value();
}

void Match::add_notice(std::string text, int team) {
    if (notices_.size() == 6)
        notices_.pop_front();
    notices_.push_back({std::move(text), team, world_.stats().ticks});
}

void Match::record_deaths() {
    for (int team = 0; team < team_count; ++team) {
        auto &status = teams_[team];
        for (auto &soldier : troops_[team]) {
            if (const auto *actor = world_.inspect(soldier.body)) {
                soldier.last_position = actor->position;
            } else if (soldier.body) {
                // A casualty has left the slot exactly once. Read its final
                // native footing before scheduling the next shared wave.
                for (auto it = world_.corpses().rbegin(); it != world_.corpses().rend(); ++it)
                    if (it->ref == soldier.body.ref) {
                        soldier.last_position = it->position;
                        break;
                    }
                soldier.body = {};
                soldier.ready = ((world_.stats().ticks + 59 + tuning_ticks("wave_ticks", wave_ticks) - 1) / tuning_ticks("wave_ticks", wave_ticks)) * tuning_ticks("wave_ticks", wave_ticks);
                penalty(team, 1, "death");
            }
        }
        if (status.captain && !world_.inspect(status.captain)) {
            status.captain = {};
            const int spent = penalty(team, static_cast<int>(tuning("captain_loss", captain_loss)), "captain");
            auto notice = world_.catalog().factions[team].short_name + " captain fell";
            if (spent > 0)
                notice += ". -" + std::to_string(spent) + " reinforcements";
            objective_signals_.post("valley:captain", team == 1);
            add_notice(std::move(notice), 1 - team);
        }
    }
}

void Match::update_general(int team) {
    const auto &status = teams_[team];
    if (!status.standing_towers) {
        world_.remove_modifier(status.general, tower_wards);
        return;
    }
    const double defense = std::pow(tuning("tower_defense", .80), status.standing_towers);
    const double offense = 1. + tuning("tower_offense", .125) * status.standing_towers;
    if (!world_.add_modifier(status.general, {tower_wards, Value::DamageTakenMultiplier, 0, defense}) ||
        !world_.add_modifier(status.general, {tower_wards, Value::DamageMultiplier, 0, offense}))
        throw std::runtime_error("Could not apply the general's tower wards");
}

void Match::withdraw_guards(SiteControl &control) {
    for (auto &guard : control.guards) {
        world_.withdraw_actor(guard.body);
        guard = {};
    }
}

void Match::deploy_guards(std::size_t index) {
    auto &control = controls_[index];
    const int owner = control.active_owner();
    if (owner < 0)
        return;
    const auto &site = field_.sites[index];
    const auto &h = field_.terrain.space();
    const auto tick = world_.stats().ticks;
    const bool tower = site.kind == SiteKind::Tower;
    const std::size_t count = tower ? 3 : site.kind == SiteKind::Graveyard ? 4 : 2;
    bool pending = false;
    for (std::size_t i = 0; i < count; ++i) {
        auto &guard = control.guards[i];
        if (guard.body && !world_.inspect(guard.body)) {
            guard = {};
            guard.ready = tick + tuning_ticks("guard_recovery", guard_recovery);
        }
        pending |= !guard.body && guard.ready <= tick;
    }
    if (!pending)
        return;
    const bool recovery_pending = std::any_of(control.guards.begin(), control.guards.end(), [&](const auto &guard) {
        return !guard.body && guard.ready > 0 && guard.ready <= tick;
    });
    const bool recovery_blocked = recovery_pending && std::any_of(troops_[1 - owner].begin(), troops_[1 - owner].end(),
        [&](const auto &soldier) {
            const auto *enemy = world_.inspect(soldier.body);
            return enemy && h.dist(enemy->position, site.flag) < 10;
        });

    const WorldObject *building = tower ? &world_.objects()[site.tower] : nullptr;
    std::array<const GarrisonPostRecipe *, 2> lookouts{};
    if (building) {
        const auto &posts = world_.catalog().visuals.at(building->base).outpost;
        std::size_t next = 0;
        if (posts)
            for (const auto &post : posts->posts)
                if (post.activity == PostActivity::Lookout && next < lookouts.size())
                    lookouts[next++] = &post;
        if (next != lookouts.size())
            throw std::runtime_error(site.name + " needs two authored archer posts");
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto &guard = control.guards[i];
        if (guard.body || guard.ready > tick || (guard.ready && recovery_blocked))
            continue;
        const bool archer = building && i < lookouts.size();
        const auto &unit = world_.catalog().units.at(archer ? "valley:tower_archer" : "valley:flag_guard");
        h3::Vec requested;
        if (archer) {
            const auto &[east, up, north] = lookouts[i]->approach;
            const auto &frame = object_frame(*building, h);
            requested = h.exp(building->position, (frame.east * east + frame.up * up + frame.north * north) *
                                                   building->scale);
        } else if (building) {
            const auto away = h.unit(h.log(site.flag, building->position)) * -3.8;
            requested = field_.terrain.surface(h.exp(site.flag, away));
        } else {
            requested = field_.terrain.surface(h.offset(site.flag, i % 2 ? -2.15 : 2.15, 0, !tower && i >= 2 ? 3.1 : -3.1));
        }
        for (int probe = 0; probe < 17 && !guard.body; ++probe) {
            // Keep each defender at its post even when a wall or occupied
            // tile blocks the preferred footprint.
            const double distance = probe == 0 ? 0 : probe <= 8 ? .65 : 1.45;
            auto near = h.offset(requested, 0, 0, distance, probe * std::numbers::pi / 4);
            if (!archer)
                near = field_.terrain.surface(near);
            const auto footing = world_.walking_surface(near, near, unit.radius);
            if (!footing || !world_.position_clear(*footing, unit.radius))
                continue;
            if (archer && (h.dist(*footing, near) > .38 || world_.acoustic_footing(*footing).object != building))
                continue;
            if (!archer && (h.dist(*footing, site.flag) >= tuning("flag_reach", flag_reach) ||
                            !world_.visible_at(h.offset(*footing, 0, 1.35, 0), h.offset(site.flag, 0, 1.45, 0))))
                continue;
            guard.body = world_.spawn(unit.id, guard_faction(owner), *footing, {}, ActorRole::Npc);
            if (const auto *actor = world_.inspect(guard.body)) {
                control.guard_clearance[i] = {};
                const double leash = archer ? world_.catalog().attacks.at(unit.attack).range + 1 : 13.;
                world_.set_tactical_order(guard.body, actor->position, leash, 0., archer);
                if (!archer) {
                    guard.patrol.push_back(actor->position);
                    const double turn = i % 2 ? -1. : 1.;
                    for (const auto &[east, north] : std::array{std::array{1.8, .9}, std::array{-.9, 1.6},
                                                               std::array{1.2, -1.7}, std::array{-1.7, -.8}}) {
                        const auto at = field_.terrain.surface(h.offset(actor->position, turn * east, 0,
                                                                         (i >= 2 ? -1. : 1.) * north));
                        const auto supported = world_.walking_surface(at, actor->position, unit.radius);
                        if (!supported || h.dist(*supported, site.flag) > tuning("flag_reach", flag_reach) - .35 ||
                            !field_.terrain.segment_legal(actor->position, *supported) ||
                            !world_.position_clear(*supported, unit.radius, guard.body) ||
                            !world_.visible_at(h.offset(*supported, 0, 1.35, 0), h.offset(site.flag, 0, 1.45, 0)))
                            continue;
                        guard.patrol.push_back(*supported);
                    }
                    guard.patrol_at = tick + 40 + 27 * i + (guard.body.ref % 53);
                }
            }
        }
    }
}

void Match::patrol_guards() {
    if (!world_.ai)
        return;
    const auto tick = world_.stats().ticks;
    const auto &space = field_.terrain.space();
    for (auto &control : controls_)
        for (auto &guard : control.guards) {
            if (guard.patrol.size() < 2 || tick < guard.patrol_at)
                continue;
            const auto *actor = world_.inspect(guard.body);
            if (!actor || !actor->ai || world_.externally_controlled(guard.body) || actor->target || actor->weapon.phase != WeaponPhase::Idle)
                continue;
            const auto next = (guard.post + 1) % guard.patrol.size();
            const auto point = guard.patrol[next];
            const auto radius = world_.catalog().units.at(actor->base).radius;
            guard.patrol_at = tick + 75 + ((tick + guard.body.ref) % 77);
            if (space.dist(actor->position, guard.patrol[guard.post]) > 3.5 ||
                !world_.position_clear(point, radius, actor->handle))
                continue;
            guard.post = next;
            world_.set_tactical_order(guard.body, point, 11.);
        }
}

void Match::resolve_assault(std::size_t index) {
    const auto &site = field_.sites[index];
    auto &control = controls_[index];
    const int attacking = control.assault;
    world_.reward_objective(control.assault_credit, site.kind == SiteKind::Tower ? 1.8f : 1.3f);
    control.assault_credit = {};
    withdraw_guards(control);
    if (site.kind == SiteKind::Tower) {
        auto &status = teams_[site.owner];
        control.destroyed = true;
        control.owner = -1;
        const int spent = penalty(site.owner, static_cast<int>(tuning("tower_loss", tower_loss)), "tower", int(index));
        --status.standing_towers;
        const auto &towers = field_.strongholds[site.owner].towers;
        const auto marshal =
            static_cast<std::size_t>(std::find(towers.begin(), towers.end(), index) - towers.begin());
        world_.withdraw_actor(status.marshals[marshal]);
        world_.set_prop_enabled(world_.objects()[site.tower].handle, false);
        world_.set_prop_enabled(world_.objects()[site.ruin].handle, true);
        world_.set_prop_enabled(world_.objects()[site.banner].handle, false);
        update_general(site.owner);
        auto notice = std::string(site_name(index)) + " burned";
        if (spent > 0)
            notice += ". -" + std::to_string(spent) + " reinforcements";
        objective_signals_.post("valley:burn", attacking == 1);
        add_notice(std::move(notice), attacking);
    } else {
        control.owner = attacking;
        if (site.kind == SiteKind::Mine)
            control.income_at = world_.stats().ticks + tuning_ticks("mine_ticks", mine_ticks);
        objective_signals_.post("valley:secure", attacking == 1);
        add_notice(std::string(site_name(index)) + " secured", attacking);
    }
    control.assault = -1;
    control.resolves = 0;
    control.channel = -1;
    control.claimant = {};
    control.claim_credit = {};
    control.channelled = 0;
    deploy_guards(index);
}

void Match::update_sites() {
    const auto tick = world_.stats().ticks;
    const auto *player = world_.inspect(world_.possessed());
    if (interacting_ &&
        (!player || !within_flag(*player, *interacting_) || !can_take(*interacting_, player->faction)))
        interacting_.reset();
    const auto &space = field_.terrain.space();
    const double bound = space.distance_limit(tuning("flag_reach", flag_reach));
    // Cache live bodies once. Ownership depends on physical reach and line of
    // sight, so walls, jumps and a second floor cannot capture through cover.
    std::array<std::array<const Actor *, field_size>, team_count> actors{};
    for (int team = 0; team < team_count; ++team)
        for (std::size_t slot = 0; slot < field_size; ++slot)
            actors[team][slot] = world_.inspect(troops_[team][slot].body);

    std::array<Handle, team_count * field_size> active_claimants{};
    std::size_t active_count = 0;
    for (std::size_t index = 0; index < field_.sites.size(); ++index) {
        auto &control = controls_[index];
        if (control.destroyed)
            continue;
        const auto &site = field_.sites[index];
        const auto marker = space.offset(site.flag, 0, 1.45, 0);
        const double flag_height = space.height(site.flag);
        std::array<bool, team_count> present{};
        std::array<bool, 4> guard_in_reach{};
        std::array<Handle, team_count> claimants{};
        if (control.owner >= 0)
            for (std::size_t i = 0; i < control.guards.size(); ++i) {
                if (present[control.owner] && !world_.adaptive_combat(1 - control.owner))
                    break;
                const auto &guard = control.guards[i];
                if (const auto *actor = world_.inspect(guard.body))
                    guard_in_reach[i] = within_flag(*actor, index);
                present[control.owner] |= guard_in_reach[i];
            }
        for (int team = 0; team < team_count; ++team) {
            const bool may_claim = can_take(index, team);
            for (const auto *actor : actors[team]) {
                if (!actor || actor->airborne || -space.dot(actor->position, site.flag) > bound ||
                    std::abs(space.height(actor->position) - flag_height) >= 2.0)
                    continue;
                const auto *scripted = world_.actor_controls(actor->handle);
                const bool can_channel =
                    may_claim && (actor->controller == Controller::Player ? interacting_ == index
                        : world_.ai && actor->ai && (!world_.externally_controlled(actor->handle) ||
                            (scripted && scripted->interact == autonomous_object_id(AutonomousKind::Site, index + 1))));
                if (present[team] && (!can_channel || (claimants[team] && actor->handle != control.claimant)))
                    continue;
                if (!world_.visible_at(space.offset(actor->position, 0, 1.35, 0), marker))
                    continue;
                present[team] = true;
                if (can_channel) {
                    if (actor->mount.traveling()) world_.use_mount(actor->handle);
                    claimants[team] = actor->handle;
                    // Keep a claimant who is still in range even if a teammate
                    // earlier in roster order arrives at the flag.
                    if (control.channel != team || actor->handle == control.claimant)
                        break;
                }
            }
        }
        if (control.owner >= 0 && world_.adaptive_combat()) {
            const int attacker = 1 - control.owner;
            for (std::size_t i = 0; i < control.guards.size(); ++i) {
                auto &guard = control.guards[i];
                if (guard.body && guard.blocked_claim && claimants[attacker] && !world_.inspect(guard.body))
                    if (const auto credit = world_.lethal_combat_credit(guard.body))
                        control.guard_clearance[i] = world_.retain_objective_credit(credit);
                guard.blocked_claim = guard_in_reach[i] && bool(claimants[attacker]);
            }
        }
        control.contested = present[0] && present[1];
        const int channel = control.contested ? -1 : claimants[0] ? 0 : claimants[1] ? 1 : -1;
        const auto claimant = channel < 0 ? Handle{} : claimants[channel];
        if (claimant != control.claimant || channel != control.channel) {
            if (control.claimant && control.channelled > 0 && world_.adaptive_combat()) {
                const auto lethal = world_.lethal_combat_credit(control.claimant);
                if (lethal) {
                    world_.reward_objective(lethal, .5f);
                    world_.reward_objective(control.claim_credit, -.35f);
                } else if (const auto *previous = world_.inspect(control.claimant);
                           control.contested && control.channel >= 0 && previous && within_flag(*previous, index)) {
                    // Only bodies actually eligible to contest the flag share the interruption.
                    std::array<combat_ai::Credit, field_size> blockers{};
                    for (std::size_t i = 0; i < field_size; ++i)
                        if (const auto *actor = actors[1 - control.channel][i]; actor && within_flag(*actor, index))
                            blockers[i] = world_.objective_credit(actor->handle);
                    const float lost_progress = static_cast<float>(control.channelled) / tuning_ticks("channel_ticks", channel_ticks);
                    world_.reward_objective_pool(blockers, .5f * lost_progress);
                    world_.reward_objective(control.claim_credit, -.35f * lost_progress);
                }
            }
            control.channel = channel;
            control.claimant = claimant;
            control.claim_credit = world_.objective_credit(claimant);
            control.channelled = 0;
        }
        if (channel >= 0 && ++control.channelled >= tuning_ticks("channel_ticks", channel_ticks)) {
            const auto banner = world_.objects()[site.banner].handle;
            const float value = channel == control.owner ? 1.8f : .65f;
            world_.reward_objective(control.claim_credit, value);
            if (channel == control.owner) {
                control.assault = -1;
                control.assault_credit = {};
                control.resolves = 0;
                control.income_at = tick + tuning_ticks("mine_ticks", mine_ticks);
                deploy_guards(index);
                objective_signals_.post("valley:defend", channel == 1);
                add_notice(std::string(site_name(index)) + " defended", channel);
            } else {
                world_.reward_objective_pool(control.guard_clearance, .45f);
                control.assault_credit = world_.retain_objective_credit(control.claim_credit);
                withdraw_guards(control);
                control.assault = channel;
                control.resolves = tick + tuning_ticks(site.kind == SiteKind::Tower ? "tower_assault" : site.kind == SiteKind::Mine ? "mine_assault" : "graveyard_assault", assault_duration(site.kind));
                objective_signals_.post("valley:assault", channel == 1);
                add_notice(std::string(site_name(index)) + " assaulted", channel);
            }
            control.guard_clearance = {};
            world_.set_prop_faction(banner, channel);
            control.channel = -1;
            control.claimant = {};
            control.claim_credit = {};
            control.channelled = 0;
            if (interacting_ == index)
                interacting_.reset();
        }
        if (control.assault >= 0 && tick >= control.resolves)
            resolve_assault(index);
        if (control.claimant && active_count < active_claimants.size())
            active_claimants[active_count++] = control.claimant;
    }
    const auto active = std::span(active_claimants).first(active_count);
    for (auto previous : std::span(combat_claimants_).first(combat_claimant_count_))
        if (std::find(active.begin(), active.end(), previous) == active.end())
            world_.suspend_combat_ai(previous, false);
    for (auto claimant : active)
        world_.suspend_combat_ai(claimant, true);
    std::copy(active.begin(), active.end(), combat_claimants_.begin());
    combat_claimant_count_ = active_count;
}

bool Match::check_result() {
    if (result_.reason != EndReason::Running || policy_.complete())
        return true;
    if (policy_event({"result"}))
        return result_.reason != EndReason::Running;
    const std::array general_alive{world_.inspect(teams_[0].general) != nullptr,
                                   world_.inspect(teams_[1].general) != nullptr};
    if (!general_alive[0] || !general_alive[1]) {
        result_ = general_alive[0] == general_alive[1] ? Result{EndReason::Draw}
                                                       : Result{EndReason::General, general_alive[0] ? 0 : 1};
    } else if (teams_[0].reinforcements == 0 || teams_[1].reinforcements == 0) {
        result_ = teams_[0].reinforcements == teams_[1].reinforcements
                      ? Result{EndReason::Draw}
                      : Result{EndReason::Reinforcements, teams_[0].reinforcements == 0 ? 1 : 0};
    }
    return result_.reason != EndReason::Running;
}

bool Match::policy_event(const MatchProgramEvent &event) {
    if (policy_.complete())
        return true;
    MatchPolicySnapshot snapshot;
    for (const auto &team : teams_) {
        snapshot.scores.push_back(team.reinforcements);
        snapshot.caps.push_back(std::max(0, team.reinforcement_cap));
    }
    for (const auto &control : controls_)
        snapshot.owners.push_back(control.active_owner());
    snapshot.observed["general_alive_0"] = world_.inspect(teams_[0].general) != nullptr;
    snapshot.observed["general_alive_1"] = world_.inspect(teams_[1].general) != nullptr;
    auto plan = policy_.plan(event, world_.stats().ticks, snapshot);
    if (!plan)
        return false;
    for (std::size_t i = 0; i < teams_.size(); ++i)
        teams_[i].reinforcements = plan->scores[i];
    if (plan->state.complete) {
        const auto reason = plan->state.winner < 0 ? EndReason::Draw :
                            plan->state.reason == "general" ? EndReason::General :
                            plan->state.reason == "reinforcements" ? EndReason::Reinforcements : EndReason::Script;
        result_ = {reason, plan->state.winner};
        world_.combat = false;
        interacting_.reset();
    }
    policy_.commit(std::move(*plan));
    return true;
}

int Match::penalty(int team, int amount, std::string_view kind, int objective) {
    const int previous = teams_[team].reinforcements;
    if (!policy_event({"penalty", team, objective, unsigned(std::max(0, amount)), kind}))
        return spend_reinforcements(teams_[team], amount);
    return previous - teams_[team].reinforcements;
}

bool Match::respawn(Soldier &soldier, int team, std::size_t slot) {
    const auto role = world_.allowed_spawn_role(team, playable_roles, opening_roles[slot], slot);
    if (!role)
        return false;
    if (!world_.spawn_class_allowed(team, soldier.base))
        soldier.base = playable_roles[*role];
    const auto &space = field_.terrain.space();
    const auto deploy = [&](h3::Vec at) {
        soldier.body = world_.spawn(soldier.base, team, at);
        if (!soldier.body)
            return false;
        soldier.last_position = world_.inspect(soldier.body)->position;
        soldier.ready = 0;
        soldier.cleared_start = soldier.reached_road = true;
        return true;
    };
    std::vector<std::pair<double, std::size_t>> yards;
    for (std::size_t i = 0; i < controls_.size(); ++i)
        if (field_.sites[i].kind == SiteKind::Graveyard && controls_[i].active_owner() == team)
            yards.emplace_back(
                space.dist(space.ground(soldier.last_position), space.ground(field_.sites[i].flag)), i);
    std::sort(yards.begin(), yards.end());
    for (const auto &[distance, i] : yards) {
        (void)distance;
        const auto position =
            field_.terrain.surface(space.offset(field_.sites[i].flag, 0, 0, team == 0 ? 2.0 : -2.0));
        if (deploy(position))
            return true;
    }
    return deploy(field_.strongholds[team].muster);
}

void Match::respawn_wave() {
    const auto tick = world_.stats().ticks;
    const auto ready = [&](const Soldier &soldier) {
        return !soldier.body && soldier.ready && tick >= soldier.ready;
    };
    if (player_team_ >= 0) {
        auto &player = troops_[player_team_][player_slot_];
        if (ready(player)) {
            if (respawn(player, player_team_, player_slot_))
                take_control(player.body);
            else
                player.ready = tick + 12;
        }
    }
    for (int team = 0; team < team_count; ++team) {
        if (!world_.allowed_spawn_role(team, playable_roles, 0, 0))
            continue;
        unsigned slots = 2;
        for (std::size_t i = 0; i < field_size && slots > 0; ++i) {
            auto &soldier = troops_[team][i];
            if ((team == player_team_ && i == player_slot_) || !ready(soldier))
                continue;
            --slots;
            if (respawn(soldier, team, i))
                update_order(team, i);
            else
                soldier.ready = tick + 12;
        }
    }
}

h3::Vec Match::strategic_goal(int team, std::size_t slot) const {
    const auto &other = field_.strongholds[1 - team];
    const auto &home = field_.strongholds[team];
    const auto &space = field_.terrain.space();
    const auto tick = world_.stats().ticks;
    const auto &troop = troops_[team][slot];
    const auto &location = troop.last_position;
    std::optional<std::size_t> site;

    if (slot >= 34) {
        double nearest = 150;
        for (std::size_t i = 0; i < controls_.size(); ++i) {
            const auto &control = controls_[i];
            if (control.owner != team || control.assault != 1 - team)
                continue;
            const double distance = space.dist(location, field_.sites[i].flag);
            if (distance < nearest) {
                nearest = distance;
                site = i;
            }
        }
        if (!site && world_.inspect(teams_[1 - team].captain))
            return field_.terrain.surface(space.offset(other.captain, (static_cast<int>(slot % 3) - 1) * 2.4,
                                                       0, team == 0 ? -3.5 : 3.5));
    } else if (slot >= 18) {
        const bool east_company = slot < 26;
        const auto mine = east_company ? home.mine : other.mine;
        const auto &control = controls_[mine];
        if (tick < (east_company ? 220 : 190) * 30 && control.owner != team)
            site = mine;
        else {
            const std::array candidates = east_company ? std::array{0, 2, 1, 3} : std::array{1, 3, 0, 2};
            for (const auto i : candidates)
                if (!controls_[other.towers[i]].destroyed &&
                    (controls_[other.towers[i]].assault != team || slot % 4 == 0)) {
                    site = other.towers[i];
                    break;
                }
        }
    } else if ((tick < tuning_ticks("opening_middle_ticks", 125 * 30) || slot % 3 == 0) && controls_[field_.middle].owner != team &&
               controls_[field_.middle].assault != team) {
        site = field_.middle;
    }

    if (!site)
        for (const auto yard : other.graveyards)
            if (controls_[yard].owner != team && controls_[yard].assault != team) {
                site = yard;
                break;
            }

    const double angle = slot * 2.399963229728653;
    const double radius = 1.45 + .68 * (slot % 6);
    const auto coord = space.fermi(location);
    const double side = team == 0 ? 1 : -1;
    if (site) {
        const auto &objective = field_.sites[*site];
        const auto flag = objective.flag;
        if (slot >= 18 && slot < 34 && coord[1] * side > -5.5 && space.fermi(flag)[1] * side < -7.) {
            const double crossing = slot < 26 ? frostbrook_bridge_east : -frostbrook_bridge_east;
            return field_.point((crossing + (static_cast<int>(slot % 4) - 1.5) * .95) * side, -8.3 * side);
        }
        if (objective.kind == SiteKind::Tower) {
            // Keep the assault fan on the road side of the flag. A full
            // circle includes narrow pockets behind the tower's corners.
            const auto toward_tower = space.log(flag, world_.objects()[objective.tower].position);
            const auto axes = space.frame(flag);
            const double outward = std::atan2(-space.dot(toward_tower, axes.east),
                                              -space.dot(toward_tower, axes.north));
            const double lane = (static_cast<int>(slot % 5) - 2) * .92;
            const auto approach = field_.terrain.surface(space.offset(flag, lane, 0, 1.7 + .54 * (slot % 3), outward));
            return field_.terrain.legal(approach) ? approach : flag;
        }
        const auto goal =
            field_.terrain.surface(space.offset(flag, std::cos(angle) * radius, 0, std::sin(angle) * radius));
        return field_.terrain.legal(goal) ? goal : flag;
    }
    // Funnel into the courtyard through its front gate. When a soldier reaches
    // the approach, its ordinary melee and ranged tactics take over.
    if (coord[1] * side > space.fermi(field_.point(0, -94 * side))[1] * side)
        return field_.point((static_cast<int>(slot % 3) - 1) * 1.36, -96 * side);
    return field_.terrain.surface(
        space.offset(other.general, std::cos(angle) * radius, 0, std::sin(angle) * radius));
}

void Match::update_orders() {
    for (int team = 0; team < team_count; ++team)
        for (std::size_t i = 0; i < field_size; ++i)
            update_order(team, i);
}

void Match::update_order(int team, std::size_t slot) {
    auto &soldier = troops_[team][slot];
    const auto *actor = world_.inspect(soldier.body);
    if (!actor || world_.externally_controlled(soldier.body))
        return;
    const auto &start = field_.starts[team];
    soldier.cleared_start |= start.progress(field_.terrain, actor->position) > 24.;
    if (soldier.body == world_.possessed())
        return;
    if (!soldier.cleared_start) {
        const bool preparing = countdown() > 0;
        const auto goal = start.point(field_.terrain, cave_lane(slot) * (preparing ? 1. : .82),
                                      preparing ? -1.9 - 2.2 * (slot / 8) : 28.);
        world_.set_tactical_order(soldier.body, goal, 0, 0, true);
        return;
    }
    const double side = team == 0 ? 1. : -1.;
    const auto &space = field_.terrain.space();
    if (!soldier.reached_road) {
        const auto [east, north, height] = space.fermi(actor->position);
        soldier.reached_road = std::abs(east - road_center(north)) < 7.;
        if (!soldier.reached_road) {
            const auto junction = field_.road_point(starting_cave_north * side + cave_lane(slot));
            world_.set_tactical_order(soldier.body, junction, 0, 0, true);
            return;
        }
    }
    const double company = slot < 18 || slot >= 34 ? 0. : slot < 26 ? 15. : -15.;
    const double lane = (company + (static_cast<int>(slot % 6) - 2.5) * 1.5) * side;
    const auto destination = strategic_goal(team, slot);
    auto goal = field_.march_toward(soldier.last_position, destination, lane);
    if (space.dist(goal, destination) > .05) {
        const double radius = world_.catalog().units.at(soldier.base).radius;
        // A clear footprint can still sit inside an isolated pocket between
        // props. If the flank has no route, regroup on the signed road.
        const bool blocked_lane = actor->path_failed && actor->path_request &&
                                  space.dist(*actor->path_request, goal) < 3.5;
        const auto road = field_.march_toward(soldier.last_position, destination, 0.);
        const bool regrouping = actor->tactical_order &&
                               space.dist(actor->tactical_order->destination, road) < .2;
        if (blocked_lane || regrouping) {
            goal = road;
        } else {
            for (const double fraction : {1., .55, -.45, 0.}) {
                const auto waypoint = field_.march_toward(soldier.last_position, destination, fraction * lane);
                const auto floor = world_.walking_surface(waypoint, waypoint, radius);
                if (floor && space.dist(waypoint, *floor) < .06) {
                    goal = waypoint;
                    break;
                }
            }
        }
    }
    ChatDuty duty;
    if (world_.chat_model_enabled()) {
        double nearest = 28.;
        for (std::size_t i = 0; i < controls_.size(); ++i) {
            const auto &control = controls_[i];
            duty.essential |= control.claimant == soldier.body && control.channel == team;
            if (control.destroyed)
                continue;
            const auto &site = field_.sites[i];
            const auto distance = space.dist(actor->position, site.flag);
            if (control.owner != team || distance >= nearest)
                continue;
            nearest = distance;
            duty.contested = control.contested || control.assault == 1 - team || control.channel == 1 - team;
            const auto named = std::find_if(chat_landmarks.begin(), chat_landmarks.end(), [&](const auto &item) {
                return site.name == item.first;
            });
            duty.site = named == chat_landmarks.end() ? std::string_view{} : named->second;
            duty.reserve = 2;
            duty.post = site.flag;
        }
    }
    world_.set_battleground_order(soldier.body, {goal, 0, approach_contact(slot), false,
                                                TacticalOrder::Combat::Adaptive, {}}, duty);
    if (world_.adaptive_combat(team)) {
        CombatObjective objective{destination, CombatDuty::Assault};
        double nearest = 37.;
        for (std::size_t i = 0; i < controls_.size(); ++i) {
            const auto &control = controls_[i];
            const auto &site = field_.sites[i];
            if (control.destroyed)
                continue;
            const double local = space.dist(site.flag, actor->position);
            const double assigned = space.dist(site.flag, destination);
            const double distance = std::min(local, assigned + 6.);
            if (distance >= nearest)
                continue;
            nearest = distance;
            objective = {site.flag, control.owner == team ? CombatDuty::Hold : CombatDuty::Assault,
                         control.assault >= 0 || control.contested, control.resolves,
                         control.channel == team ? control.claimant.ref : 0,
                         control.channel == team ? world_.stats().ticks + tuning_ticks("channel_ticks", channel_ticks) - control.channelled : 0,
                         control.owner};
        }
        const auto depletion = [](const TeamStatus &status) {
            return status.reinforcement_cap > 0 && status.reinforcements >= 0
                ? 1.f - float(status.reinforcements) / status.reinforcement_cap : 0.f;
        };
        objective.score = depletion(teams_[1 - team]);
        objective.opposing_score = depletion(teams_[team]);
        world_.set_combat_objective(soldier.body, objective);
    }
}

void Match::open_gates() {
    for (const auto &start : field_.starts)
        world_.set_prop_enabled(world_.objects()[start.barrier].handle, false);
    world_.combat = true;
    update_orders();
    objective_signals_.post("valley:gates");
    add_notice("The gates are open.", -1);
    policy_.pump(world_.stats().ticks, [this](const auto &event) { policy_event(event); });
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (result_.reason != EndReason::Running)
        return;
    world_.step();
    record_deaths();
    if (check_result())
        return;
    const auto tick = world_.stats().ticks;
    if (tick < tuning_ticks("preparation_ticks", battleground_preparation_ticks)) {
        if (tick % 30 == 0) {
            update_orders();
            patrol_guards();
        }
        return;
    }
    if (tick == tuning_ticks("preparation_ticks", battleground_preparation_ticks)) {
        open_gates();
        return;
    }
    policy_.pump(tick, [this](const auto &event) { policy_event(event); });
    if (result_.reason != EndReason::Running)
        return;
    const auto events = notices_.empty() ? 0 : notices_.back().tick;
    update_sites();
    if (check_result())
        return;
    for (std::size_t i = 0; i < controls_.size(); ++i) {
        auto &control = controls_[i];
        if (field_.sites[i].kind == SiteKind::Mine && control.active_owner() >= 0 &&
            tick >= control.income_at) {
            auto &team = teams_[control.owner];
            const auto amount = unsigned(tuning("mine_income", mine_income));
            if (!policy_event({"income", control.owner, int(i), amount}) && team.reinforcements != unlimited_reinforcements)
                team.reinforcements += std::min(static_cast<int>(tuning("mine_income", mine_income)), team.reinforcement_cap - team.reinforcements);
            control.income_at = tick + tuning_ticks("mine_ticks", mine_ticks);
        }
    }
    respawn_wave();
    if (tick % 30 == 0) {
        for (std::size_t i = 0; i < controls_.size(); ++i)
            deploy_guards(i);
        patrol_guards();
    }
    if (tick % 30 == 0 || (!notices_.empty() && notices_.back().tick != events))
        update_orders();
}

} // namespace curved::valley
