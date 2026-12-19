#include "modes/tideglass/match.hpp"
#include "modes/tideglass/ship.hpp"
#include "modes/match_projection.hpp"
#include "world/structure.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace curved::tideglass {
namespace {

constexpr std::array<std::size_t, roster_size> starting_roles{3, 1, 0, 2, 4, 5, 1, 2};
constexpr std::array opening{
    std::array<std::size_t, roster_size>{0, 0, 1, 1, 1, 2, 2, 0},
    std::array<std::size_t, roster_size>{2, 2, 1, 1, 1, 0, 0, 2},
};
constexpr std::array cooldowns{seconds(75), seconds(65), seconds(100)};
constexpr char swiftness[] = "tideglass:swiftness";
constexpr char fury[] = "tideglass:fury";

double seconds_left(Tick end, Tick now) {
    return end > now ? (end - now) * limits::step : 0.;
}

bool hands_free(const Actor &actor) {
    return actor.mount.phase == MountPhase::Foot && !actor.water.swimming() &&
           (actor.weapon.phase == WeaponPhase::Idle || actor.weapon.phase == WeaponPhase::Recover);
}

double lane(std::size_t slot) {
    return (static_cast<int>(slot % 4) * 2 - 3) * 1.11;
}

} // namespace

Match::Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters)
    : field_(field),
      world_(catalog, field.terrain, false, roster_size * team_count,
             std::span(field.props), false, std::move(rosters)), rules_(catalog) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (catalog.factions.size() != team_count)
        throw std::runtime_error("Tideglass Reach needs two crews");
    world_.combat = false;
    pickup_effects_.bind(world_, "tideglass:reach");
    world_.reinforce_rate = 0;
    world_.set_combat_battlefield(scenario_id);
    world_.enable_battleground_stealth();
    install_scripted_observations();
    // Publish factual, validated mode objects to both the learned and Lua
    // control providers. The policy chooses goals and requests interactions;
    // this mode still owns channel admission and the resulting match state.
    world_.set_autonomous_object_handlers(
        [this](Handle pilot, Handle body, auto &objects) {
            const auto *actor=world_.inspect(pilot);
            if(phase_!=Phase::Battle || pilot!=body || !actor || !entry(pilot))return;
            const bool scripted = world_.externally_controlled(pilot);
            for(std::size_t i=0;i<site_count;++i) {
                const auto &control=rules_.sites()[i];
                AutonomousObject site{.id=autonomous_object_id(AutonomousKind::Site,i+1),
                    .kind=AutonomousKind::Site,.point=field_.posts[i].point,
                    .team=control.challenger>=0?control.challenger:control.owner,
                    .knowledge=AutonomousKnowledge::Public};
                site.available=rules_.can_channel(i,actor->faction,now());
                site.contested=control.challenger>=0;
                site.interactable=site.available;
                site.use_radius=post_reach;
                if (scripted) {
                    site.variant = static_cast<int>(i + 1);
                    site.team = control.owner;
                    site.seconds = static_cast<float>(seconds_left(control.due, now()));
                    for (const auto &ally : teams_[actor->faction]) {
                        if (!ally.channel || ally.channel->site != i) continue;
                        site.occupied = true;
                        site.parent = ally.body.ref;
                        break;
                    }
                }
                objects.push_back(site);
            }
            if(actor->faction==1) {
                const auto route=landing_exit_route();
                for(std::size_t i=0;i<route.size();++i) {
                    AutonomousObject waypoint{.id=autonomous_object_id(AutonomousKind::Portal,100+i),
                        .kind=AutonomousKind::Portal,.point=route[i],.team=1,
                        .knowledge=AutonomousKnowledge::Public};
                    waypoint.variant=100+static_cast<int>(i);
                    objects.push_back(waypoint);
                }
            }
        },
        [this](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
            if(pilot!=body)return false;
            for(std::size_t i=0;i<site_count;++i)
                if(id==autonomous_object_id(AutonomousKind::Site,i+1))return request_channel(pilot,i);
            return false;
        },
        [this](Handle pilot) {
            const auto *actor=world_.inspect(pilot);
            if(!actor || actor->faction<0 || actor->faction>=int(team_count))return AutonomousMatchContext{};
            const auto team=static_cast<std::size_t>(actor->faction);
            return AutonomousMatchContext{.team_score=float(rules_.scores()[team]),
                .opposing_score=float(rules_.scores()[1-team]),.seconds_left=float(battle_remaining()*limits::step),
                .score_limit=float(rules_.content().cap)};
        });
    world_.set_mount_admission([this](Handle body) {
        const auto *soldier = entry(body);
        const auto *actor = world_.inspect(body);
        return phase_ == Phase::Battle && actor && actor->water.mode == water::Mode::Dry &&
               soldier && !soldier->channel;
    });
    std::vector<ChatSite> chat_sites;
    for (std::size_t i = 0; i < site_count; ++i)
        chat_sites.push_back({districts[i].key, field_.posts[i].point, std::string(match_label(world_.catalog(), "tideglass:reach", "site_" + std::to_string(i), districts[i].name))});
    chat_sites.push_back({"west_trestle", field_.bridge_point(0, 0, 0), crossings[0].name});
    chat_sites.push_back({"east_span", field_.bridge_point(1, 0, 0), crossings[1].name});
    world_.set_team_chat_map("tideglass", std::move(chat_sites));
    for (int team = 0; team < int(team_count); ++team) {
        const auto &start = field_.bases[team].start;
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &soldier = teams_[team][slot];
            soldier.role = static_cast<std::size_t>(tuning_table("starting_roles", slot, starting_roles[slot]));
            const auto &space = field_.terrain.space();
            const auto ship = field_.fixed(ship_fit::site,camps[1].grade);
            // The dated 2012 pregame view begins with Horde players in the
            // hold. Later dock footage starts after players could have moved;
            // the present client spawn position remains unverified.
            const auto at = team == 1
                ? space.offset(ship,lane(slot),ship_fit::hold_floor+.025,9.2+3.0*(slot/4),ship_fit::yaw())
                : start.point(field_.terrain, lane(slot), -8.5 - 3.3 * (slot / 4));
            const auto stairs=space.offset(ship,0.,ship_fit::hold_floor+.025,6.,ship_fit::yaw());
            const double yaw=team==1?field_.heading(at,stairs):start.heading(field_.terrain,at);
            soldier.last = at;
            if (const auto role = world_.allowed_spawn_role(team, roles, soldier.role, slot)) {
                soldier.role = *role;
                if (!deploy(soldier, team, at, yaw))
                    throw std::runtime_error("Could not muster Tideglass soldier " + std::to_string(slot + 1));
                soldier.ship_muster = team == 1;
            }
        }
    }
}

bool Match::deploy(Soldier &soldier, int team, h3::Vec point, double yaw) {
    // A measured normal-height anchor is only an authoring request. Resolve
    // its actual native upper floor before spawn admission, so the ship's
    // roster cannot snap to the seabed/shore navigation component below it.
    const auto &space=field_.terrain.space();
    auto supported=point;double gap=.30;
    for(const auto &object:world_.objects()) {
        if(!object.enabled||object.walk_surfaces.empty()||space.dist(object.position,point)>object.collision_bound+2.)continue;
        for(const auto foot:structure_supports(object,space,point)) {
            const double distance=space.dist(foot,point);
            if(distance<gap){gap=distance;supported=foot;}
        }
    }
    yaw=space.transport_yaw(point,supported,yaw);point=supported;
    const auto body = world_.spawn(roles[soldier.role], team, point, yaw);
    if (!body)
        return false;
    soldier.body = body;
    soldier.ship_muster = false;
    soldier.ship_exit_stage = 0;
    soldier.last = world_.inspect(body)->position;
    soldier.renewal_at = soldier.renewal_until = 0;
    return true;
}

void Match::enable(std::size_t index, bool enabled) {
    world_.set_prop_enabled(world_.objects().at(index).handle, enabled);
}

void Match::announce(std::string text, Cue cue, int team, std::optional<h3::Vec> location) {
    if (notices_.size() == 12)
        notices_.pop_front();
    notices_.push_back({std::move(text), cue, now(), team, location});
    ++notice_sequence_;
}

void Match::begin() {
    if (phase_ != Phase::Deployment)
        return;
    phase_ = Phase::Preparation;
    gates_at_ = now() + tuning_ticks("preparation_ticks", battleground_preparation_ticks);
    announce("Gates open in " + std::to_string(battleground_preparation_seconds) + " seconds.", Cue::Muster);
}

void Match::release_gates() {
    for (const auto &base : field_.bases) {
        enable(base.start.barrier, false);
        for (const auto leaf : base.open)
            enable(leaf, true);
    }
    for (std::size_t i = 0; i < site_count; ++i) {
        pickups_[i].available = true;
        enable(field_.posts[i].pickup, true);
    }
    rules_ = Rules(world_.catalog(), now());
    wave_at_ = now() + match_ticks(world_.catalog(), "tideglass:reach", "wave_ticks", wave_period);
    orders_at_ = now();
    phase_ = Phase::Battle;
    world_.combat = true;
    announce("Gates open. Claim Lighthouse, Waterworks and Mines.", Cue::Gates);
}

std::array<h3::Vec,12> Match::landing_exit_route() const {
    const auto &space=field_.terrain.space();
    const auto ship=field_.fixed(ship_fit::site,camps[1].grade);
    const auto &base=field_.bases[1].start;
    const auto aboard=[&](double x,double y,double z){return space.offset(ship,x,y,z,ship_fit::yaw());};
    const auto dock=[&](double x,double z){return space.offset(base.gate,x,0,z,base.yaw);};
    return {aboard(0.,ship_fit::hold_floor,6.),aboard(0.,.025,-7.),
        aboard(5.,.025,-9.),aboard(7.3,.025,-8.5),aboard(8.05,.025,0.),dock(-19.,-13.),dock(-12.5,-13.),
        dock(-10.,-14.5),dock(-5.2,-15.8),dock(5.2,-15.8),dock(5.2,-6.),field_.bases[1].exit};
}

Match::Soldier *Match::entry(Handle body) {
    const auto *actor = world_.inspect(body);
    if (!actor || !actor->values.alive() || actor->faction < 0 || actor->faction >= int(team_count))
        return nullptr;
    auto &team = teams_[actor->faction];
    const auto found = std::ranges::find(team, body, &Soldier::body);
    return found != team.end() ? &*found : nullptr;
}

const Match::Soldier *Match::player() const {
    return player_team_ >= 0 ? &teams_[player_team_][player_slot_] : nullptr;
}

bool Match::take_control(Handle body) {
    auto *soldier = entry(body);
    if (!soldier || phase_ == Phase::Complete)
        return false;
    cancel_interaction();
    end_channel(*soldier);
    if (!world_.possess(body))
        return false;
    soldier->ship_muster = false;
    player_team_ = world_.inspect(body)->faction;
    player_slot_ = static_cast<std::size_t>(soldier - teams_[player_team_].data());
    begin();
    return true;
}

bool Match::join(int team, std::size_t role) {
    if (team < 0 || team >= int(team_count) || role >= roles.size() || phase_ == Phase::Complete ||
        !world_.spawn_class_allowed(team, roles[role]))
        return false;
    const auto &crew = teams_[team];
    for (const auto &soldier : crew)
        if (soldier.role == role && world_.inspect(soldier.body))
            return take_control(soldier.body);
    // A casualty's slot can be selected while it waits for the next wave.
    const auto waiting = std::ranges::find(crew, role, &Soldier::role);
    if (waiting == crew.end())
        return false;
    watch();
    player_team_ = team;
    player_slot_ = static_cast<std::size_t>(waiting - crew.begin());
    return true;
}

void Match::watch() {
    cancel_interaction();
    world_.end_player_session();
    player_team_ = -1;
    begin();
}

bool Match::within_post(const Actor &actor, std::size_t site) const {
    const auto &space = field_.terrain.space();
    const auto at = field_.posts[site].point;
    return !actor.airborne && !actor.step_target && space.dist(actor.position, at) <= post_reach &&
           world_.visible_at(space.offset(actor.position, 0, 1.28, 0), space.offset(at, 0, 1.28, 0));
}

std::optional<std::size_t> Match::nearby_post() const {
    const auto *actor = world_.inspect(world_.possessed());
    if (!actor || phase_ != Phase::Battle)
        return {};
    for (std::size_t i = 0; i < site_count; ++i)
        if (rules_.can_channel(i, actor->faction, now()) && within_post(*actor, i))
            return i;
    return {};
}

bool Match::request_channel(Handle body, std::size_t site) {
    auto *soldier = entry(body);
    if (!soldier || soldier->channel || phase_ != Phase::Battle)
        return false;
    const auto &actor = *world_.inspect(body);
    if (!rules_.can_channel(site, actor.faction, now()) || !within_post(actor, site) ||
        actor.god || actor.flash > 0 || !hands_free(actor))
        return false;
    if (actor.sneaking && !world_.break_concealment(body))
        return false;
    if (actor.mount.traveling()) world_.use_mount(body);
    const bool resume_ai = actor.controller != Controller::Player && actor.ai;
    if (resume_ai) {
        world_.set_ai(body, false);
        ++stats_.bot_channels;
    }
    soldier->channel = Channel{actor.position, site, now() + rules_.content().channel, rules_.sites()[site].revision, resume_ai};
    return true;
}

bool Match::interact() {
    const auto site = nearby_post();
    return site && request_channel(world_.possessed(), *site);
}

void Match::end_channel(Soldier &soldier, bool interrupted) {
    if (!soldier.channel)
        return;
    if (soldier.channel->resume_ai && world_.inspect(soldier.body))
        world_.set_ai(soldier.body, true);
    if (interrupted) {
        ++stats_.interrupted;
        if (soldier.body == world_.possessed())
            announce("Tuning interrupted.", Cue::Interrupted, player_team_);
    }
    soldier.channel.reset();
}

void Match::cancel_interaction() {
    if (player_team_ >= 0)
        end_channel(teams_[player_team_][player_slot_], true);
}

void Match::player_intent(PlayerIntent intent) {
    if (phase_ != Phase::Battle) {
        intent.primary = intent.ability = intent.secondary = false;
        intent.extra_ability_taps = 0;
    }
    if (intent.cancelled || std::hypot(intent.east, intent.north) > .01 || intent.primary ||
        intent.ability || intent.secondary || intent.extra_ability_taps || std::abs(intent.swim_vertical) > .01)
        cancel_interaction();
    world_.player_intent(intent);
}

bool Match::player_jump() {
    cancel_interaction();
    return world_.jump(world_.possessed());
}

bool Match::player_mount() {
    cancel_interaction();
    return world_.queue_player_mount(world_.possessed());
}

std::optional<std::size_t> Match::channel_site() const {
    const auto *soldier = player();
    return soldier && soldier->channel ? std::optional{soldier->channel->site} : std::nullopt;
}

double Match::channel_fraction() const {
    const auto *soldier = player();
    return soldier && soldier->channel ? 1. - seconds_left(soldier->channel->finish, now()) /
                                                (rules_.content().channel * limits::step) : 0.;
}

double Match::countdown() const {
    return phase_ == Phase::Preparation ? seconds_left(gates_at_, now()) : 0.;
}

Tick Match::battle_remaining() const {
    return phase_ == Phase::Battle && rules_.end_at() > now() ? rules_.end_at() - now() : 0;
}

h3::Vec Match::resurrection_site(int team, h3::Vec death) const {
    auto best = field_.bases.at(team).yard;
    auto distance = std::numeric_limits<double>::infinity();
    const auto &space = field_.terrain.space();
    for (std::size_t i = 0; i < site_count; ++i) {
        if (rules_.sites()[i].held_by() != team)
            continue;
        const double d = space.dist(field_.posts[i].yard, death);
        if (d < distance) {
            distance = d;
            best = field_.posts[i].yard;
        }
    }
    return best;
}

std::optional<h3::Vec> Match::waiting_at() const {
    const auto *soldier = player();
    return soldier && !world_.possessed() && phase_ != Phase::Complete
               ? std::optional{resurrection_site(player_team_, soldier->last)}
               : std::nullopt;
}

double Match::respawn_remaining() const {
    return waiting_at() ? seconds_left(phase_ == Phase::Preparation ? gates_at_ + match_ticks(world_.catalog(), "tideglass:reach", "wave_ticks", wave_period) : wave_at_, now()) : 0.;
}

void Match::mark(std::size_t site) {
    const auto &control = rules_.sites()[site];
    const auto &post = field_.posts[site];
    world_.set_prop_faction(world_.objects()[post.prism].handle, control.owner);
    world_.set_prop_faction(world_.objects()[post.contention].handle, control.challenger);
    enable(post.contention, control.challenger >= 0);
}

void Match::announce_change(std::size_t site, int team, Change change) {
    const auto &actor_team = world_.catalog().factions.at(team).name;
    std::string verb;
    Cue cue = Cue::Contest;
    switch (change) {
    case Change::None: return;
    case Change::Claimed: ++stats_.claims; verb = " began claiming "; break;
    case Change::Assaulted: ++stats_.assaults; verb = " challenged "; break;
    case Change::Defended: ++stats_.defenses; verb = " defended "; cue = Cue::Secured; break;
    case Change::Secured: ++stats_.secured; verb = " secured "; cue = Cue::Secured; break;
    }
    mark(site);
    announce(actor_team + verb + match_label(world_.catalog(), "tideglass:reach", "site_" + std::to_string(site), districts[site].name).data() + ".", cue, team, field_.posts[site].point);
}

void Match::update_channels() {
    const auto &space = field_.terrain.space();
    for (int team = 0; team < int(team_count); ++team) {
        for (auto &soldier : teams_[team]) {
            if (!soldier.channel)
                continue;
            const auto request = *soldier.channel;
            const auto *actor = world_.inspect(soldier.body);
            if (!actor || !actor->values.alive() || actor->flash > 0 || !hands_free(*actor) ||
                !within_post(*actor, request.site) || space.dist(actor->position, request.origin) > .28 ||
                !rules_.can_channel(request.site, team, now()) ||
                rules_.sites()[request.site].revision != request.revision) {
                end_channel(soldier, true);
                continue;
            }
            if (now() < request.finish)
                continue;
            end_channel(soldier);
            announce_change(request.site, team, rules_.finish_channel(request.site, team, now()));
        }
    }
}

void Match::update_orders() {
    if (!world_.ai || now() < orders_at_)
        return;
    orders_at_ = now() + tuning_ticks("orders_ticks", seconds(1));
    const auto &space = field_.terrain.space();
    for (int team = 0; team < int(team_count); ++team) {
        const auto &base = field_.bases[team].start;
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &soldier = teams_[team][slot];
            const auto *actor = world_.inspect(soldier.body);
            if (!actor || !actor->ai || actor->controller == Controller::Player)
                continue;
            if (world_.externally_controlled(soldier.body))
                continue; // Lua owns its own goals and requests through the shared command boundary.
            const std::size_t site = static_cast<std::size_t>(tuning_table("opening_" + std::to_string(team), slot, opening[team][slot]));
            const auto at = field_.posts[site].point;
            // A player can hand a Landing soldier back to AI while still in
            // the hold. Restore the exit sequence for that physical volume;
            // do not send a soldier already on deck or ashore back downstairs.
            if(team==1 && !soldier.ship_muster) {
                const auto ship=field_.fixed(ship_fit::site,camps[1].grade);
                if(space.dist(ship,actor->position)<24.) {
                    const auto axes=space.frame(ship,ship_fit::yaw());
                    const auto delta=space.log(ship,actor->position);
                    const double x=space.dot(delta,axes.east),y=space.dot(delta,axes.up),z=space.dot(delta,axes.north);
                    if(std::abs(x)<9.5 && y < -1. && std::abs(z)<13.5) {
                        soldier.ship_muster=true;
                        soldier.ship_exit_stage=0;
                    }
                }
            }
            if(team==1 && soldier.ship_muster) {
                // The hold has one narrow stair and one side-pier opening.
                // Stage the existing bodies through that real physical route,
                // with front/center ranks first rather than eight simultaneous
                // requests into the same choke point.
                constexpr std::array<unsigned,roster_size> release_rank{2,0,1,3,6,4,5,7};
                if(now()<gates_at_+seconds(4*release_rank[slot])) {
                    world_.set_tactical_order(soldier.body,actor->position,0.,0.,true,TacticalOrder::Combat::Native,at);
                    continue;
                }
                const auto route=landing_exit_route();
                while(soldier.ship_exit_stage<route.size() &&
                      space.dist(actor->position,route[soldier.ship_exit_stage])<1.1)
                    ++soldier.ship_exit_stage;
                if(soldier.ship_exit_stage<route.size()) {
                    world_.set_tactical_order(soldier.body,route[soldier.ship_exit_stage],0.,0.,true,TacticalOrder::Combat::Native,at);
                    continue;
                }
                soldier.ship_muster=false;
            }
            if (rules_.can_channel(site, team, now()) && within_post(*actor, site)) {
                if (actor->mount.riding())
                    world_.use_mount(soldier.body);
                if (request_channel(soldier.body, site))
                    continue;
            }
            const double angle = slot * std::numbers::pi / 4 + team * .39;
            auto goal = field_.terrain.surface(space.offset(at, tuning("goal_spread", 2.8) * std::sin(angle), 0., tuning("goal_spread", 2.8) * std::cos(angle)));
            const auto ahead = base.progress(field_.terrain, actor->position);
            const double across = space.dot(space.frame(base.gate, base.yaw).east, space.log(base.gate, actor->position));
            if (ahead > -29 && ahead < 2.7 && std::abs(across) < 18.) {
                // Keep the authored muster lanes until the open threshold.
                // Sending the whole roster to one distant ramp connector can
                // make rear dock ranks crowd its first graph sample forever.
                goal = ahead < -.8 ? base.point(field_.terrain,lane(slot),-.1) : field_.bases[team].exit;
                world_.set_tactical_order(soldier.body, goal, 0., 0., true, TacticalOrder::Combat::Native, at);
            } else {
                world_.set_tactical_order(soldier.body, goal, tuning("objective_leash", 19.), tuning("objective_contact", 16.), true, TacticalOrder::Combat::Native, at);
            }
        }
    }
}

bool Match::pickup_available(std::size_t site) const {
    return pickups_.at(site).available;
}

std::array<double, site_count> Match::remaining_buffs() const {
    std::array<double, site_count> result{};
    if (const auto *actor = world_.inspect(world_.possessed())) {
        if (const auto *soldier = player())
            result[1] = seconds_left(soldier->renewal_until, now());
        for (const auto &modifier : actor->values.modifiers()) {
            if (modifier.source == swiftness)
                result[0] = seconds_left(modifier.expires, now());
            else if (modifier.source == fury)
                result[2] = seconds_left(modifier.expires, now());
        }
    }
    result[1] = std::max(result[1], pickup_effects_.remaining("renewal", world_.possessed()));
    return result;
}

void Match::update_pickups() {
    pickup_effects_.step();
    const auto &space = field_.terrain.space();
    for (std::size_t i = 0; i < site_count; ++i) {
        auto &pickup = pickups_[i];
        const auto &post = field_.posts[i];
        if (!pickup.available && now() >= pickup.available_at) {
            pickup.available = true;
            enable(post.pickup, true);
        }
        if (!pickup.available)
            continue;
        Soldier *first = nullptr;
        double nearest = supply_reach;
        for (auto &team : teams_) {
            for (auto &soldier : team) {
                const auto *actor = world_.inspect(soldier.body);
                if (!actor || actor->airborne || !actor->values.alive())
                    continue;
                const auto d = space.dist(actor->position, post.supply);
                if (d < nearest &&
                    world_.visible_at(space.offset(actor->position, 0, .75, 0), space.offset(post.supply, 0, .75, 0))) {
                    first = &soldier;
                    nearest = d;
                }
            }
        }
        if (!first)
            continue;
        constexpr std::array pickup_keys{"swiftness", "renewal", "fury"};
        const auto key = match_label(world_.catalog(), "tideglass:reach", "pickup_" + std::to_string(i), pickup_keys[i]);
        const bool composed = pickup_effects_.has(key);
        if (composed && !pickup_effects_.apply(key, first->body)) continue;
        pickup = {now() + static_cast<Tick>(tuning_table("pickup_cooldowns", i, cooldowns[i])), false};
        enable(post.pickup, false);
        ++stats_.pickups[i];
        if (!composed) switch (supply_kinds[i]) {
        case SupplyKind::Swiftness:
            world_.add_modifier(first->body, {swiftness, Value::MoveSpeed, 0, 1.6, now() + seconds(10)});
            break;
        case SupplyKind::Renewal:
            first->renewal_at = now() + seconds(1);
            first->renewal_until = now() + seconds(8);
            break;
        case SupplyKind::Fury:
            world_.add_modifier(first->body, {fury, Value::DamageMultiplier, 0, 1.25, now() + seconds(25)});
            world_.add_modifier(first->body, {fury, Value::DamageTakenMultiplier, 0, 1.1, now() + seconds(25)});
            break;
        }
        if (first->body == world_.possessed())
            announce(std::string(supply_names[i]) + " collected.", Cue::Pickup, player_team_, post.supply);
    }
    for (auto &team : teams_) {
        for (auto &soldier : team) {
            if (soldier.renewal_at == 0)
                continue;
            const auto *actor = world_.inspect(soldier.body);
            if (!actor || actor->flash > 0 || now() > soldier.renewal_until) {
                soldier.renewal_at = soldier.renewal_until = 0;
                continue;
            }
            if (now() < soldier.renewal_at)
                continue;
            world_.restore_value(actor->handle, Value::HealthCurrent, actor->values.effective(Value::MaxHealth) * .10);
            if (actor->values.has_mana())
                world_.restore_value(actor->handle, Value::ManaCurrent, actor->values.effective(Value::MaxMana) * .10);
            soldier.renewal_at += seconds(1);
        }
    }
}

void Match::record_deaths_and_recovery() {
    const auto &terrain = field_.terrain;
    for (auto &team : teams_) {
        for (auto &soldier : team) {
            if (!soldier.body)
                continue;
            if (const auto *actor = world_.inspect(soldier.body); actor && actor->values.alive()) {
                const auto p = actor->position;
                if (!terrain.within_boundary(p)) {
                    // The next native tick retires this life. Its last safe
                    // ground point stays available to the resurrection wave.
                    if (world_.kill(soldier.body))
                        ++stats_.recoveries;
                    continue;
                }
                soldier.last = p;
                continue;
            }
            end_channel(soldier, true);
            soldier.body = {};
            soldier.renewal_at = soldier.renewal_until = 0;
        }
    }
}

void Match::wave() {
    ++stats_.waves;
    wave_at_ += match_ticks(world_.catalog(), "tideglass:reach", "wave_ticks", wave_period);
    for (int team = 0; team < int(team_count); ++team) {
        if (world_.team_spawn_paused(team))
            continue;
        const auto &base = field_.bases[team].start;
        for (std::size_t slot = 0; slot < roster_size; ++slot) {
            auto &soldier = teams_[team][slot];
            if (soldier.body)
                continue;
            const auto role = world_.allowed_spawn_role(team, roles, soldier.role, slot);
            if (!role)
                continue;
            soldier.role = *role;
            const auto yard = resurrection_site(team, soldier.last);
            if (!deploy(soldier, team, yard, base.yaw) && !deploy(soldier, team, field_.bases[team].yard, base.yaw))
                continue;
            ++stats_.respawns;
            if (team == player_team_ && slot == player_slot_)
                world_.possess(soldier.body);
        }
    }
    orders_at_ = now();
}

void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if (phase_ == Phase::Deployment || phase_ == Phase::Complete)
        return;
    const bool ai_enabled=world_.ai;
    if(phase_==Phase::Preparation)world_.ai=false;
    world_.step();
    world_.ai=ai_enabled;
    record_deaths_and_recovery();
    if (phase_ == Phase::Preparation) {
        if (now() >= gates_at_)
            release_gates();
        return;
    }
    update_channels();
    const auto result = rules_.advance(now());
    if (rules_.scripted()) for (std::size_t i = 0; i < site_count; ++i) mark(i);
    if (result.awards[0] || result.awards[1])
        stats_.last_awards = result.awards;
    for (std::size_t i = 0; i < site_count; ++i)
        if (result.changes[i] != Change::None)
            announce_change(i, rules_.sites()[i].owner, result.changes[i]);
    if (rules_.end() != End::None) {
        const int winner = rules_.winner();
        phase_ = Phase::Complete;
        world_.combat = false;
        for (auto &team : teams_)
            for (auto &soldier : team)
                end_channel(soldier);
        announce(winner < 0 ? "The battle ends in a draw." : world_.catalog().factions[winner].name + " wins the Reach.",
                 Cue::Result, winner);
        return;
    }
    if (now() >= wave_at_)
        wave();
    update_pickups();
    update_orders();
}

MatchHudView Match::objective_view() const {
    std::array<h3::Vec, site_count> points;
    std::array<const char *, site_count> labels;
    for (std::size_t i = 0; i < site_count; ++i) { points[i] = field_.posts[i].point; labels[i] = districts[i].name; }
    return project_control_match(world_.catalog(), "tideglass:reach", rules_.host(), points, labels, now());
}
} // namespace curved::tideglass
