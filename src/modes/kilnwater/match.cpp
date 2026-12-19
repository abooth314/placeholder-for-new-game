#include "modes/kilnwater/match.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::kilnwater {
namespace {

constexpr std::array role_mix{0u, 1u, 3u, 4u, 2u, 0u, 5u, 2u, 1u, 0u};
constexpr Tick guard_wait = seconds(20), credit_window = seconds(12), supply_wait = seconds(55);
constexpr char rank_source[] = "kilnwater:field_rank";

double remaining(Tick now, Tick end) {
    return now < end ? (end - now) * limits::step : 0.;
}

double heading(const h3::Space &space, h3::Vec from, h3::Vec to) {
    const auto frame = space.frame(from);
    const auto ray = space.log(from, to);
    return std::atan2(space.dot(ray, frame.east), space.dot(ray, frame.north));
}

} // namespace

Match::Match(const Catalog &catalog, const Battlefield &field, Rules rules, SpawnRosters rosters)
    : field_(field), rules_(prepared_rules(catalog, rules)),
      world_(catalog, field.terrain, false, teams * roster_size, std::span(field.props), false, std::move(rosters)) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (!rules_.target || !rules_.staging || !rules_.clock || !rules_.wave)
        throw std::invalid_argument("Kilnwater needs a positive target and match timers");
    world_.set_combat_battlefield(id);
    policy_.bind(catalog, "kilnwater:narrows");
    policy_.parameter("target", rules_.target);
    pickup_effects_.bind(world_, "kilnwater:narrows");
    world_.reinforce_rate = 0.;
    world_.combat = world_.ai = false;
    world_.enable_battleground_stealth();
    world_.set_autonomous_object_handlers([](Handle, Handle, std::vector<AutonomousObject> &) {}, {}, [this](Handle pilot) {
        AutonomousMatchContext context;
        if (const auto *a = world_.inspect(pilot); a && a->faction >= 0 && a->faction < teams) {
            context.team_score = float(score_[a->faction]); context.opposing_score = float(score_[1-a->faction]);
            context.score_limit = float(rules_.target);
        }
        return context;
    });
    world_.set_mount_admission([this](Handle) { return phase_ == Phase::Battle; });
    world_.observe_actor_damage([this](const ActorDamage &hit) { record_damage(hit); });
    world_.set_team_chat_map("kilnwater", {
        {"southshore",field_.starts[0].muster,"Southshore"},{"tarrenmill",field_.starts[1].muster,"Tarren Mill"},
        {"bridge",field_.source_surface(2179.42448,655.52018),"Eastern River Bridge"},
        {"barn",field_.source_surface(2482.80827,696.63053),"Tarren Mill Barn"},
        {"docks",field_.dock_point(0.,12.,.35),"Southshore Docks"},
        {"fields",field_.source_surface(2200.,1650.),"Hillsbrad Fields"}});
    for (int team = 0; team < teams; ++team)
        for (unsigned i = 0; i < roster_size; ++i) {
            auto &slot = roster_[team][i];
            slot.role = i < fighters ? role_mix[i % role_mix.size()] : (i % 2 ? 1 : 0);
            if ((i >= fighters || world_.allowed_spawn_role(team, roles, slot.role, i)) && !deploy(team, i, false))
                throw std::runtime_error("Kilnwater roster could not stage team " + std::to_string(team) +
                                         " slot " + std::to_string(i));
        }
}

bool Match::deploy(int team, unsigned index, bool replacement) {
    auto &slot = roster_[team][index];
    const auto &terrain = world_.terrain();
    const auto &space = terrain.space();
    const bool guard = index >= fighters;
    const auto preferred = guard ? std::optional{slot.role} : world_.allowed_spawn_role(team, roles, slot.role, index);
    if (!preferred)
        return false;
    const double lane = (static_cast<double>(index % 8) - 3.5) * 2.56;
    const double row = static_cast<double>(index / 8) * 2.97;
    const auto start = guard ? field_.guard_posts[team][index - fighters]
                       : replacement ? field_.return_point(team,index)
                                     : field_.starts[team].point(terrain, lane, -5. - row);
    const auto anchor=replacement && !guard?field_.graves[team]:field_.starts[team].muster;
    const auto yaw=[&](h3::Vec point) {
        return guard?heading(space,point,field_.starts[1-team].gate):
            space.transport_yaw(anchor,point,replacement?field_.grave_yaws[team]:field_.starts[team].yaw);
    };
    auto body = world_.spawn(roles[*preferred], team, start, yaw(start),
                              guard ? ActorRole::Npc : ActorRole::Field);
    // Source towns have irregular streets and furnishings. Ordinary validated
    // spawns search nearby clear support rather than clearing the town for a grid.
    for(unsigned attempt=0;!body && attempt<90;++attempt) {
        const double angle=(attempt+index*13)*2.39996323;
        const double radius=2.1*std::sqrt(double(attempt+1));
        const auto candidate=replacement && !guard && team==0?field_.return_point(team,(index+attempt+1)%fighters):
            space.offset(anchor,std::sin(angle)*radius,0.,std::cos(angle)*radius);
        body=world_.spawn(roles[*preferred],team,candidate,yaw(candidate),
                          guard?ActorRole::Npc:ActorRole::Field);
    }
    if (!body)
        return false;
    slot = {body, *preferred};
    if (replacement && !guard)
        slot.route_leg = 1;
    if (guard) {
        world_.add_modifier(body, {"kilnwater:guard", Value::MaxHealth, 0., 1.42, 0});
        world_.add_modifier(body, {"kilnwater:guard", Value::DamageMultiplier, 0., 1.14, 0});
        world_.restore_value(body, Value::HealthCurrent, world_.inspect(body)->values.effective(Value::MaxHealth));
    }
    return true;
}

std::optional<unsigned> Match::slot_index(Handle handle, int team) const {
    if (!handle || team < 0 || team >= teams)
        return {};
    const auto &roster = roster_[team];
    const auto slot = std::ranges::find(roster, handle, &Slot::body);
    if (slot == roster.end())
        return {};
    return static_cast<unsigned>(slot - roster.begin());
}

void Match::start() {
    if (phase_ == Phase::Deployment) {
        phase_ = Phase::Staging;
        opens_at_ = now() + rules_.staging;
    }
}

bool Match::possess(Handle handle) {
    const auto *actor = world_.inspect(handle);
    const auto index = actor ? slot_index(handle, actor->faction) : std::nullopt;
    if (!index || *index >= fighters || phase_ == Phase::Complete || awaiting_wave() || !world_.possess(handle))
        return false;
    player_team_ = actor->faction;
    player_slot_ = *index;
    start();
    return true;
}

bool Match::join(int team, std::size_t role) {
    if (team < 0 || team >= teams || role >= roles.size() || !world_.spawn_class_allowed(team, roles[role]))
        return false;
    for (unsigned i = 0; i < fighters; ++i) {
        const auto &slot = roster_[team][i];
        if (slot.role == role && possess(slot.body))
            return true;
    }
    return false;
}

void Match::watch() {
    world_.end_player_session();
    player_team_ = -1;
    start();
}

bool Match::set_field_supplies(bool enabled) {
    if (phase_ != Phase::Deployment)
        return false;
    rules_.field_supplies = enabled;
    return true;
}

void Match::set_prop(std::size_t index, bool enabled) {
    world_.set_prop_enabled(world_.objects()[index].handle, enabled);
}

void Match::release_gates() {
    phase_ = Phase::Battle;
    ends_at_ = now() + rules_.clock;
    next_wave_ = now() + rules_.wave;
    for (const auto &start : field_.starts)
        set_prop(start.barrier, false);
    for (const auto index : field_.supplies)
        set_prop(index, rules_.field_supplies);
    world_.ai = world_.combat = true;
    events_.gates = true;
    issue_orders();
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
}

void Match::record_damage(const ActorDamage &hit) {
    if (phase_ == Phase::Complete)
        return;
    for (int team = 0; team < teams; ++team) {
        const auto target = slot_index(hit.victim, team);
        if (!target)
            continue;
        const int enemy = 1 - team;
        const bool hostile = phase_ == Phase::Battle && hit.source_faction == enemy;
        if (hostile && hit.attacker && *target < fighters) {
            const auto index = slot_index(world_.resolve(hit.attacker), enemy);
            if (index && *index < fighters)
                roster_[team][*target].tags[*index] = {hit.attacker, now() + tuning_ticks("credit_window", credit_window)};
        }
        if (hit.lethal)
            casualties_.at(casualty_count_++) = {team, *target, hostile ? enemy : -1};
        return;
    }
}

void Match::award_participation(int team, const Slot &victim) {
    for (unsigned i = 0; i < fighters; ++i) {
        const auto tag = victim.tags[i];
        auto &entry = roster_[team][i];
        if (tag.until <= now() || tag.ref != entry.body.ref || !world_.inspect(entry.body))
            continue;
        const unsigned previous = std::min(static_cast<unsigned>(tuning("max_rank", max_rank)), entry.honorable / static_cast<unsigned>(tuning("kills_per_rank", kills_per_rank)));
        ++entry.honorable;
        ++stats_.rank_credits;
        const unsigned rank = std::min(static_cast<unsigned>(tuning("max_rank", max_rank)), entry.honorable / static_cast<unsigned>(tuning("kills_per_rank", kills_per_rank)));
        if (rank == previous)
            continue;
        const double multiplier = 1. + static_cast<double>(rank) * tuning("rank_bonus", .01);
        for (const auto value : {Value::MaxHealth, Value::DamageMultiplier, Value::HealMultiplier})
            world_.add_modifier(entry.body, {rank_source, value, 0., multiplier, 0});
        ++stats_.rank_advances;
        events_.rank |= entry.body == world_.possessed();
    }
}

void Match::settle_deaths() {
    for (std::size_t i = 0; i < casualty_count_; ++i) {
        const auto [team, index, enemy] = casualties_[i];
        auto &slot = roster_[team][index];
        const bool guard = index >= fighters;
        if (phase_ == Phase::Battle && enemy >= 0) {
            const auto points = static_cast<unsigned>(tuning(guard ? "guard_points" : "kill_points", 1));
            if (!policy_event({"kill", enemy, int(index), points, guard ? "guard" : "fighter"}))
                score_[enemy] += points;
            ++(guard ? stats_.guard_kills : stats_.fighter_kills)[enemy];
            if (!guard)
                award_participation(enemy, slot);
            events_.score = true;
            if (phase_ == Phase::Battle && score_[enemy] >= rules_.target)
                finish(Decision::Cap, enemy);
        }
        ++stats_.deaths;
        slot.body = {};
        slot.honorable = 0;
        slot.available_at = guard ? now() + tuning_ticks("guard_wait", guard_wait) : next_wave_;
        slot.tags = {};
    }
    casualty_count_ = 0;
}

void Match::finish(Decision reason, int winner) {
    if (phase_ == Phase::Complete || policy_event({"result", winner, -1, 0, reason == Decision::Clock ? "clock" : "cap"}))
        return;
    commit_finish(reason, winner);
}

bool Match::policy_event(const MatchProgramEvent &event) {
    if (policy_.complete())
        return true;
    MatchPolicySnapshot snapshot{{int(score_[0]), int(score_[1])}, {1000000, 1000000}};
    auto plan = policy_.plan(event, now(), snapshot);
    if (!plan)
        return false;
    score_[0] = unsigned(plan->scores[0]);
    score_[1] = unsigned(plan->scores[1]);
    if (plan->state.complete) {
        const auto reason = plan->state.reason == "cap" ? Decision::Cap :
                            plan->state.reason == "clock" ? Decision::Clock : Decision::Script;
        commit_finish(reason, plan->state.winner);
    }
    policy_.commit(std::move(*plan));
    return true;
}

void Match::commit_finish(Decision reason, int winner) {
    if (phase_ == Phase::Complete)
        return;
    phase_ = Phase::Complete;
    decision_ = reason;
    winner_ = winner;
    world_.combat = false;
    events_.result = true;
}

void Match::reinforce() {
    const bool wave = now() >= next_wave_;
    if (wave) {
        next_wave_ += rules_.wave;
        ++stats_.waves;
    }
    for (int team = 0; team < teams; ++team)
        for (unsigned i = 0; i < roster_size; ++i) {
            auto &entry = roster_[team][i];
            if (entry.body || now() < entry.available_at || (i < fighters && !wave))
                continue;
            if (!deploy(team, i, true)) {
                entry.available_at = i < fighters ? next_wave_ : now() + seconds(1);
                continue;
            }
            if (i >= fighters) {
                ++stats_.guard_returns;
                continue;
            }
            ++stats_.respawns;
            if (team == player_team_ && i == player_slot_ && world_.possess(entry.body)) {
                events_.respawn = true;
                ++stats_.player_returns;
            }
        }
}

void Match::issue_orders() {
    const auto &space = world_.terrain().space();
    for (int team = 0; team < teams; ++team)
        for (unsigned i = 0; i < roster_size; ++i) {
            auto &entry = roster_[team][i];
            const auto *actor = world_.inspect(entry.body);
            if (!actor || world_.externally_controlled(entry.body) || actor->controller != Controller::SquadAI)
                continue;
            if (i >= fighters) {
                const auto index = i - fighters;
                const bool patrol = (now() / tuning_ticks("patrol_ticks", seconds(12)) + index) % 2 == 0;
                const auto post = field_.guard_posts[team][patrol ? index ^ 2U : index];
                world_.set_tactical_order(entry.body, post, 13., 16., false, TacticalOrder::Combat::Native,
                                          field_.starts[1 - team].gate, true);
                continue;
            }
            const auto route=battle_route();
            const auto point=[&](unsigned leg) {
                const auto at=route[team==0?leg:route.size()-1-leg];
                const double spread=(static_cast<double>(i%5)-2.)*1.4;
                return field_.surface({at.west+spread,at.north});
            };
            if (entry.route_leg + 1 < route.size() && space.dist(actor->position,point(entry.route_leg))<9.)
                ++entry.route_leg;
            const auto goal=point(entry.route_leg);
            world_.set_tactical_order(entry.body, goal, 0., 24., false, TacticalOrder::Combat::Adaptive, {}, true);
            world_.set_combat_objective(entry.body, {goal, CombatDuty::Assault, false, 0, 0, 0, -2,
                static_cast<float>(score_[team]) / rules_.target, static_cast<float>(score_[1 - team]) / rules_.target});
        }
}

bool Match::supply_ready(std::size_t i) const {
    return phase_ == Phase::Battle && rules_.field_supplies && now() >= supply_at_.at(i);
}

void Match::update_supplies() {
    pickup_effects_.step();
    const auto &space = world_.terrain().space();
    for (std::size_t i = 0; i < field_.supplies.size(); ++i) {
        if (!supply_ready(i))
            continue;
        const auto index = field_.supplies[i];
        const auto &supply = field_.props[index];
        if (now() == supply_at_[i])
            set_prop(index, true);
        Handle collector;
        for (const auto &team : roster_) {
            for (unsigned slot = 0; slot < fighters; ++slot) {
                const auto *actor = world_.inspect(team[slot].body);
                if (actor && !actor->airborne && !(actor->handle == world_.possessed() && world_.player_noclip()) &&
                    space.dist(actor->position, supply.position) <= supply.ground_effect.trigger_radius &&
                    (!collector || actor->handle.ref < collector.ref))
                    collector = actor->handle;
            }
        }
        const auto *actor = world_.inspect(collector);
        if (!actor)
            continue;
        const auto key = match_label(world_.catalog(), "kilnwater:narrows", i == 0 ? "pickup_0" : "pickup_1", i == 0 ? "swiftness" : "renewal");
        const bool composed = pickup_effects_.has(key);
        if (composed && !pickup_effects_.apply(key, collector)) continue;
        if (!composed) {
        if (i == 0) {
            if (!world_.add_modifier(collector, {"kilnwater:swiftness", Value::MoveSpeed, 0., 1.40, now() + seconds(10)}))
                continue;
        } else {
            world_.restore_value(collector, Value::HealthCurrent, .35 * actor->values.effective(Value::MaxHealth));
            world_.restore_value(collector, Value::ManaCurrent, .35 * actor->values.effective(Value::MaxMana));
        }
        }
        set_prop(index, false);
        supply_at_[i] = now() + tuning_ticks("supply_wait", supply_wait);
        if (collector == world_.possessed()) {
            ++stats_.pickup_player;
            events_.supply = true;
        } else {
            ++stats_.pickup_bot;
        }
    }
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    events_ = {};
    if (phase_ == Phase::Deployment || phase_ == Phase::Complete)
        return;
    world_.step();
    if (phase_ == Phase::Staging) {
        settle_deaths();
        if (now() >= opens_at_)
            release_gates();
        return;
    }
    settle_deaths();
    if (phase_ == Phase::Complete)
        return;
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
    if (phase_ == Phase::Complete)
        return;
    if (now() >= ends_at_) {
        finish(Decision::Clock, score_[0] == score_[1] ? -1 : score_[0] > score_[1] ? 0 : 1);
        return;
    }
    reinforce();
    update_supplies();
    if (now() % 16 == 0)
        issue_orders();
}

unsigned Match::honorable_kills(Handle handle) const {
    const auto *actor = world_.inspect(handle);
    const auto index = actor ? slot_index(handle, actor->faction) : std::nullopt;
    return index && *index < fighters ? roster_[actor->faction][*index].honorable : 0;
}

unsigned Match::rank(Handle handle) const { return std::min(static_cast<unsigned>(tuning("max_rank", max_rank)), honorable_kills(handle) / static_cast<unsigned>(tuning("kills_per_rank", kills_per_rank))); }
double Match::opens_in() const { return phase_ == Phase::Staging ? remaining(now(), opens_at_) : 0.; }
double Match::match_time() const { return phase_ == Phase::Battle || phase_ == Phase::Complete ? remaining(now(), ends_at_)
                                                                                             : rules_.clock * limits::step; }
double Match::wave_in() const { return awaiting_wave() ? remaining(now(), next_wave_) : 0.; }

} // namespace curved::kilnwater
