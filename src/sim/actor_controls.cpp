#include "sim/world.hpp"
#include "actor_controls.hpp"
#include "sim/weapon.hpp"
#include "ai/combat_learner.hpp"
#include <cmath>
#include <numbers>

namespace curved {
void World::set_actor_control_source(std::shared_ptr<ActorControlSource> source) {
    // Replacement cancels uncommitted controls. It never restores a hidden
    // native policy for actors still claimed by the replacement source.
    control_inputs_.clear();
    control_source_ = std::move(source);
}
bool World::externally_controlled(Handle handle) const {
    const auto *a = inspect(handle);
    return a && a->controller != Controller::Player && control_source_ && control_source_->owns(*this, handle);
}
bool World::learned_controls(Handle handle) const {
    const auto *actor = inspect(handle);
    return actor && combat_policy_owns(*actor);
}
const ActorControls *World::actor_controls(Handle handle) const {
    const auto it = control_inputs_.find(handle.ref);
    return it == control_inputs_.end() ? nullptr : &it->second;
}
std::optional<ActorControlReport> World::actor_control_report(Handle handle) const {
    return externally_controlled(handle) ? control_source_->report(handle) : std::nullopt;
}
ActorControlMatch World::controller_match(Handle handle) const {
    ActorControlMatch result;
    result.present = bool(autonomous_observe_) || bool(arena_match_);
    result.active = arena_match_ ? arena_match_->ready() && !arena_match_->complete() : !result.present || combat;
    const auto control = combat_control_body(handle);
    if (autonomous_match_context_) {
        result.context = autonomous_match_context_(control ? control.pilot : handle);
        if (!arena_match_) result.active = result.context.active.value_or(result.active);
    }
    else if (arena_match_) {
        const auto *actor = inspect(handle);
        if (actor) {
            result.context.team_score = static_cast<float>(arena_match_->score(actor->faction));
            for (unsigned team = 0; team < faction_count(); ++team)
                if (int(team) != actor->faction)
                    result.context.opposing_score = std::max(result.context.opposing_score, static_cast<float>(arena_match_->score(team)));
            result.context.seconds_left = static_cast<float>(arena_match_->seconds_left(stats_.ticks));
        }
    }
    return result;
}
std::vector<ControllerObject> World::controller_objects(Handle handle) const {
    const auto control = combat_control_body(handle);
    const auto *actor = inspect(control ? control.body : handle);
    if (!actor) return {};
    std::vector<AutonomousObject> raw;
    if (autonomous_observe_) autonomous_observe_(control ? control.pilot : handle, actor->handle, raw);
    else if (arena_match_) {
        std::uint64_t index = 0;
        for (const auto &site : arena_match_->controls()) {
            AutonomousObject object{.id = autonomous_object_id(AutonomousKind::Site, ++index),
                .kind = AutonomousKind::Site, .point = site.point, .team = site.owner,
                .knowledge = AutonomousKnowledge::Public, .contested = site.contested,
                .progress = static_cast<float>(double(site.progress) / std::max<std::uint64_t>(1, site.duration)),
                .use_radius = site.radius};
            raw.push_back(object);
        }
    }
    std::vector<ControllerObject> result;
    const auto &space = terrain_.space();
    const auto eye = space.offset(actor->position, 0, 1.4, 0);
    for (const auto &object : raw) {
        if (result.size() >= 96) break;
        if (!object.id || static_cast<unsigned>(object.kind) > static_cast<unsigned>(AutonomousKind::Exit) ||
            !std::isfinite(object.health) || !std::isfinite(object.progress) || !std::isfinite(object.seconds) ||
            !std::isfinite(object.move_speed) || !std::isfinite(object.weapon_range) ||
            !space.valid(object.point) || !std::isfinite(object.sight_range) ||
            !std::isfinite(object.use_radius) || object.sight_range < 0 || object.use_radius < 0 || object.use_radius > 60) continue;
        const bool visible = space.dist(actor->position, object.point) <= std::min(60., object.sight_range) &&
            line_of_sight(eye, space.offset(object.point, 0, .5, 0));
        if (!visible && object.knowledge == AutonomousKnowledge::Local) continue;
        result.push_back({object, visible, visible || object.knowledge == AutonomousKnowledge::Public});
    }
    return result;
}
bool World::use_controller_object(Handle handle, std::uint64_t id) {
    if (!autonomous_use_) return false;
    const auto control = combat_control_body(handle);
    const auto body = control ? control.body : handle;
    const auto *actor = inspect(body);
    if (!actor || actor->action_disabled(time())) return false;
    for (const auto &entry : controller_objects(handle)) {
        const auto &object = entry.object;
        if (object.id == id && entry.state_known && object.available && object.interactable &&
            terrain_.space().dist(actor->position, object.point) <= object.use_radius) {
            if (actor->mount.traveling()) use_mount(body);
            return autonomous_use_(control ? control.pilot : handle, body, id, {});
        }
    }
    return false;
}
bool World::controller_ability_available(Handle handle, unsigned slot) const {
    const auto *actor = inspect(handle);
    if (!actor || slot >= extra_ability_slots) return false;
    const auto *ability = class_ability(catalog_.units.at(actor->base), slot);
    // Read only physical/capability/resource/status admission. The separate
    // tactical class_ability_context / plan_class_ability never runs here.
    return ability && class_ability_ready(*actor, slot, *ability);
}
void World::prepare_actor_controls(Actor &actor) {
    const bool explicit_route = actor.manual_intent && actor.moving;
    ActorControls command;
    if (ai && actor.ai) {
        const auto before = control_source_->report(actor.handle);
        try { command = control_source_->sample(*this, actor.handle); }
        catch (...) { command = {}; } // Inert, never the compiled tactical policy.
        if (const auto after = control_source_->report(actor.handle)) {
            stats_.lua_calls += after->plans - std::min(after->plans, before ? before->plans : 0);
            stats_.lua_errors += after->failures - std::min(after->failures, before ? before->failures : 0);
        }
    }
    const auto &space = terrain_.space();
    const auto valid = std::isfinite(command.yaw) && std::isfinite(command.pitch) &&
        std::abs(command.pitch) <= std::numbers::pi / 2 &&
        (!command.destination || space.valid(*command.destination)) &&
        (command.abilities & ~((1U << extra_ability_slots) - 1)) == 0;
    if (!valid) command = {};
    const auto visible_target = [&](Handle target) {
        const auto *other = inspect(target);
        return !target || (other && (target == actor.handle ||
            (relation(actor.faction, other->faction) == 1 ? sees_actor(actor, *other) : tracks_hostile(actor, *other))));
    };
    if (!visible_target(command.focus)) command.focus = {};
    if (!visible_target(command.secondary_target)) { command.secondary_target = {}; command.secondary = false; }
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot)
        if (!visible_target(command.ability_targets[slot])) command.abilities &= ~(1U << slot);
    control_inputs_[actor.handle.ref] = command;
    actor.target = command.focus;
    actor.guard = {};
    actor.combat_look.reset();
    actor.tactical_order.reset();
    actor.manual_intent = explicit_route;
    actor.facing_requested = command.facing;
    actor.facing_yaw = command.yaw;
    actor.facing_pitch = command.pitch;
    clear_activity(actor);
    if (explicit_route) {
        // An admitted console/player order owns its route until completion.
        // The policy still supplies independently validated combat buttons.
    } else if (!command.destination || command.movement == ActorControls::Movement::Stop) {
        actor.moving = false;
        actor.route.clear();
        cancel_route(actor);
    } else if (command.movement == ActorControls::Movement::Route) {
        // This is the shared resumable physical route service, not a policy.
        // It never repairs a request into an alternative tactical destination.
        queue_route(actor, *command.destination);
    } else {
        const auto &unit = catalog_.units.at(actor.base);
        const auto floor = walking_surface(*command.destination, actor.position, unit.radius);
        cancel_route(actor);
        actor.route.clear();
        actor.waypoint = 0;
        // A local dodge replaces the destination. Movement toward that
        // dodge cannot satisfy a later request to resume the old route.
        actor.path_request.reset();
        actor.path_failed = false;
        actor.traffic_until = 0;
        actor.moving = floor.has_value();
        if (floor) actor.move_goal = *floor;
    }
    if (command.dismount) dismount(actor, true);
    if (command.mount) use_mount(actor.handle);
    if (command.jump) jump(actor.handle);
}
void World::apply_actor_controls(Actor &actor) {
    const auto *command = actor_controls(actor.handle);
    if (!command || !ai || !actor.ai || actor.action_disabled(time())) return;
    if (command->interact) {
        if (!combat) {
            const auto match = controller_match(actor.handle);
            if (!match.present || !match.active) return;
        }
        use_controller_object(actor.handle, command->interact);
        return; // Interaction can retire or replace the controlled body.
    }
    if (!combat) return;
    // Requested buttons are independent. Admission, cooldowns, costs, contacts
    // and physical effects use precisely the existing native mechanisms.
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot)
        if ((command->abilities & (1U << slot)) != 0)
            cast_extra_ability(actor, slot, command->ability_targets[slot], false);
    if (command->secondary) secondary(actor, command->secondary_target, !command->secondary_target, false);
    if (command->primary && command->facing)
        attack(actor, {}, false, false, command->release ? combat_ai::Intent::Quick : combat_ai::Intent::Primary, true);
}
} // namespace curved
