#include "modes/coppermere/match.hpp"
#include "modes/coppermere/route_fields.hpp"
#include "ai/combat_learner.hpp"
#include "modes/match_projection.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace curved::coppermere {
namespace {
constexpr std::array chat_crossings{"north_island_bridge", "south_island_bridge", "stable_bridge", "farm_bridge"};
constexpr std::string_view wading_source = "coppermere:water";
constexpr auto swiftness_source = "coppermere:swiftness";
constexpr auto fury_source = "coppermere:fury";
constexpr std::array openings{std::array{stable, stable, stable, forge, forge, forge, forge, forge, mine,
                                         mine, mine, mine, mill, mill, mill},
                              std::array{farm, farm, farm, forge, forge, forge, forge, forge, mill, mill,
                                         mill, mill, mine, mine, mine}};

// The home, forge and both flank groups each have a frontline. Three groups
// have a cleric, and the flanks have infiltrators to scout their approaches.
constexpr std::array<std::size_t, roster_size> opening_roles{3, 1, 2, 0, 1, 2, 3, 4, 0, 3, 4, 5, 0, 2, 5};

double gate_lane(std::size_t slot) {
    return (static_cast<int>(slot % 5) - 2) * 2.16;
}

bool weapon_free(const Actor &actor) {
    return actor.weapon.phase == WeaponPhase::Idle || actor.weapon.phase == WeaponPhase::Recover;
}
} // namespace

Match::Match(const Catalog &catalog, const Battlefield &field, bool holiday, SpawnRosters rosters, RouteOptions routes)
    : field_(field),
      world_(catalog, field.terrain, false, roster_size * team_count,
             std::span(field.props), false, std::move(rosters)),
      rules_(catalog, holiday) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    world_.set_combat_battlefield("coppermere:field");
    place_stable_mounts(world_, field.mounts, mounts_faction);
    pickup_effects_.bind(world_, "coppermere:field");
    world_.reinforce_rate = 0;
    world_.combat = false;
    world_.enable_battleground_stealth();
    world_.set_mount_admission([this](Handle body) {
        const auto *entry = soldier(body);
        return !entry || !entry->channel;
    });
    world_.set_autonomous_object_handlers([this](Handle pilot, Handle, std::vector<AutonomousObject> &objects) {
        const auto *actor = world_.inspect(pilot);
        if (!actor || actor->faction < 0 || actor->faction >= int(team_count)) return;
        const bool scripted = world_.externally_controlled(pilot);
        const auto *learner = world_.combat_ai_controller(actor->faction);
        const bool field = learner && learner->field_policy() && world_.autonomous_policy(pilot);
        if (scripted || field) {
            const auto &start = field_.starts[actor->faction];
            objects.push_back({.id = autonomous_object_id(AutonomousKind::Gate, actor->faction + 1),
                .kind = AutonomousKind::Gate, .point = start.gate, .team = actor->faction,
                .knowledge = AutonomousKnowledge::Public, .breached = !world_.objects()[start.barrier].enabled,
                .approach = start.exit_road});
        }
        for (std::size_t i = 0; i < site_count; ++i) {
            const auto &site = rules_.sites()[i];
            AutonomousObject object{.id = autonomous_object_id(AutonomousKind::Site, i + 1),
                .kind = AutonomousKind::Site, .point = field_.objectives[i].flag, .team = site.secured(),
                .knowledge = AutonomousKnowledge::Public, .contested = site.attacker >= 0,
                .interactable = phase_ == Phase::Battle && rules_.can_channel(i, actor->faction, now()),
                .use_radius = flag_reach};
            for (const auto &entry : rosters_[actor->faction])
                if (entry.channel && entry.channel->site == i && (entry.body == pilot || scripted || field)) {
                    object.occupied = true;
                    object.parent = entry.body.ref;
                    if (entry.body == pilot) break;
                }
            if (scripted || field) {
                object.variant = static_cast<int>(i + 1);
                object.team = site.owner;
                const auto expires = warnings_[actor->faction][i].expires;
                if (expires > now()) object.seconds = static_cast<float>((expires - now()) * limits::step);
            }
            objects.push_back(object);
        }
    }, [this](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
        if (pilot != body || phase_ != Phase::Battle) return false;
        for (std::size_t i = 0; i < site_count; ++i)
            if (id == autonomous_object_id(AutonomousKind::Site, i + 1)) return request_channel(pilot, i);
        return false;
    }, [this](Handle pilot) {
        AutonomousMatchContext context;
        context.staging = phase_ == Phase::Preparation;
        context.active = phase_ == Phase::Battle;
        context.score_limit = float(rules_.content().cap);
        if (const auto *a = world_.inspect(pilot); a && a->faction >= 0 && a->faction < int(team_count)) {
            context.team_score = float(rules_.scores()[a->faction].resources);
            context.opposing_score = float(rules_.scores()[1-a->faction].resources);
        }
        return context;
    });
    world_.manage_combat_relief(true);
    std::vector<ChatSite> chat_sites;
    for (std::size_t i = 0; i < site_count; ++i)
        chat_sites.push_back({chat_objectives[i], field_.objectives[i].flag, std::string(match_label(world_.catalog(), "coppermere:field", "site_" + std::to_string(i), districts[i].name))});
    for (std::size_t i = 0; i < crossings.size(); ++i)
        chat_sites.push_back({chat_crossings[i], crossings[i].center.native(field_.terrain.space()), crossings[i].name});
    world_.set_team_chat_map("coppermere", std::move(chat_sites));
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &start = field_.starts[team];
        for (std::size_t i = 0; i < roster_size; ++i) {
            auto &entry = rosters_[team][i];
            entry.role = static_cast<std::size_t>(tuning_table("starting_roles", i, opening_roles[i]));
            entry.order = static_cast<std::size_t>(tuning_table("opening_" + std::to_string(team), i, openings[team][i]));
            const auto at = start.point(field_.terrain, gate_lane(i), -18. - 2.8 * (i / 5));
            entry.last = at;
            const auto role = world_.allowed_spawn_role(static_cast<int>(team), roles, entry.role, i);
            if (!role)
                continue;
            entry.role = *role;
            if (!deploy(entry, int(team), at, start.heading(field_.terrain, at)))
                throw std::runtime_error("Could not muster " + world_.catalog().factions[team].name + " soldier " +
                                         std::to_string(i + 1));
        }
    }
    if (routes.enabled)
        prepare_routes(world_, field_, routes.compute, routes.verify);
}

bool Match::deploy(Soldier &entry, int team, h3::Vec point, std::optional<double> yaw) {
    entry.body = world_.spawn(roles[entry.role], team, point, yaw);
    if (!entry.body)
        return false;
    entry.last = world_.inspect(entry.body)->position;
    entry.wading = false;
    entry.relief_site.reset();
    entry.sightings = {};
    // A seven-yard-per-second run and a twofold sprint preserve travel pace
    // across the measured battlefield with the native stamina system.
    world_.set_value(entry.body, Value::MoveSpeed, tuning("run_speed", 7 * .9144));
    world_.set_value(entry.body, Value::SprintMultiplier, tuning("sprint_multiplier", 2.));
    return true;
}

void Match::start() {
    if (phase_ != Phase::Deployment)
        return;
    phase_ = Phase::Preparation;
    gates_at_ = now() + match_ticks(world_.catalog(), "coppermere:field", "preparation_ticks", preparation_time);
    advance_muster();
    notice("The gates open in " + std::to_string(battleground_preparation_seconds) + " seconds.", Cue::Countdown);
}

void Match::set_bonus_weekend(bool enabled) {
    if (phase_ == Phase::Deployment)
        rules_ = Rules(world_.catalog(), enabled);
}

void Match::open_gates() {
    phase_ = Phase::Battle;
    next_wave_ = now() + match_ticks(world_.catalog(), "coppermere:field", "wave_ticks", wave_time);
    world_.combat = true;
    for (const auto &start : field_.starts) {
        world_.set_prop_enabled(world_.objects()[start.barrier].handle, false);
        for (const auto leaf : start.open_leaves)
            world_.set_prop_enabled(world_.objects()[leaf].handle, true);
    }
    for (std::size_t i = 0; i < site_count; ++i)
        fill_supply(i);
    advance_orders();
    notice(std::string(match_label(world_.catalog(), "coppermere:field", "gates", "The gates are open.")), Cue::Gates);
}

void Match::advance_muster() {
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t i = 0; i < roster_size; ++i) {
            const auto body = rosters_[team][i].body;
            const auto *actor = world_.inspect(body);
            if (actor && actor->controller != Controller::Player && !world_.externally_controlled(body))
                world_.set_tactical_order(
                    body, field_.starts[team].point(field_.terrain, gate_lane(i), -2.3 - 2.2 * (i / 5)),
                    0, 0, true);
        }
}

bool Match::join(int team, std::size_t role) {
    if (team < 0 || team >= int(team_count) || role >= roles.size() || phase_ == Phase::Complete ||
        !world_.spawn_class_allowed(team, roles[role]))
        return false;
    const auto &roster = rosters_[team];
    const auto found = std::find_if(roster.begin(), roster.end(), [&](const Soldier &entry) {
        return entry.role == role && world_.inspect(entry.body) && world_.inspect(entry.body)->values.alive();
    });
    if (found != roster.end())
        return take_control(found->body);
    const auto waiting = std::find_if(roster.begin(), roster.end(),
                                      [role](const Soldier &entry) { return entry.role == role; });
    if (waiting == roster.end())
        return false;
    watch();
    player_team_ = team;
    player_slot_ = static_cast<std::size_t>(waiting - roster.begin());
    return true;
}

Match::Soldier *Match::soldier(Handle body) {
    const auto *actor = world_.inspect(body);
    if (!actor || !actor->values.alive() || actor->faction < 0 || actor->faction >= int(team_count))
        return nullptr;
    auto &roster = rosters_[actor->faction];
    const auto found =
        std::find_if(roster.begin(), roster.end(), [&](const Soldier &entry) { return entry.body == body; });
    return found == roster.end() ? nullptr : &*found;
}

const Match::Soldier *Match::player() const {
    return player_team_ < 0 ? nullptr : &rosters_[player_team_][player_slot_];
}

bool Match::take_control(Handle body) {
    auto *entry = soldier(body);
    if (!entry || phase_ == Phase::Complete)
        return false;
    cancel_interaction();
    cancel_channel(*entry);
    if (!world_.possess(body))
        return false;
    player_team_ = world_.inspect(body)->faction;
    player_slot_ = static_cast<std::size_t>(entry - rosters_[player_team_].data());
    start();
    return true;
}

void Match::watch() {
    cancel_interaction();
    world_.end_player_session();
    player_team_ = -1;
    start();
}

bool Match::within_flag(const Actor &actor, std::size_t site) const {
    const auto &h = field_.terrain.space();
    const auto at = field_.objectives[site].flag;
    return !actor.airborne && h.dist(actor.position, at) <= flag_reach &&
           world_.visible_at(h.offset(actor.position, 0, 1.27, 0), h.offset(at, 0, 1.35, 0));
}

std::optional<std::size_t> Match::nearby_flag() const {
    const auto site = flag_in_reach();
    const auto *actor = world_.inspect(world_.possessed());
    return site && actor && rules_.can_channel(*site, actor->faction, now()) ? site : std::nullopt;
}

std::optional<std::size_t> Match::flag_in_reach() const {
    const auto *actor = world_.inspect(world_.possessed());
    if (phase_ != Phase::Battle || !actor)
        return {};
    for (std::size_t i = 0; i < site_count; ++i)
        if (within_flag(*actor, i))
            return i;
    return {};
}

std::string_view Match::flag_interaction_hint() const {
    const auto site = flag_in_reach();
    const auto *actor = world_.inspect(world_.possessed());
    if (!site || !actor || channel_site()) return {};
    const auto &control = rules_.sites()[*site];
    if (now() < control.banner_at) return "The flag is changing. Try again in a moment.";
    if (!rules_.can_channel(*site, actor->faction, now()))
        return control.attacker == actor->faction ? "Your team is securing this flag." : "Your team already controls this flag.";
    if (actor->god) return "Disable god mode to capture this flag.";
    if (actor->flash > 0) return "Taking damage interrupts capture.";
    if (!weapon_free(*actor)) return "Release or finish your attack to capture.";
    return {};
}

bool Match::request_channel(Handle body, std::size_t site) {
    auto *entry = soldier(body);
    if (!entry || entry->channel || phase_ != Phase::Battle)
        return false;
    const auto &actor = *world_.inspect(body);
    if (!rules_.can_channel(site, actor.faction, now()) || !within_flag(actor, site) || actor.flash > 0 ||
        actor.god || !weapon_free(actor))
        return false;
    if (actor.sneaking) {
        world_.use_secondary(body);
        if (actor.sneaking)
            return false;
    }
    if (actor.mount.traveling()) world_.use_mount(body);
    const bool paused_ai = actor.controller != Controller::Player && actor.ai;
    const auto credit = world_.objective_credit(body);
    if (paused_ai)
        world_.set_ai(body, false);
    entry->channel =
        Channel{site, now() + rules_.content().channel, actor.position, rules_.sites()[site].revision, paused_ai, credit};
    return true;
}

bool Match::interact() {
    // Another Activate press must not reset a live channel or fall through to
    // an unrelated nearby bench/workstation interaction in the client.
    if (const auto *entry = player(); phase_ == Phase::Battle && entry && entry->channel &&
        entry->body == world_.possessed()) return true;
    const auto site = nearby_flag();
    return site && request_channel(world_.possessed(), *site);
}

void Match::cancel_channel(Soldier &entry) {
    if (!entry.channel)
        return;
    if (entry.channel->paused_ai)
        world_.set_ai(entry.body, true);
    entry.channel.reset();
}

void Match::cancel_interaction() {
    if (player_team_ >= 0)
        cancel_channel(rosters_[player_team_][player_slot_]);
}

void Match::player_intent(PlayerIntent intent) {
    if (phase_ != Phase::Battle)
        intent.primary = intent.ability = intent.secondary = false;
    if (intent.cancelled || std::hypot(intent.east, intent.north) > .01 || intent.primary || intent.ability ||
        intent.secondary)
        cancel_interaction();
    world_.player_intent(intent);
}

void Match::player_jump() {
    cancel_interaction();
    world_.jump(world_.possessed());
}

double Match::channel_fraction() const {
    const auto *entry = player();
    return entry && entry->channel ? 1. - double(entry->channel->finish - now()) / rules_.content().channel : 0.;
}

std::optional<std::size_t> Match::channel_site() const {
    const auto *entry = player();
    return entry && entry->channel ? std::optional{entry->channel->site} : std::nullopt;
}

double Match::countdown() const {
    return phase_ == Phase::Preparation ? (gates_at_ - now()) * limits::step : 0.;
}

h3::Vec Match::resurrection_site(int team, h3::Vec death) const {
    auto best = field_.starts.at(team).yard;
    double distance = std::numeric_limits<double>::infinity();
    const auto &h = field_.terrain.space();
    for (std::size_t i = 0; i < site_count; ++i)
        if (rules_.sites()[i].secured() == team) {
            const auto at = field_.objectives[i].yard;
            if (const auto d = h.dist(death, at); d < distance) {
                best = at;
                distance = d;
            }
        }
    return best;
}

std::optional<h3::Vec> Match::waiting_at() const {
    const auto *entry = player();
    return entry && !world_.possessed() && phase_ != Phase::Complete
               ? std::optional{resurrection_site(player_team_, entry->last)}
               : std::nullopt;
}

double Match::respawn_remaining() const {
    if (!waiting_at())
        return 0;
    return ((phase_ == Phase::Preparation ? gates_at_ + match_ticks(world_.catalog(), "coppermere:field", "wave_ticks", wave_time) : next_wave_) - now()) * limits::step;
}

const Tally *Match::player_tally() const {
    const auto *entry = player();
    return entry ? &entry->tally : nullptr;
}

std::array<double, pickup_count> Match::remaining_buffs() const {
    std::array<double, pickup_count> result{};
    const auto *entry = player();
    const auto *actor = world_.inspect(world_.possessed());
    if (!entry || !actor)
        return result;
    if (entry->renew_until > now())
        result[static_cast<std::size_t>(Pickup::Renewal)] = (entry->renew_until - now()) * limits::step;
    for (const auto &modifier : actor->values.modifiers()) {
        if (modifier.expires <= now())
            continue;
        const double remaining = (modifier.expires - now()) * limits::step;
        if (modifier.source == swiftness_source)
            result[static_cast<std::size_t>(Pickup::Swiftness)] = remaining;
        if (modifier.source == fury_source)
            result[static_cast<std::size_t>(Pickup::Fury)] = remaining;
    }
    result[static_cast<std::size_t>(Pickup::Renewal)] = std::max(result[static_cast<std::size_t>(Pickup::Renewal)], pickup_effects_.remaining("renewal", world_.possessed()));
    return result;
}

void Match::record_deaths() {
    for (auto &roster : rosters_)
        for (auto &entry : roster) {
            if (!entry.body)
                continue;
            if (const auto *actor = world_.inspect(entry.body)) {
                entry.last = actor->position;
                continue;
            }
            const auto found =
                std::find_if(world_.corpses().rbegin(), world_.corpses().rend(),
                             [&](const Corpse &corpse) { return corpse.ref == entry.body.ref; });
            if (found != world_.corpses().rend())
                entry.last = found->position;
            if (entry.channel) {
                world_.reward_objective(entry.channel->credit, -.35f);
                world_.reward_objective(world_.lethal_combat_credit(entry.body), .5f);
            }
            if (entry.relief_site) {
                world_.reward_objective(entry.relief_credit, -.65f);
                entry.relief_site.reset();
                entry.relief_credit = {};
            }
            entry.body = {};
            entry.channel.reset();
            entry.renew_at = entry.renew_until = 0;
            ++entry.tally.deaths;
        }
}

void Match::respawn_wave() {
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t i = 0; i < roster_size; ++i) {
            auto &entry = rosters_[team][i];
            if (entry.body)
                continue;
            const auto role = world_.allowed_spawn_role(static_cast<int>(team), roles, entry.role, i);
            if (!role)
                continue;
            entry.role = *role;
            if (deploy(entry, int(team), resurrection_site(int(team), entry.last))) {
                if (int(team) == player_team_ && i == player_slot_)
                    world_.possess(entry.body);
                next_orders_ = now();
            }
        }
}

void Match::advance_channels() {
    const auto &h = field_.terrain.space();
    for (std::size_t team = 0; team < team_count; ++team)
        for (auto &entry : rosters_[team]) {
            if (!entry.channel)
                continue;
            const auto channel = *entry.channel;
            const auto *actor = world_.inspect(entry.body);
            const bool eligible = actor && rules_.sites()[channel.site].revision == channel.revision &&
                                  h.dist(actor->position, channel.start) <= tuning("channel_drift", .10) && within_flag(*actor, channel.site);
            if (!eligible || actor->flash > 0 || !weapon_free(*actor)) {
                if (eligible && actor->flash > 0) {
                    const auto ticks_left = channel.finish > now() ? channel.finish - now() : 0;
                    const float lost_progress = 1.f - static_cast<float>(ticks_left) / rules_.content().channel;
                    world_.reward_objective(channel.credit, -.35f * lost_progress);
                    world_.reward_objective(world_.damage_combat_credit(entry.body), .5f * lost_progress);
                }
                cancel_channel(entry);
                continue;
            }
            if (now() < channel.finish)
                continue;
            cancel_channel(entry);
            const auto change = rules_.finish_channel(channel.site, int(team), now());
            if (change == Change::Defended)
                ++entry.tally.defenses;
            else if (change != Change::None)
                ++entry.tally.assaults;
            if (change != Change::None) {
                const bool defended = change == Change::Defended;
                world_.reward_objective(channel.credit, defended ? 1.75f : .50f);
                assault_credits_[channel.site] = defended ? combat_ai::Credit{} :
                    world_.retain_objective_credit(channel.credit);
                announce_change(channel.site, int(team), change, actor);
            }
        }
}

void Match::advance_orders() {
    const auto &space = field_.terrain.space();
    for (std::size_t team = 0; team < team_count; ++team) {
        const bool adaptive = world_.adaptive_combat(static_cast<int>(team));
        if (adaptive_relief_[team] == adaptive)
            continue;
        adaptive_relief_[team] = adaptive;
        next_orders_ = now();
        for (auto &entry : rosters_[team]) {
            entry.relief_site.reset();
            entry.relief_credit = {};
            world_.set_combat_rotation(entry.body, {});
        }
    }
    if (now() >= next_orders_) {
        const bool leaving_camp = now() < gates_at_ + seconds(15);
        next_orders_ = now() + seconds(leaving_camp ? 1 : 5);
        for (std::size_t team = 0; team < team_count; ++team) {
            auto &roster = rosters_[team];
            const auto &start = field_.starts[team];
            if (adaptive_relief_[team] && world_.ai)
                plan_combat_relief(team);
            else if (world_.chat_model_enabled()) {
                for (auto &entry : roster)
                    entry.relief_site.reset();
            } else if (world_.ai)
                assign_relief(team);
            if (now() >= gates_at_ + seconds(95)) {
                std::array<unsigned, site_count> assigned{};
                std::array<bool, roster_size> tasked{};
                for (std::size_t i = 0; i < roster_size; ++i)
                    if (roster[i].relief_site) {
                        tasked[i] = true;
                        ++assigned[*roster[i].relief_site];
                    }
                for (std::size_t site = 0; site < site_count; ++site) {
                    if (rules_.sites()[site].secured() != int(team))
                        continue;
                    for (unsigned count = 0; count < 2; ++count) {
                        std::optional<std::size_t> choice;
                        double best = std::numeric_limits<double>::infinity();
                        for (std::size_t i = 0; i < roster_size; ++i) {
                            const auto *actor = world_.inspect(roster[i].body);
                            if (!actor || world_.externally_controlled(roster[i].body) || tasked[i] || actor->controller == Controller::Player ||
                                roster[i].channel)
                                continue;
                            const double d = space.dist(actor->position, field_.objectives[site].flag) -
                                             (roster[i].order == site ? 18. : 0.);
                            if (d < best) {
                                best = d;
                                choice = i;
                            }
                        }
                        if (choice) {
                            roster[*choice].order = site;
                            tasked[*choice] = true;
                            ++assigned[site];
                        }
                    }
                }
                for (std::size_t i = 0; i < roster_size; ++i) {
                    auto &entry = roster[i];
                    const auto *actor = world_.inspect(entry.body);
                    if (!actor || world_.externally_controlled(entry.body) || tasked[i] || actor->controller == Controller::Player || entry.channel)
                        continue;
                    double best = std::numeric_limits<double>::infinity();
                    auto choice = entry.order;
                    for (std::size_t site = 0; site < site_count; ++site) {
                        const auto &control = rules_.sites()[site];
                        const double extra = control.secured() == int(team)  ? tuning("held_site_cost", 155.)
                                             : control.attacker == int(team) ? tuning("claim_cost", 45.)
                                                                             : 0.;
                        const double score = space.dist(actor->position, field_.objectives[site].flag) +
                                             assigned[site] * tuning("assignment_cost", 29.) + extra - (entry.order == site ? tuning("existing_order_credit", 24.) : 0.);
                        if (score < best) {
                            best = score;
                            choice = site;
                        }
                    }
                    entry.order = choice;
                    ++assigned[choice];
                }
            }
            for (std::size_t i = 0; i < roster_size; ++i) {
                auto &entry = roster[i];
                const auto *actor = world_.inspect(entry.body);
                if (!actor || world_.externally_controlled(entry.body) || actor->controller == Controller::Player || entry.channel)
                    continue;
                if (leaving_camp && start.progress(field_.terrain, actor->position) < 15.) {
                    world_.set_battleground_order(entry.body, {start.point(field_.terrain, gate_lane(i) * .77, 18.),
                                                               0, 0, true, TacticalOrder::Combat::Native, {}},
                                                  {.site = {}, .essential = true, .post = {}});
                    continue;
                }
                const auto site = entry.relief_site.value_or(entry.order);
                const auto flag = field_.objectives[site].flag;
                const bool defending = rules_.sites()[site].secured() == int(team);
                const double angle = i * 2.3999632297 + team * .9;
                const double spread = defending ? 5.5 + 1.4 * (i % 3) : 2.75;
                auto goal = field_.terrain.surface(
                    space.offset(flag, spread * std::cos(angle), 0, spread * std::sin(angle)));
                if (!field_.terrain.legal(goal))
                    goal = flag;
                // Guards watch different sectors of the approaches. Passing
                // traffic in those sectors is only a sighting beyond local reach.
                const double sweep = std::sin(now() * limits::step * .42 + i * 1.7) * .62;
                const auto look = space.offset(goal, std::cos(angle + sweep) * 32., 0, std::sin(angle + sweep) * 32.);
                const auto &attack = world_.catalog().attacks.at(world_.catalog().units.at(actor->base).attack);
                const double contact = std::max(defending ? tuning("defend_contact", 17.) : tuning("attack_contact", 15.), attack.reach(actor->values) + .5);
                const auto &control = rules_.sites()[site];
                const bool contested = (control.owner == int(team) && control.attacker >= 0) ||
                                       (adaptive_relief_[team] && entry.relief_site.has_value());
                world_.set_battleground_order(entry.body, {goal, defending ? tuning("defend_leash", 20.) : 0., contact, false,
                                                           TacticalOrder::Combat::Adaptive, look, true},
                                               {chat_objectives[site], defending ? 2U : 0U, contested, false, {}});
            }
        }
    }
    if (world_.adaptive_combat())
        refresh_combat_objectives();
    if (!world_.ai || now() % 12 != 0)
        return;
    for (std::size_t team = 0; team < team_count; ++team)
        for (std::size_t site = 0; site < site_count; ++site) {
            auto &roster = rosters_[team];
            if (!rules_.can_channel(site, int(team), now()) ||
                std::any_of(roster.begin(), roster.end(), [&](const Soldier &entry) {
                    return entry.channel && entry.channel->site == site;
                }))
                continue;
            for (auto &entry : roster) {
                const auto *actor = world_.inspect(entry.body);
                const auto *response = world_.chat_assignment(entry.body);
                const bool assigned = response && !response->response.empty()
                                          ? response->destination == chat_objectives[site]
                                          : entry.relief_site.value_or(entry.order) == site;
                // Native orders may start a channel for a traditional squad.
                // An autonomous pilot must issue Use on the chosen flag itself.
                if (assigned && actor && actor->ai && actor->controller != Controller::Player &&
                    !world_.externally_controlled(entry.body) && !world_.autonomous_policy(entry.body) &&
                    request_channel(entry.body, site))
                    break;
            }
        }
}

void Match::fill_supply(std::size_t site) {
    supply_seed_ = 1664525U * supply_seed_ + 1013904223U;
    auto &supply = supplies_[site];
    supply = {static_cast<Pickup>((supply_seed_ >> 16) % pickup_count), 0, true};
    world_.set_prop_enabled(
        world_.objects()[field_.objectives[site].supplies[static_cast<std::size_t>(supply.type)]].handle,
        true);
}

void Match::advance_supplies() {
    pickup_effects_.step();
    const auto &h = field_.terrain.space();
    for (std::size_t i = 0; i < site_count; ++i) {
        auto &supply = supplies_[i];
        if (!supply.available && now() >= supply.ready_at)
            fill_supply(i);
        if (!supply.available)
            continue;
        const auto at = field_.objectives[i].pickup;
        Soldier *recipient = nullptr;
        double best = supply_reach;
        for (auto &roster : rosters_)
            for (auto &entry : roster)
                if (const auto *actor = world_.inspect(entry.body); actor && !actor->airborne) {
                    const double distance = h.dist(actor->position, at);
                    if (distance < best) {
                        best = distance;
                        recipient = &entry;
                    }
                }
        if (!recipient)
            continue;
        auto &entry = *recipient;
        const auto type = static_cast<std::size_t>(supply.type);
        constexpr std::array pickup_keys{"swiftness", "renewal", "fury"};
        const auto key = match_label(world_.catalog(), "coppermere:field", "pickup_" + std::to_string(type), pickup_keys[type]);
        const bool composed = pickup_effects_.has(key);
        if (composed && !pickup_effects_.apply(key, entry.body)) continue;
        world_.set_prop_enabled(world_.objects()[field_.objectives[i].supplies[type]].handle, false);
        supply.available = false;
        supply.ready_at = now() + pickup_delay;
        ++entry.tally.pickups;
        if (!composed) switch (supply.type) {
        case Pickup::Swiftness:
            world_.add_modifier(entry.body, {swiftness_source, Value::MoveSpeed, 0, 2., now() + seconds(10)});
            break;
        case Pickup::Renewal:
            entry.renew_at = now() + seconds(1);
            entry.renew_until = now() + seconds(10);
            break;
        case Pickup::Fury:
            world_.add_modifier(entry.body,
                                {fury_source, Value::DamageMultiplier, 0, 1.3, now() + seconds(60)});
            world_.add_modifier(entry.body,
                                {fury_source, Value::DamageTakenMultiplier, 0, 1.1, now() + seconds(60)});
            break;
        case Pickup::Count:
            break;
        }
        if (entry.body == world_.possessed())
            notice(pickup_names[type], Cue::Pickup, player_team_);
    }
    for (auto &roster : rosters_)
        for (auto &entry : roster) {
            if (!entry.renew_at)
                continue;
            const auto *actor = world_.inspect(entry.body);
            if (!actor || actor->flash > 0 || now() > entry.renew_until) {
                entry.renew_at = entry.renew_until = 0;
                continue;
            }
            if (now() >= entry.renew_at) {
                world_.restore_value(entry.body, Value::HealthCurrent,
                                     actor->values.effective(Value::MaxHealth) * .1);
                if (actor->values.has_mana())
                    world_.restore_value(entry.body, Value::ManaCurrent,
                                         actor->values.effective(Value::MaxMana) * .1);
                entry.renew_at += seconds(1);
            }
        }
}

void Match::update_wading() {
    const auto &terrain = field_.terrain;
    const auto &h = terrain.space();
    for (auto &roster : rosters_)
        for (auto &entry : roster) {
            const auto *actor = world_.inspect(entry.body);
            if (!actor)
                continue;
            const double height = h.height(actor->position);
            const bool wet = terrain.flooded(h.ground(actor->position), height);
            if (wet == entry.wading)
                continue;
            entry.wading = wet;
            if (wet)
                world_.add_modifier(entry.body, {std::string(wading_source), Value::MoveSpeed, 0, 4. / 7.});
            else
                world_.remove_modifier(entry.body, std::string(wading_source));
        }
}

void Match::show_site(std::size_t index) {
    const auto &at = field_.objectives[index];
    const auto &control = rules_.sites()[index];
    const auto object = [&](std::size_t i) { return world_.objects()[i].handle; };
    const bool visible = now() >= control.banner_at;
    const int faction = control.attacker >= 0 ? control.attacker : control.owner;
    world_.set_prop_enabled(object(at.banner), visible && control.attacker < 0);
    world_.set_prop_enabled(object(at.contested), visible && control.attacker >= 0);
    world_.set_prop_enabled(object(at.beacon), visible && faction >= 0);
    world_.set_prop_faction(object(at.banner), control.owner);
    world_.set_prop_faction(object(at.contested), control.attacker);
    world_.set_prop_faction(object(at.beacon), faction);
    world_.set_prop_faction(object(at.lantern), control.secured());
}

void Match::announce_change(std::size_t site, int team, Change change, const Actor *actor) {
    show_site(site);
    const bool defense = change == Change::Defended, capture = change == Change::Captured;
    if (defense)
        reward_relief(team, site, 1.35f);
    if (capture) {
        world_.reward_objective(assault_credits_[site], 1.2f);
        assault_credits_[site] = {};
        reward_relief(team, site, .65f);
        reward_relief(1 - team, site, -.8f);
    }

    const auto &faction = world_.catalog().factions[team].name;
    const std::string objective = std::string(" the ") + match_label(world_.catalog(), "coppermere:field", "site_" + std::to_string(site), districts[site].name).data() + '.';
    if (capture) {
        notice(faction + " has taken" + objective, Cue::Capture, team);
        return;
    }
    const auto name = actor ? world_.chat_speaker(*actor) : faction;
    const auto verb = defense ? "defended" : change == Change::Claimed ? "claimed" : "assaulted";
    notice(name + (name == "You" ? " have " : " has ") + verb + objective,
           defense ? Cue::Defense : Cue::Objective, team);
}

void Match::notice(std::string message, Cue cue, int team) {
    if (notices_.size() >= 8)
        notices_.pop_front();
    notices_.push_back({std::move(message), team, now(), cue, ++notice_sequence_});
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (phase_ == Phase::Deployment || phase_ == Phase::Complete)
        return;
    update_wading();
    world_.step();
    record_deaths();
    if (phase_ == Phase::Preparation) {
        if (now() == gates_at_)
            open_gates();
        else if (now() % seconds(1) == 0)
            advance_muster();
        return;
    }
    const auto changes = rules_.advance(now());
    if (rules_.scripted()) for (std::size_t i = 0; i < site_count; ++i) show_site(i);
    for (std::size_t team = 0; team < team_count; ++team)
        if (!warned_[team] && rules_.scores()[team].resources >= rules_.content().warning) {
            warned_[team] = true;
            notice(world_.catalog().factions[team].name + " is close to victory.", Cue::NearVictory, int(team));
        }
    if (rules_.complete()) {
        phase_ = Phase::Complete;
        world_.player_intent({.target = {}, .cancelled = true});
        for (auto &roster : rosters_)
            for (auto &entry : roster)
                cancel_channel(entry);
        const int winner = rules_.winner();
        notice(winner < 0 ? "The battle ended in a draw." : world_.catalog().factions[winner].name + " wins.",
               Cue::Victory, winner);
        return;
    }
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &control = rules_.sites()[i];
        if (changes[i] != Change::None)
            announce_change(i, control.secured(), changes[i]);
        else if (control.banner_at == now())
            show_site(i);
    }
    advance_channels();
    if (now() == next_wave_) {
        next_wave_ += match_ticks(world_.catalog(), "coppermere:field", "wave_ticks", wave_time);
        respawn_wave();
    }
    advance_scouting();
    advance_orders();
    advance_supplies();
}

MatchHudView Match::objective_view() const {
    std::array<h3::Vec, site_count> points;
    std::array<const char *, site_count> labels;
    for (std::size_t i = 0; i < site_count; ++i) { points[i] = field_.objectives[i].flag; labels[i] = districts[i].name; }
    return project_control_match(world_.catalog(), "coppermere:field", rules_.host(), points, labels, now());
}
} // namespace curved::coppermere
