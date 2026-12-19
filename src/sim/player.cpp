#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace curved {
bool World::outside_castle(int faction, h3::Vec point, double radius) const {
    const int site = deployment_site(faction);
    const auto &keep = fortresses_[site];
    if (!keep.handle)
        return true;
    const auto &h = terrain_.space();
    const auto [half_x, half_z] = castle_footprints_[site];
    if (h.dist(keep.position, point) > std::hypot(half_x + radius, half_z + radius) + 4)
        return true;
    const auto frame = h.frame(keep.position, keep.yaw);
    const auto local = h.log(keep.position, point);
    return std::abs(h.dot(frame.east, local)) >= half_x + radius ||
           std::abs(h.dot(frame.north, local)) >= half_z + radius;
}

Handle World::spawn_at_castle(const std::string &base, int faction, bool reinforce, std::uint32_t company, ActorRole role) {
    const auto definition = catalog_.units.find(base);
    if (definition == catalog_.units.end() || !definition->second.spawn || !valid_faction(faction) ||
        (role == ActorRole::Field && (team_spawn_paused(faction) || !spawn_class_allowed(faction, base))))
        return {};
    if (!deaths_.empty())
        finish_deaths();
    if (!has_population_capacity(faction)) {
        ++stats_.actor_overflow;
        return {};
    }
    const auto &h = terrain_.space();
    const int site = deployment_site(faction);
    const auto &keep = fortresses_[site];
    const auto [half_x, half_z] = castle_footprints_[site];
    const auto clearance = definition->second.radius + 2;
    const auto hostile_distance = [&](h3::Vec point) {
        double distance = 26;
        for (auto handle : spatial_.query(point, distance, h))
            if (const auto *actor = inspect(handle); actor && relation(actor->faction, faction) == -1)
                distance = std::min(distance, h.dist(actor->position, point));
        return distance;
    };
    if (reinforce && !company)
        for (const auto &s : squads_)
            if (s.faction == faction && !s.rally_source && s.rally_until > stats_.ticks && s.members.size() < 4 &&
                hostile_distance(s.rally_point) > 7)
                if (const auto recruit = spawn_actor(base, faction, s.rally_point, true, nullptr, s.id, true, role))
                    return recruit;
    const double x = half_x + clearance, z = half_z + clearance;
    const std::array<std::array<double, 2>, 8> offsets{{
        {0, z}, {-x * .62, z}, {x * .62, z}, {-x, 0}, {x, 0}, {-x, -z * .66}, {x, -z * .66}, {0, -z}}};
    struct Entry { h3::Vec position; double safety; };
    std::vector<Entry> staging;
    for (const auto &[east, north] : offsets) {
        const auto p = terrain_.surface(h.offset(keep.position, east, 0, north, keep.yaw));
        if (terrain_.legal(p))
            staging.push_back({p, hostile_distance(p)});
    }
    std::stable_sort(staging.begin(), staging.end(), [](const auto &a, const auto &b) { return a.safety > b.safety; });
    for (const auto &entry : staging)
        if (const auto recruit = spawn_actor(base, faction, entry.position, reinforce, nullptr, company, true, role))
            return recruit;
    return {};
}

Handle World::spawn_player_body(const std::string &base, int faction, Handle deployment, ActorRole role) {
    if (!valid_faction(faction) || (role == ActorRole::Field && !spawn_class_allowed(faction, base)))
        return {};
    const auto *site = deployment && can_deploy(faction, deployment) ? outpost(deployment) : nullptr;
    const bool besieged = castle_attacked(faction);
    if (!site && besieged)
        site = forward_deployment(faction);
    if (site)
        if (const auto recruit = spawn_actor(base, faction, site->rally, false, site, 0, false, role))
            return recruit;
    if (besieged)
        for (const auto &alternative : outposts_)
            if (&alternative != site && can_deploy(faction, alternative.building->handle))
                if (const auto recruit = spawn_actor(base, faction, alternative.rally, false, &alternative, 0, false, role))
                    return recruit;
    return spawn_at_castle(base, faction, false, 0, role);
}

Handle World::player_deployment() const {
    if (player_spawn_ && can_deploy(player_faction_, player_spawn_))
        return player_spawn_;
    if (castle_attacked(player_faction_))
        if (const auto *site = forward_deployment(player_faction_))
            return site->building->handle;
    return fortresses_[player_faction_].handle;
}

Handle World::start_player(const std::string &base, int faction, Handle deployment) {
    if (arena_match_) {
        for (const auto body : entities_.live())
            if (const auto *actor = inspect(body); actor && actor->role == ActorRole::Field &&
                actor->faction == faction && actor->base == base && arena_match_->can_possess(body) && possess(body))
                return body;
        return {};
    }
    const auto definition = catalog_.units.find(base);
    if (definition == catalog_.units.end() || !definition->second.spawn ||
        !definition->second.has(Capability::Move) || !valid_faction(faction) || !can_deploy(faction, deployment))
        return {};
    const auto *requested = outpost(deployment);
    const auto *site = requested;
    if (!site && castle_attacked(faction))
        site = forward_deployment(faction);
    auto handle = requested ? spawn_actor(base, faction, requested->rally, false, requested)
                            : spawn_player_body(base, faction, {});
    if (!handle) {
        const auto &keep = fortresses_[faction];
        const auto &h = terrain_.space();
        const double body_radius = definition->second.radius;
        const auto origin = site ? site->rally : terrain_.surface(h.offset(keep.position, 0, 0,
            castle_footprints_[faction][1] + body_radius + 2, keep.yaw));
        double best = 1e9;
        for (auto candidate : entities_.live())
            if (const auto *a = inspect(candidate); a->base == base && a->faction == faction) {
                if (std::any_of(outposts_.begin(), outposts_.end(), [&](const Outpost &post) {
                        return post.garrison == a->squad && post.defenders <= 1;
                    }))
                    continue;
                const double distance = h.dist(a->position, origin);
                if (distance < best) {
                    best = distance;
                    handle = candidate;
                }
            }
        if (handle) {
            bool placed = false;
            for (int i = 0; i < 100; ++i) {
                const double angle = i * 2.399963229728653, d = std::sqrt(i) * .8;
                const auto p = terrain_.surface(h.offset(origin, std::cos(angle) * d, 0, std::sin(angle) * d));
                if (outside_castle(faction, p, body_radius) &&
                    (!site || h.dist(site->building->position, p) <= site->radius) && teleport(handle, p)) {
                    placed = true;
                    break;
                }
            }
            if (!placed)
                handle = {};
        }
    }
    if (!handle)
        return {};
    end_player_session();
    if (!possess(handle))
        return {};
    player_session_ = true;
    player_base_ = base;
    player_faction_ = faction;
    player_spawn_ = requested ? deployment : Handle{};
    return handle;
}
void World::end_player_session() {
    player_session_ = false;
    player_base_.clear();
    player_spawn_ = {};
    respawn_at_ = 0;
    release();
}
bool World::set_actor_value(Handle handle, Value value, double number) {
    auto *values = editable_values(handle);
    if (!values || !std::isfinite(number))
        return false;
    if (value == Value::HealthCurrent) {
        if (number < 0 || number > ActorValues::max_pool)
            return false;
        if (number < values->health())
            return damage_value(handle, value, values->health() - number);
        values->heal(number - values->health());
        return true;
    }
    if (ActorValues::current_pool(value))
        return values->set_pool(value, number);
    if (value == Value::Morale) {
        const auto [minimum, maximum] = ActorValues::range(value);
        if (number < minimum || number > maximum)
            return false;
        values->morale = number;
        return true;
    }
    return values->set_base(value, number);
}
std::optional<ArmorType> World::armor(Handle handle) const {
    if (const auto *a = inspect(handle))
        return a->armor;
    if (const auto *fortress = find_fortress(handle))
        return fortress->armor;
    return {};
}
bool World::set_armor(Handle handle, ArmorType armor) {
    if (static_cast<std::size_t>(armor) >= armor_types.size())
        return false;
    if (auto *a = entities_.get(handle)) {
        a->armor = armor;
        return true;
    }
    if (auto *fortress = find_fortress(handle); fortress && !fortress->ruined) {
        fortress->armor = armor;
        return true;
    }
    return false;
}
bool World::restore_value(Handle handle, Value value, double amount) {
    auto *values = editable_values(handle);
    if (!values || !std::isfinite(amount) || amount < 0 || amount > ActorValues::max_pool_change ||
        !values->has_pool(value))
        return false;
    values->restore(value, amount);
    return true;
}
bool World::damage_value(Handle handle, Value value, double amount) {
    if (value == Value::HealthCurrent)
        return find_fortress(handle) ? damage_fortress(handle, amount, -1) : damage_actor(handle, amount);
    auto *values = editable_values(handle);
    if (!values || !values->has_pool(value) ||
        !std::isfinite(amount) || amount < 0 ||
        amount > ActorValues::max_pool_change)
        return false;
    values->drain(value, amount);
    return true;
}
bool World::kill(Handle handle) {
    if (auto *a = entities_.get(handle)) {
        // Explicit kill is an administrative lifecycle command, even in god mode.
        a->god = a->immortal = false;
        if (auto *learner = combat_ai_controller(a->faction)) {
            const auto control = combat_control_body(handle);
            learner->truncate(learner->autonomous() && control ? control.pilot.ref : handle.ref);
        }
        return damage_actor(handle, a->values.health());
    }
    if (auto *fortress = find_fortress(handle); fortress && !fortress->ruined) {
        fortress->god = fortress->immortal = false;
        return damage_fortress(handle, fortress->health(), -1);
    }
    return false;
}
World::PunishResult World::punish(Handle handle, float penalty) {
    if (!std::isfinite(penalty) || penalty <= 0 || penalty > combat_ai::max_combat_reward)
        return PunishResult::Invalid;
    const auto *actor = inspect(handle);
    const bool rewarded = actor && combat_mode(actor->faction) == combat_ai::Mode::Learn &&
        combat_policy_owns(*actor) && combat_ai_controller(actor->faction)->interrupt(handle.ref, true, penalty);
    // Closing the learning transition before administrative death also keeps the
    // normal damage and death penalties from being added a second time.
    if (!kill(handle))
        return PunishResult::Invalid;
    return rewarded ? PunishResult::Penalized : PunishResult::Killed;
}
bool World::withdraw_actor(Handle handle) {
    auto *actor = entities_.get(handle);
    if (!actor || handle == possessed_ || (arena_match_ && arena_match_->ready()))
        return false;
    if (auto *learner = combat_ai_controller(actor->faction))
        learner->interrupt(handle.ref);
    clear_activity(*actor);
    cancel_route(*actor);
    if (valid_faction(actor->faction))
        --faction_stats_[actor->faction].alive;
    if (actor->role == ActorRole::Animal)
        schedule_animal_respawn(*actor);
    if (auto *company = squad(actor->squad)) {
        std::erase(company->members, handle);
        company->plan_due = true;
    }
    entities_.destroy(handle);
    std::erase_if(squads_, [](const auto &company) { return company.members.empty(); });
    plans_invalid_ = true;
    return true;
}
unsigned World::kill_all(Handle anchor) {
    if (!anchor)
        anchor = possessed_;
    const auto reference = object(anchor);
    unsigned killed = 0;
    for (auto handle : entities_.live())
        if (handle != anchor) {
            const auto *a = inspect(handle);
            if ((!reference || reference->faction < 0 || relation(reference->faction, a->faction) == -1) &&
                kill(handle))
                ++killed;
        }
    return killed;
}
bool World::set_ai(Handle handle, bool enabled) {
    auto *a = entities_.get(handle);
    if (!a)
        return false;
    a->ai = enabled;
    if (!enabled)
        a->combat_rune_hold_until = 0;
    if (!enabled)
        if (auto *learner = combat_ai_controller(a->faction))
            learner->interrupt(handle.ref);
    clear_activity(*a);
    a->duty = {};
    cancel_route(*a);
    a->moving = false;
    a->route.clear();
    a->target = {};
    a->think_at = 0;
    return true;
}
bool World::ai_enabled(Handle h) const {
    const auto *a = inspect(h);
    return a && a->ai;
}
bool World::set_god(Handle h, bool enabled) {
    if (auto *a = entities_.get(h)) {
        a->god = enabled;
        a->support_known = false;
        return true;
    }
    if (auto *fortress = find_fortress(h); fortress && !fortress->ruined) {
        fortress->god = enabled;
        return true;
    }
    return false;
}
bool World::god(Handle h) const {
    if (const auto *a = inspect(h))
        return a->god;
    const auto *fortress = find_fortress(h);
    return fortress && fortress->god;
}
bool World::set_immortal(Handle h, bool enabled) {
    if (auto *a = entities_.get(h)) {
        a->immortal = enabled;
        return true;
    }
    if (auto *fortress = find_fortress(h); fortress && !fortress->ruined) {
        fortress->immortal = enabled;
        return true;
    }
    return false;
}
bool World::immortal(Handle h) const {
    if (const auto *a = inspect(h))
        return a->immortal;
    const auto *fortress = find_fortress(h);
    return fortress && fortress->immortal;
}
bool World::set_player_noclip(bool enabled) {
    auto *actor = entities_.get(possessed_);
    if (!actor)
        return false;
    if (enabled == player_noclip())
        return true;

    if (enabled) {
        player_noclip_start_ = actor->position;
    } else {
        const auto start = *player_noclip_start_;
        player_noclip_start_.reset();
        const auto radius = catalog_.units.at(actor->base).radius;
        const auto position = actor->position;
        if (terrain_.solid_at(position, -1e-5) || !static_clear(position, radius) ||
            (supported(position, radius) && !position_clear(position, radius, possessed_))) {
            // Exit solid material on the same ground ray if there's room.
            // A wall or blocked surface can require returning to the entry point.
            if (!teleport(possessed_, terrain_.surface(position)) && !teleport(possessed_, start))
                commit_relocation(*actor, start, false);
        }
    }
    clear_player_input();
    actor->moving = actor->manual_intent = actor->sprinting = actor->airborne = false;
    actor->stepping_off = actor->contact_support = false;
    actor->support_known = false;
    actor->vertical_speed = 0;
    actor->air_velocity = actor->velocity_tangent = {};
    actor->values.velocity = 0;
    actor->step_target.reset();
    actor->step_backtrack = false;
    actor->stair_stall = 0;
    return true;
}
void World::move_noclip(Actor &actor) {
    actor.sprinting = false;
    if (std::hypot(input_.east, input_.north) < .01)
        return;
    const auto &space = terrain_.space();
    const auto previous = actor.position;
    const auto axes = space.frame(previous, input_.facing_yaw);
    const double sin_yaw = std::sin(input_.facing_yaw), cos_yaw = std::cos(input_.facing_yaw);
    const double forward = input_.east * sin_yaw + input_.north * cos_yaw;
    const double strafe = input_.east * cos_yaw - input_.north * sin_yaw;
    const auto look = axes.north * std::cos(input_.facing_pitch) + axes.up * std::sin(input_.facing_pitch);
    const double budget = actor.values.effective(Value::MoveSpeed) * limits::step;
    const auto next = space.exp(previous, (look * forward + axes.east * strafe) * budget);
    if (!terrain_.valid_position(next) || (!space.spherical() && next.t > std::cosh(6.0)))
        return;
    const double distance = space.dist(previous, next);
    actor.yaw = space.transport_yaw(previous, next, actor.yaw);
    actor.position = next;
    actor.values.velocity = distance / limits::step;
    actor.velocity_tangent = space.transport(previous, next, space.log(previous, next)) * (1 / limits::step);
    actor.walk += distance * 2.2;
}
void World::carry_player_intent(Actor &actor, h3::Vec previous) {
    const auto &space = terrain_.space();
    if (space.dist(previous, actor.position) < 1e-10)
        return;
    // A held intent may be used for several simulation steps between renders.
    // Re-express both steering and aim in the new horizontal frame each step.
    const double turn = space.transport_yaw(previous, actor.position, 0);
    const double sine = std::sin(turn), cosine = std::cos(turn);
    const double east = input_.east * cosine + input_.north * sine;
    input_.north = input_.north * cosine - input_.east * sine;
    input_.east = east;
    if (input_.facing) {
        input_.facing_yaw = std::remainder(input_.facing_yaw + turn, 2 * std::numbers::pi);
        actor.facing_yaw = input_.facing_yaw;
    }
}
bool World::teleport(Handle h, h3::Vec p) {
    auto *a = entities_.get(h);
    if (!a || a->vehicle || a->attached_to || !terrain_.valid_position(p))
        return false;
    if (!supported(p, catalog_.units.at(a->base).radius))
        p = terrain_.surface(p);
    if (!position_clear(p, catalog_.units.at(a->base).radius, h))
        return false;
    commit_relocation(*a, p, true);
    return true;
}
bool World::relocate_actor(Handle h, h3::Vec p) {
    auto *a = entities_.get(h);
    // Reserve numerical headroom for normal physics, camera and weapon steps.
    // No terrain, floor, collision, storey or playable-map check belongs here.
    if (!a || a->vehicle || a->attached_to || !catalog_.units.at(a->base).has(Capability::Move) || !terrain_.valid_position(p) || (!terrain_.space().spherical() && p.t > std::cosh(6.0)))
        return false;
    commit_relocation(*a, p, false);
    return true;
}
void World::commit_relocation(Actor &actor, h3::Vec p, bool placed) {
    auto *a = &actor;
    if (a->mount.casting())
        dismount(*a, false);
    const auto &space = terrain_.space();
    if (!space.spherical() || space.dot(a->position, p) > -1 + 1e-12) {
        const auto facing = space.transport(a->position, p, space.frame(a->position, a->yaw).north);
        const auto frame = space.frame(p);
        a->yaw = std::atan2(space.dot(facing, frame.east), space.dot(facing, frame.north));
    }
    a->position = p;
    a->weapon = {};
    a->combat_rune_hold_until = 0;
    clear_activity(*a);
    a->duty = {};
    a->guard_until = 0;
    a->guard_window_until = 0;
    a->hurt_until = 0;
    if (a->handle == possessed_)
        clear_player_input();
    ++a->position_revision;
    cancel_route(*a);
    a->support_known = false;
    if (placed)
        remember_support(*a, true);
    a->airborne = false;
    a->launched = a->landing_harness = false;
    a->stepping_off = a->contact_support = false;
    a->vertical_speed = 0;
    a->air_velocity = {};
    a->step_target.reset();
    a->stair_stall = 0;
    a->step_backtrack = false;
    a->blocked_at = a->traffic_until = 0;
    a->navigation_component = placed || !valid_faction(a->faction)
        ? terrain_.component(terrain_.nearest(p)) : terrain_.component(deployment_node(a->faction));
    a->move_goal = p;
    a->values.velocity = 0;
    a->velocity_tangent = {};
    a->sprinting = false;
    a->path_request.reset();
    a->path_failed = false;
    a->route.clear();
    a->manual_intent = false;
    a->moving = false;
    a->think_at = 0;
    refresh_water(*a);
    spatial_.rebuild(entities_, terrain_.space());
    plans_invalid_ = true;
}
} // namespace curved
