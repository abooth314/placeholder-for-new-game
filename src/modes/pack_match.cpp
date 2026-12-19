#include "modes/pack_match.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curved {
namespace {
std::string object_name(const MatchDefinition &definition, const MatchObjectiveDef &objective) {
    return objective.object.empty() && !objective.visual.empty() ? definition.id + "/" + objective.id
                                                                 : objective.object;
}
AutonomousKind scene_kind(MatchObjectiveKind kind) {
    switch (kind) {
    case MatchObjectiveKind::Flag: return AutonomousKind::Flag;
    case MatchObjectiveKind::Cart: return AutonomousKind::Cart;
    case MatchObjectiveKind::Destructible: return AutonomousKind::Gate;
    default: return AutonomousKind::Site;
    }
}
} // namespace
std::optional<std::vector<PropPlacement>> pack_match_props(const Catalog &catalog, const Terrain &terrain,
                                                           std::string_view rules) {
    const auto *definition = match_definition(catalog, rules);
    if (!definition ||
        std::ranges::none_of(definition->objectives, [](const auto &site) { return !site.visual.empty(); }))
        return std::nullopt;
    if (terrain.recipe().generate_scenery)
        throw std::runtime_error("Explicit objective visuals require a map with generate_scenery:false");
    std::vector<PropPlacement> result;
    for (std::size_t i = 0; i < terrain.recipe().buildings.size(); ++i) {
        const auto &building = terrain.recipe().buildings[i];
        result.push_back({building.visual, building.name, terrain.building_sites()[i], building.yaw});
    }
    for (const auto &site : definition->objectives) {
        if (site.visual.empty())
            continue;
        const auto at = terrain.surface(terrain.space().from_fermi(site.point[0], site.point[1], 0));
        PropPlacement placement{site.visual, object_name(*definition, site), at, site.yaw, site.scale,
                                site.owner};
        placement.kinematic = site.kind == MatchObjectiveKind::Cart || site.kind == MatchObjectiveKind::Flag;
        result.push_back(std::move(placement));
    }
    return result;
}
PackMatchSession::PackMatchSession(World &world, const MatchDefinition &definition)
    : world_(world), definition_(definition),
      control_(definition.control, world.stats().ticks + definition.preparation),
      start_at_(world.stats().ticks + definition.preparation), wave_at_(start_at_ + definition.wave) {
    if (world.faction_count() != definition.control.teams)
        throw std::runtime_error("Match team count differs from selected scenario");
    if (definition.objectives.empty() && definition.has("control"))
        throw std::runtime_error("Pack match needs authored objective sites");
    std::size_t control = 0;
    for (const auto &site : definition.objectives) {
        bool walkable = false;
        const auto point = world.terrain().surface(
            world.terrain().space().from_fermi(site.point[0], site.point[1], 0), walkable);
        bool supported = bool(world.walking_surface(point, point, .25));
        if (!supported && (!site.visual.empty() || !site.object.empty())) {
            for (unsigned i = 0; i < 8 && !supported; ++i) {
                const double angle = i * .785398163397;
                const double radius = std::min(2., site.radius * .6);
                const auto around = world.terrain().surface(world.terrain().space().offset(
                    point, radius * std::cos(angle), 0, radius * std::sin(angle)));
                supported = bool(world.walking_surface(around, around, .25));
            }
        }
        if (!walkable || !supported)
            throw std::runtime_error("Objective has no native supported ground: " + site.id);
        Objective objective;
        objective.point = point;
        objective.owner = site.owner;
        if (site.kind == MatchObjectiveKind::Control) {
            objective.control = control++;
            control_.set_owner(objective.control, site.owner);
        }
        for (const auto &at : site.route) {
            bool supported = false;
            const auto sample =
                world.terrain().surface(world.terrain().space().from_fermi(at[0], at[1], 0), supported);
            if (!supported || !world.walking_surface(sample, sample, .25))
                throw std::runtime_error("Cart route has unsupported waypoint: " + site.id);
        }
        objectives_.push_back(objective);
    }
    if (control != definition.control.sites)
        throw std::runtime_error("Objective control count differs from rules");
    for (std::size_t i = 0; i < definition.objectives.size(); ++i) {
        const auto name = object_name(definition, definition.objectives[i]);
        if (name.empty()) {
            if (definition.objectives[i].kind == MatchObjectiveKind::Destructible)
                throw std::runtime_error("Destructible objective needs an authored object binding");
            continue;
        }
        Handle object;
        for (const auto &candidate : world.objects())
            if (candidate.name == name) {
                if (object)
                    throw std::runtime_error("Objective object binding is ambiguous: " + name);
                object = candidate.handle;
            }
        if (!object || !bind_objective(i, object))
            throw std::runtime_error("Objective object capability binding failed: " + name);
    }
    if (definition.program)
        program_ = std::make_unique<MatchProgram>(definition.program);
    world_.reinforce_rate = 0;
    world_.combat = false;
    world_.set_combat_battlefield(definition.id);
    if (!world_.set_match_respawn_wave(definition.wave, start_at_, definition.has("respawn")))
        throw std::runtime_error("Invalid match player respawn wave");
    world_.set_mount_admission([this](Handle body) {
        return std::ranges::none_of(channels_, [body](const auto &channel) { return channel.actor == body; }) &&
               std::ranges::none_of(objectives_, [body](const auto &site) { return site.carrier == body; });
    });
    world_.set_match_death_handler([this](const Actor &victim, int source) {
        if (!started_ || complete() || victim.faction < 0 || victim.faction >= int(definition_.control.teams))
            return;
        if (kills_.size() < 512)
            kills_.push_back({source, victim.faction});
        const auto life = std::ranges::find(lives_, victim.handle, &Life::actor);
        const bool player = victim.handle == world_.possessed();
        if (life != lives_.end())
            life->player = player;
        else
            lives_.push_back({victim.handle, victim.faction, victim.base, player});
    });
    synchronize();
    world_.set_autonomous_object_handlers(
        [this](Handle pilot, Handle, auto &objects) { observe_objectives(pilot, objects); },
        [this](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
            return pilot == body && use_objective(pilot, id);
        },
        [this](Handle pilot) { return match_context(pilot); });
}
PackMatchSession::~PackMatchSession() {
    for (const auto &channel : channels_) world_.release_objective_credit(channel.credit);
    for (const auto &site : objectives_) world_.release_objective_credit(site.carrier_credit);
    world_.set_mount_admission({});
    world_.set_autonomous_object_handlers({});
    world_.set_match_death_handler({});
}
AutonomousMatchContext PackMatchSession::match_context(Handle pilot) const {
    AutonomousMatchContext context;
    const auto *actor = world_.inspect(pilot);
    if (!actor) return context;
    context.score_limit = static_cast<float>(definition_.control.cap);
    for (std::size_t team = 0; team < control_.scores().size(); ++team) {
        const auto score = static_cast<float>(control_.scores()[team].resources);
        if (int(team) == actor->faction) context.team_score = score;
        else context.opposing_score = std::max(score, context.opposing_score);
    }
    const auto now = world_.stats().ticks, end = control_.end_at();
    context.seconds_left = end > now ? static_cast<float>((end - now) * limits::step) : 0.f;
    context.carrying = std::ranges::any_of(objectives_, [pilot](const auto &entry) { return entry.carrier == pilot; });
    return context;
}
void PackMatchSession::observe_objectives(Handle pilot, std::vector<AutonomousObject> &objects) const {
    const auto *actor = world_.inspect(pilot);
    if (!actor) return;
    const auto now = world_.stats().ticks;
    for (std::size_t i = 0; i < objectives_.size(); ++i) {
        const auto &site = objectives_[i];
        const auto &definition = definition_.objectives[i];
        const auto kind = scene_kind(definition.kind);
        AutonomousObject object{.id = autonomous_object_id(kind, i + 1), .kind = kind, .point = site.point,
            .team = site.owner, .knowledge = AutonomousKnowledge::Public, .available = !site.destroyed,
            .use_radius = definition.radius};
        if (kind == AutonomousKind::Flag) {
            const auto &terrain = world_.terrain();
            auto stand = object;
            stand.id = autonomous_object_id(AutonomousKind::Stand, i + 1);
            stand.kind = AutonomousKind::Stand;
            stand.point = terrain.surface(terrain.space().from_fermi(definition.point[0], definition.point[1], 0));
            stand.available = site.flag == FlagPhase::Home;
            objects.push_back(stand);
            if (site.flag == FlagPhase::Resetting) continue;
            object.carried = site.flag == FlagPhase::Carried;
            object.dropped = site.flag == FlagPhase::Dropped;
            object.parent = object.carried ? site.carrier.ref : stand.id;
            if (object.dropped || (object.carried && site.carrier != pilot))
                object.knowledge = AutonomousKnowledge::Local;
            object.interactable = site.carrier == pilot || (!object.carried && now >= site.pickup_at &&
                (object.dropped || site.owner != actor->faction));
        } else if (kind == AutonomousKind::Site) {
            const auto &control = control_.sites()[site.control];
            object.contested = control.attacker >= 0;
            object.seconds = control.due > now ? static_cast<float>((control.due - now) * limits::step) : 0.f;
            object.interactable = control_.can_channel(site.control, actor->faction, now);
        } else if (kind == AutonomousKind::Cart) {
            object.interactable = true;
            object.variant = site.reverse;
        } else {
            object.knowledge = AutonomousKnowledge::Landmark;
            object.breached = site.destroyed;
            if (const auto prop = world_.object(site.object); prop && prop->max_health > 0.)
                object.health = static_cast<float>(prop->health / prop->max_health);
        }
        object.interactable &= started_ && !complete();
        objects.push_back(object);
    }
}
bool PackMatchSession::use_objective(Handle actor, std::uint64_t id) {
    for (std::size_t i = 0; i < objectives_.size(); ++i)
        if (id == autonomous_object_id(scene_kind(definition_.objectives[i].kind), i + 1))
            return interact(actor, i);
    return false;
}
void PackMatchSession::synchronize() {
    state_.tick = world_.stats().ticks;
    state_.scores.clear();
    for (const auto &score : control_.scores())
        state_.scores.push_back(score.resources);
    state_.owners.clear();
    for (auto &objective : objectives_) {
        if (objective.control != ~std::size_t{}) {
            const auto &site = control_.sites()[objective.control];
            objective.owner = site.owner;
            objective.revision = site.revision;
        }
        state_.owners.push_back(objective.owner);
    }
}
void PackMatchSession::event(std::string_view kind, int team, int objective, unsigned amount,
                             std::string_view key) {
    ++event_sequence_;
    if (notifications_.size() < 128)
        notifications_.push_back({std::string(kind), team, objective,
                                  objective >= 0 && std::size_t(objective) < objectives_.size()
                                      ? objectives_[objective].point
                                      : h3::Vec{},
                                  amount});
    if (!program_ || complete())
        return;
    synchronize();
    auto candidate = state_;
    if (!program_->dispatch({kind, team, objective, amount, key}, candidate)) {
        script_error_ = program_->error();
        return;
    }
    // Validate the complete native projection before publishing any action.
    for (std::size_t i = 0; i < candidate.scores.size(); ++i)
        if (candidate.scores[i] < state_.scores[i] || candidate.scores[i] > definition_.control.cap) {
            script_error_ = "Script award exceeds the authored score cap";
            return;
        }
    for (std::size_t i = 0; i < candidate.scores.size(); ++i)
        control_.award(int(i), candidate.scores[i] - state_.scores[i]);
    for (std::size_t i = 0; i < candidate.owners.size(); ++i) {
        if (candidate.owners[i] == state_.owners[i])
            continue;
        auto &site = objectives_[i];
        if (site.control != ~std::size_t{})
            control_.set_owner(site.control, candidate.owners[i]);
        site.owner = candidate.owners[i];
        ++site.revision;
    }
    if (candidate.complete) {
        control_.finish(candidate.winner, MatchEnd::Script);
        result_ = candidate.reason;
    }
    state_ = std::move(candidate);
    script_error_.clear();
}
bool PackMatchSession::near(Handle body, h3::Vec point, const MatchObjectiveDef &definition) const {
    const auto *actor = world_.inspect(body);
    if (!actor || actor->faction < 0 || actor->faction >= int(definition_.control.teams) ||
        actor->mount.phase != MountPhase::Foot || actor->water.swimming() || actor->airborne ||
        (body == world_.possessed() && world_.player_noclip()))
        return false;
    const auto &space = world_.terrain().space();
    return space.dist(space.ground(actor->position), space.ground(point)) <= definition.radius &&
           std::abs(space.height(actor->position) - space.height(point)) <= definition.height &&
           world_.visible_at(space.offset(actor->position, 0, 1.2, 0), space.offset(point, 0, .8, 0));
}
bool PackMatchSession::eligible(Handle body, std::size_t index) const {
    if (!started_ || complete() || index >= objectives_.size())
        return false;
    const auto &objective = objectives_[index];
    const auto *actor = world_.inspect(body);
    return actor && objective.control != ~std::size_t{} &&
           control_.can_channel(objective.control, actor->faction, world_.stats().ticks) &&
           near(body, objective.point, definition_.objectives[index]) &&
           (actor->weapon.phase == WeaponPhase::Idle || actor->weapon.phase == WeaponPhase::Recover);
}
bool PackMatchSession::request_channel(Handle body, std::size_t index) {
    if (!eligible(body, index) || channels_.size() >= 512 ||
        std::ranges::any_of(channels_, [body](const auto &channel) { return channel.actor == body; }))
        return false;
    const auto &actor = *world_.inspect(body);
    if (actor.mount.traveling()) world_.use_mount(body);
    if (body == world_.possessed())
        world_.player_intent({.cancelled = true});
    const bool autonomous = world_.autonomous_policy(body);
    const bool resume_ai = actor.controller != Controller::Player && actor.ai && !autonomous;
    if (resume_ai)
        world_.set_ai(body, false);
    channels_.push_back({body, index, actor.position, world_.stats().ticks + definition_.control.channel,
                         objectives_[index].revision, actor.health_regen_after, resume_ai,
                         autonomous ? world_.retain_objective_credit(world_.objective_credit(body)) : combat_ai::Credit{}});
    return true;
}
bool PackMatchSession::interact(Handle body) {
    return interact(body, std::nullopt);
}
bool PackMatchSession::interact(Handle body, std::optional<std::size_t> selected) {
    if (!started_ || complete() || !world_.inspect(body))
        return false;
    const auto now = world_.stats().ticks;
    const auto team = world_.inspect(body)->faction;
    for (std::size_t i = 0; i < objectives_.size(); ++i) {
        if (selected && *selected != i) continue;
        auto &objective = objectives_[i];
        const auto &definition = definition_.objectives[i];
        if (definition.kind == MatchObjectiveKind::Control && request_channel(body, i))
            return true;
        if (definition.kind == MatchObjectiveKind::Cart && route_switch(i, body, !objective.reverse))
            return true;
        if (definition.kind != MatchObjectiveKind::Flag)
            continue;
        if (objective.carrier == body) {
            objective.carrier = {};
            world_.release_objective_credit(objective.carrier_credit);
            objective.carrier_credit = {};
            objective.last_dropper = body;
            objective.flag = FlagPhase::Dropped;
            objective.ready_at = now + definition.return_ticks;
            objective.pickup_at = now + 30;
            ++objective.revision;
            event("flag_drop", team, int(i));
            return true;
        }
        if (!near(body, objective.point, definition) || objective.flag == FlagPhase::Carried ||
            objective.flag == FlagPhase::Resetting || now < objective.pickup_at)
            continue;
        if (objective.owner == team) {
            if (objective.flag != FlagPhase::Dropped)
                continue;
            objective.flag = FlagPhase::Home;
            objective.point = world_.terrain().surface(
                world_.terrain().space().from_fermi(definition.point[0], definition.point[1], 0));
            ++objective.revision;
            event("flag_return", team, int(i));
            if (world_.autonomous_policy(body)) world_.reward_objective(world_.objective_credit(body), .95f);
            return true;
        }
        if (world_.inspect(body)->sneaking && !world_.break_concealment(body))
            return false;
        if (world_.inspect(body)->mount.traveling()) world_.use_mount(body);
        objective.carrier = body;
        if (world_.autonomous_policy(body))
            objective.carrier_credit = world_.retain_objective_credit(world_.objective_credit(body));
        objective.flag = FlagPhase::Carried;
        objective.ready_at = 0;
        ++objective.revision;
        event("flag_take", team, int(i));
        return true;
    }
    return false;
}
void PackMatchSession::channels() {
    const auto now = world_.stats().ticks;
    std::erase_if(channels_, [&](const auto &channel) {
        const auto *actor = world_.inspect(channel.actor);
        const bool valid = actor && eligible(channel.actor, channel.objective) &&
                           actor->health_regen_after == channel.damage_stamp &&
                           world_.terrain().space().dist(actor->position, channel.origin) <=
                               definition_.number("channel_drift", .42) &&
                           objectives_[channel.objective].revision == channel.revision;
        if (!valid) {
            world_.release_objective_credit(channel.credit);
            if (channel.resume_ai)
                world_.set_ai(channel.actor, true);
            event("channel_interrupted", actor ? actor->faction : -1, int(channel.objective));
            return true;
        }
        if (now < channel.due)
            return false;
        const auto &site = objectives_[channel.objective];
        const auto change = control_.finish_channel(site.control, actor->faction, now);
        if (change != ControlChange::None) world_.reward_objective(channel.credit, .75f);
        world_.release_objective_credit(channel.credit);
        if (channel.resume_ai)
            world_.set_ai(channel.actor, true);
        event(change == ControlChange::Defended ? "defended" : "assaulted", actor->faction,
              int(channel.objective));
        synchronize();
        return true;
    });
}
void PackMatchSession::flags() {
    const auto now = world_.stats().ticks;
    const auto &terrain = world_.terrain();
    for (std::size_t i = 0; i < objectives_.size(); ++i) {
        auto &flag = objectives_[i];
        const auto &definition = definition_.objectives[i];
        if (definition.kind != MatchObjectiveKind::Flag)
            continue;
        if ((flag.flag == FlagPhase::Dropped || flag.flag == FlagPhase::Resetting) && now >= flag.ready_at) {
            flag.flag = FlagPhase::Home;
            flag.carrier = {};
            ++flag.revision;
            flag.point =
                terrain.surface(terrain.space().from_fermi(definition.point[0], definition.point[1], 0));
            event("flag_reset", -1, int(i));
        }
        if (flag.flag != FlagPhase::Carried)
            continue;
        const auto *carrier = world_.inspect(flag.carrier);
        if (!carrier || carrier->mount.phase != MountPhase::Foot || carrier->sneaking) {
            flag.last_dropper = flag.carrier;
            flag.carrier = {};
            flag.flag = FlagPhase::Dropped;
            world_.release_objective_credit(flag.carrier_credit);
            flag.carrier_credit = {};
            flag.ready_at = now + definition.return_ticks;
            flag.pickup_at = now + 30;
            ++flag.revision;
            event("flag_drop", -1, int(i));
            continue;
        }
        flag.point = carrier->position;
        for (std::size_t destination = 0; destination < objectives_.size(); ++destination) {
            if (destination == i)
                continue;
            const auto &site = objectives_[destination];
            if (site.owner != carrier->faction ||
                !near(flag.carrier, site.point, definition_.objectives[destination]))
                continue;
            const auto kind = definition_.objectives[destination].kind;
            if (kind == MatchObjectiveKind::Flag && site.flag != FlagPhase::Home)
                continue;
            if (kind == MatchObjectiveKind::Control &&
                control_.sites()[site.control].held_by() != carrier->faction)
                continue;
            if (kind != MatchObjectiveKind::Flag && kind != MatchObjectiveKind::Control)
                continue;
            control_.award(carrier->faction, definition.award);
            event("flag_delivery", carrier->faction, int(destination), definition.award);
            world_.reward_objective(flag.carrier_credit, 2.4f);
            world_.release_objective_credit(flag.carrier_credit);
            flag.carrier_credit = {};
            flag.carrier = {};
            flag.flag = FlagPhase::Resetting;
            flag.ready_at = now + definition.reset_ticks;
            ++flag.revision;
            break;
        }
    }
}
bool PackMatchSession::bind_objective(std::size_t index, Handle object) {
    if (index >= objectives_.size() || !world_.object(object) || started_)
        return false;
    if (definition_.objectives[index].kind == MatchObjectiveKind::Destructible &&
        !world_.configure_prop_health(object, definition_.objectives[index].health))
        return false;
    const auto bound = world_.object(object);
    const auto kind = definition_.objectives[index].kind;
    if ((kind == MatchObjectiveKind::Cart || kind == MatchObjectiveKind::Flag) &&
        !world_.set_prop_pose(object, bound->position, bound->yaw))
        return false;
    if (!world_.set_prop_faction(object, objectives_[index].owner))
        return false;
    objectives_[index].object = object;
    return true;
}
bool PackMatchSession::route_switch(std::size_t index, Handle actor, bool reverse) {
    if (index >= objectives_.size() || definition_.objectives[index].kind != MatchObjectiveKind::Cart ||
        !started_ || complete() || !near(actor, objectives_[index].point, definition_.objectives[index]))
        return false;
    auto &cart = objectives_[index];
    if (cart.reverse != reverse) {
        const auto last = definition_.objectives[index].route.size() - 1;
        if (cart.leg > last)
            cart.leg = reverse ? last - 1 : 1;
        else
            cart.leg = reverse ? (cart.leg ? cart.leg - 1 : 0) : std::min(cart.leg + 1, last);
        cart.reverse = reverse;
    }
    event("route_switch", world_.inspect(actor)->faction, int(index));
    return true;
}
void PackMatchSession::carts() {
    const auto &terrain = world_.terrain();
    const auto &space = terrain.space();
    for (std::size_t i = 0; i < objectives_.size(); ++i) {
        auto &cart = objectives_[i];
        const auto &definition = definition_.objectives[i];
        if (definition.kind == MatchObjectiveKind::Destructible && cart.object && !cart.destroyed) {
            const auto object = world_.object(cart.object);
            if (!object || object->health <= 0) {
                cart.destroyed = true;
                ++cart.revision;
                event("destroyed", cart.owner, int(i));
            }
        }
        if (definition.kind != MatchObjectiveKind::Cart)
            continue;
        std::vector<unsigned> population(definition_.control.teams);
        for (const auto body : world_.actors())
            if (near(body, cart.point, definition))
                ++population[world_.inspect(body)->faction];
        const auto maximum = *std::max_element(population.begin(), population.end());
        int owner = -1;
        for (std::size_t team = 0; team < population.size(); ++team)
            if (maximum && population[team] == maximum)
                owner = owner == -1 ? int(team) : -2;
        if (owner >= 0 && cart.owner != owner) {
            cart.owner = owner;
            ++cart.revision;
            event("cart_owner", owner, int(i));
        }
        if (cart.leg >= definition.route.size())
            continue;
        const auto at = definition.route[cart.leg];
        const auto goal = terrain.surface(space.from_fermi(at[0], at[1], 0));
        const auto distance = space.dist(cart.point, goal);
        const auto travel = std::min(distance, definition.speed * limits::step);
        const auto desired = distance > 1e-8 ? space.interpolate(cart.point, goal, travel / distance) : goal;
        const auto supported = world_.walking_surface(desired, cart.point, .3);
        if (!supported)
            continue;
        if (cart.object && !world_.set_prop_pose(cart.object, *supported, definition.yaw))
            continue;
        cart.point = *supported;
        if (distance <= travel + .01) {
            if ((!cart.reverse && cart.leg + 1 == definition.route.size()) ||
                (cart.reverse && cart.leg == 0)) {
                if (cart.owner >= 0)
                    control_.award(cart.owner, definition.award);
                event("cart_arrival", cart.owner, int(i), definition.award);
                cart.leg = definition.route.size();
            } else if (cart.reverse)
                --cart.leg;
            else
                ++cart.leg;
        }
    }
}
void PackMatchSession::present_objectives() {
    for (std::size_t i = 0; i < objectives_.size(); ++i) {
        const auto &objective = objectives_[i];
        const auto &definition = definition_.objectives[i];
        if (!objective.object)
            continue;
        world_.set_prop_faction(objective.object, objective.owner);
        if (definition.kind == MatchObjectiveKind::Flag) {
            const bool visible = objective.flag != FlagPhase::Resetting;
            world_.set_prop_enabled(objective.object, visible);
            if (visible)
                world_.set_prop_pose(objective.object, objective.point, definition.yaw);
        }
    }
}
void PackMatchSession::deaths_and_respawns() {
    const auto now = world_.stats().ticks;
    for (const auto &kill : kills_) {
        if (definition_.has("kills") && kill[0] >= 0 && kill[0] < int(definition_.control.teams) &&
            kill[0] != kill[1] && world_.relation(kill[0], kill[1]) < 0) {
            const auto points = unsigned(std::clamp(definition_.number("kill_points", 1), 0., 1000000.));
            control_.award(kill[0], points);
            event("kill", kill[0], -1, points);
        }
    }
    kills_.clear();
    std::erase_if(lives_, [&](const auto &life) {
        if (world_.inspect(life.actor))
            return false;
        if (definition_.has("respawn") && !life.player)
            pending_.push_back(life);
        event("death", life.team);
        return true;
    });
    if (now >= wave_at_) {
        wave_at_ += definition_.wave;
        std::erase_if(pending_, [&](const auto &life) {
            const auto body = world_.spawn_reinforcement(life.base, life.team);
            if (!body)
                return false;
            event("respawn", life.team);
            return true;
        });
    }
    for (const auto body : world_.actors())
        if (std::ranges::none_of(lives_, [body](const auto &life) { return life.actor == body; })) {
            const auto *actor = world_.inspect(body);
            lives_.push_back({body, actor->faction, actor->base, body == world_.possessed()});
        }
}
void PackMatchSession::bot_orders() {
    const auto now = world_.stats().ticks;
    if (!world_.ai || now < orders_at_ || objectives_.empty())
        return;
    orders_at_ = now + definition_.order_period;
    const auto &space = world_.terrain().space();
    for (const auto body : world_.actors()) {
        const auto *actor = world_.inspect(body);
        if (!actor || !actor->ai || world_.autonomous_policy(body) || world_.externally_controlled(body) || actor->controller == Controller::Player || actor->faction < 0 ||
            actor->faction >= int(definition_.control.teams))
            continue;
        std::size_t best = objectives_.size();
        double value = std::numeric_limits<double>::infinity();
        const bool carrying = std::ranges::any_of(
            objectives_, [body](const auto &objective) { return objective.carrier == body; });
        for (std::size_t i = 0; i < objectives_.size(); ++i) {
            const auto &site = objectives_[i];
            if (carrying && site.owner != actor->faction)
                continue;
            const auto score = space.dist(actor->position, site.point) +
                               (site.owner == actor->faction ? definition_.number("defend_cost", 24)
                                                             : definition_.number("attack_cost", 0));
            if (score < value) {
                value = score;
                best = i;
            }
        }
        if (best == objectives_.size())
            continue;
        world_.set_tactical_order(body, objectives_[best].point, 0, 0, true);
        if (definition_.objectives[best].kind == MatchObjectiveKind::Control)
            request_channel(body, best);
        else if (!carrying && definition_.objectives[best].kind == MatchObjectiveKind::Flag)
            interact(body);
    }
}
void PackMatchSession::advance() {
    const auto now = world_.stats().ticks;
    notifications_.clear();
    if (now == last_tick_ || complete())
        return;
    last_tick_ = now;
    if (!started_) {
        if (now < start_at_)
            return;
        started_ = true;
        world_.combat = true;
        event("start");
    }
    if (complete()) {
        world_.combat = false;
        return;
    }
    channels();
    flags();
    carts();
    present_objectives();
    deaths_and_respawns();
    const auto result = control_.advance(now);
    for (std::size_t i = 0; i < objectives_.size(); ++i)
        if (objectives_[i].control != ~std::size_t{} &&
            result.changes[objectives_[i].control] != ControlChange::None)
            event("captured", control_.sites()[objectives_[i].control].owner, int(i));
    for (std::size_t team = 0; team < result.awards.size(); ++team)
        if (result.awards[team])
            event("income", int(team), -1, result.awards[team]);
    std::vector<std::string> due;
    for (const auto &[key, deadline] : state_.timers)
        if (now >= deadline)
            due.push_back(key);
    for (const auto &key : due) {
        state_.timers.erase(key);
        event("timer", -1, -1, 0, key);
        if (complete())
            break;
    }
    if (complete()) {
        world_.combat = false;
        for (const auto &channel : channels_) {
            if (channel.resume_ai)
                world_.set_ai(channel.actor, true);
            world_.release_objective_credit(channel.credit);
        }
        channels_.clear();
        if (result_.empty())
            result_ = control_.end() == MatchEnd::Time ? "time" : "score";
        event("result", control_.winner());
    } else
        bot_orders();
    synchronize();
}
MatchHudView PackMatchSession::view() const {
    MatchHudView view;
    view.title = definition_.name;
    view.score_label = match_label(world_.catalog(), definition_.id, "score", "Resources");
    view.result = result_;
    view.cap = definition_.control.cap;
    view.complete = complete();
    view.winner = control_.winner();
    view.preparing = !started_;
    const auto deadline = !started_ ? start_at_ : control_.end_at();
    view.remaining = deadline > world_.stats().ticks ? deadline - world_.stats().ticks : 0;
    for (const auto &score : control_.scores())
        view.scores.push_back(score.resources);
    for (std::size_t i = 0; i < objectives_.size(); ++i) {
        const auto &site = objectives_[i];
        const auto &definition = definition_.objectives[i];
        MatchHudObjective item{
            definition.id,   definition.label, site.point, site.owner, -1, site.revision, 0,
            definition.kind, site.carrier};
        if (site.control != ~std::size_t{}) {
            const auto &control = control_.sites()[site.control];
            item.attacker = control.attacker;
            if (control.attacker >= 0 && definition_.control.claim)
                item.progress = std::clamp(
                    1. - double(control.due > world_.stats().ticks ? control.due - world_.stats().ticks : 0) /
                             double(definition_.control.claim),
                    0., 1.);
        }
        view.objectives.push_back(item);
    }
    return view;
}
} // namespace curved
