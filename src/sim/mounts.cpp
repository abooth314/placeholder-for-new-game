#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <cmath>
#include <utility>

namespace curved {
namespace {
constexpr double daze_chance = .20;
constexpr double still_threshold = .01;
constexpr double mount_retry_metres = 4.;
constexpr float unnecessary_mount_end_cost = .025f;
}

bool World::queue_player_mount(Handle handle) {
    const auto *actor = inspect(handle);
    if (!actor || handle != possessed_ || catalog_.units.at(actor->base).mount.empty())
        return false;
    mount_requested_ = true;
    return true;
}

bool World::mount_ready(Actor &actor) {
    // Some authored fords support a navigation node on the bed even
    // where the current immersion puts this body in swimming mode.
    // The water owner cancels any ride there. Do not offer a doomed cast.
    return !catalog_.units.at(actor.base).mount.empty() && !actor.mount.traveling() &&
           !actor.airborne && !actor.water.swimming() && !actor.step_target && !actor.action_disabled(time()) &&
           !actor.combat_state.active(stats_.ticks) && !(actor.handle == possessed_ && player_noclip()) &&
           actor_supported(actor) && !indoors(actor.position) &&
           (!mount_admission_ || mount_admission_(actor.handle));
}

bool World::use_mount(Handle handle) {
    return use_mount(handle, nullptr);
}

bool World::dismount_to_capture(const Actor &actor) const {
    const auto &objective = actor.combat_objective;
    return objective.dismount_radius > 0 &&
           terrain_.space().dist(actor.position, objective.point) <= objective.dismount_radius;
}

bool World::combat_mount_ready(Actor &actor) {
    const auto &space = terrain_.space();
    return (!actor.combat_mount_retry ||
            space.dist(space.ground(actor.position), *actor.combat_mount_retry) >= mount_retry_metres) &&
           !dismount_to_capture(actor) && mount_ready(actor);
}

bool World::use_mount(Handle handle, const combat_ai::Choice *choice) {
    auto *actor = entities_.get(handle);
    if (!actor || catalog_.units.at(actor->base).mount.empty())
        return false;
    if (actor->mount.traveling()) {
        dismount(*actor, !actor->moving && !actor->airborne, choice);
        return true;
    }
    if (actor->moving || !(choice && !choice->autonomous ? combat_mount_ready(*actor) : mount_ready(*actor)))
        return false;
    if (const auto threat = incoming_projectile(*actor, true)) {
        note_combat_contact(*actor, combat_source(threat->faction, threat->source), limits::combat_commitment_ticks);
        return false;
    }
    clear_activity(*actor);
    actor->weapon = {};
    actor->sprinting = false;
    actor->guard_raise = actor->guard_until = actor->guard_window_until = 0;
    lower_aegis(*actor);
    if (actor->aegis)
        actor->aegis->latched = false;
    if (actor->sneaking)
        reveal_sneak(*actor, {});
    const auto &unit = catalog_.units.at(actor->base);
    actor->mount = {.design = &catalog_.mounts.at(unit.mount), .motion = &catalog_.riding_motion,
                    .phase = MountPhase::Cast, .since = stats_.ticks,
                    .travel_yaw = actor->yaw, .previous_travel_yaw = actor->yaw,
                    .start = terrain_.space().ground(actor->position), .neural = choice != nullptr};
    if (choice) {
        actor->combat_mount_retry.reset();
        ++stats_.neural_mounts.starts;
    }
    sound(actor->mount.design->tack_sound, terrain_.space().offset(actor->position, .55, 1, 0, actor->yaw), .68f);
    return true;
}

void World::record_neural_mount_end(Actor &actor, const combat_ai::Choice *choice) {
    auto &stats = stats_.neural_mounts;
    const bool casting = actor.mount.casting();
    if (casting)
        ++stats.cancellations;
    else
        ++stats.dismounts;
    if (choice && choice->autonomous)
        return; // This policy learns native outcomes without the legacy retry heuristic.
    if (!choice || actor.action_disabled(time()) || actor.airborne || actor.step_target ||
        indoors(actor.position) || !actor_supported(actor) || (mount_admission_ && !mount_admission_(actor.handle)))
        return;

    const auto &space = terrain_.space();
    const auto ground = space.ground(actor.position);
    if (!casting && space.dist(ground, actor.mount.start) >= mount_retry_metres)
        return;
    actor.combat_mount_retry = ground;
    if (actor.combat_state.active(stats_.ticks) || dismount_to_capture(actor))
        return;
    const auto &attack = catalog_.attacks.at(catalog_.units.at(actor.base).attack);
    if (const auto *enemy = inspect(resolve(choice->contacts.enemy)); enemy &&
        relation(actor.faction, enemy->faction) == -1 &&
        space.dist(actor.position, enemy->position) <= attack.reach(actor.values) &&
        sees_actor(actor, *enemy))
        return;
    if ((choice->intent == combat_ai::Intent::Heal && aimed_ally(actor, false)) ||
        (choice->intent == combat_ai::Intent::Ward && aimed_ward(actor)))
        return;

    if (casting)
        ++stats.unnecessary_cancellations;
    else
        ++stats.unnecessary_dismounts;
    if (combat_reward(choice->credit, -unnecessary_mount_end_cost)) {
        auto &cost = casting ? stats.cancellation_cost : stats.dismount_cost;
        cost += unnecessary_mount_end_cost;
    }
}

void World::dismount(Actor &actor, bool animate, const combat_ai::Choice *choice) {
    if (actor.mount.traveling()) {
        if (actor.mount.neural)
            record_neural_mount_end(actor, choice);
        actor.combat_travel.mount_credit = {};
    }
    if (actor.mount.riding() && animate) {
        actor.mount.phase = MountPhase::Dismount;
        actor.mount.since = stats_.ticks;
        actor.mount.indoor_until = 0;
        sound(actor.mount.design->tack_sound, terrain_.space().offset(actor.position, 0, 1, 0), .55f);
    } else
        actor.mount = {};
}

bool World::interrupt_mount_for_action(Actor &actor, const combat_ai::Choice *choice) {
    if (actor.mount.phase == MountPhase::Dismount) {
        actor.mount = {};
        return false;
    }
    if (!actor.mount.traveling())
        return false;
    // A new combat action takes over the character's rig immediately.
    const bool was_riding = actor.mount.riding();
    dismount(actor, false, choice);
    if (was_riding && actor.handle == possessed_) {
        mount_primary_latched_ |= input_.primary || input_.ability;
        mount_secondary_latched_ |= input_.secondary;
        input_.primary = input_.ability = input_.secondary = false;
        input_.extra_ability_taps = 0;
        primary_pressed_ = primary_released_ = secondary_pressed_ = secondary_released_ = false;
        attack_buffer_until_ = 0;
        rune_placing_ = false;
    }
    return was_riding;
}

void World::step_mount_intent(Actor &actor, const combat_ai::Choice *movement) {
    const bool player = actor.controller == Controller::Player;
    const bool requested = player && std::exchange(mount_requested_, false);
    if (mount_admission_ && !mount_admission_(actor.handle)) {
        dismount(actor, false);
        return;
    }
    if (actor.mount.phase == MountPhase::Dismount &&
        (actor.moving || actor.airborne || (stats_.ticks - actor.mount.since) * limits::step >=
                                            catalog_.riding_motion.dismount_seconds))
        actor.mount = {};
    const bool action = player && !input_.cancelled && (input_.primary || input_.ability || input_.secondary ||
                        primary_pressed_ || secondary_pressed_ || input_.extra_ability_taps != 0);
    if (action && actor.mount.phase != MountPhase::Foot) {
        interrupt_mount_for_action(actor);
        return;
    }
    if (requested) {
        use_mount(actor.handle);
        return;
    }
    if (!actor.mount.casting())
        return;
    if (actor.moving || actor.airborne || actor.step_target || (player && player_noclip()) ||
        actor.action_disabled(time()) || !actor_supported(actor) || indoors(actor.position)) {
        dismount(actor, true, movement);
        return;
    }
    // Combat admission is checked once at the start. Taking damage does
    // not cancel or extend an accepted stationary cast.
    if (stats_.ticks - actor.mount.since >= limits::mount_cast_ticks) {
        actor.mount.phase = MountPhase::Ride;
        actor.mount.since = stats_.ticks;
        if (actor.mount.neural)
            ++stats_.neural_mounts.completions;
        const auto &design = *actor.mount.design;
        sound(design.voice_sound, terrain_.space().offset(actor.position, 0, design.head[1], design.head[0], actor.yaw),
              .68f);
    }
}

void World::step_mount_travel(Actor &actor, h3::Vec previous) {
    auto &mount = actor.mount;
    if (mount.phase == MountPhase::Foot)
        return;
    const auto &space = terrain_.space();
    mount.previous_travel_yaw = space.transport_yaw(previous, actor.position, mount.travel_yaw);
    double desired = actor.yaw;
    if (mount.riding()) {
        desired = mount.previous_travel_yaw;
        const auto frame = space.frame(actor.position);
        const double east = space.dot(actor.velocity_tangent, frame.east);
        const double north = space.dot(actor.velocity_tangent, frame.north);
        if (std::hypot(east, north) > .1)
            desired = std::atan2(east, north);
    }
    // Presentation follows committed physical travel. Camera/aim and movement
    // admission keep their own heading, including a player's strafe controls.
    const double turn = std::remainder(desired - mount.previous_travel_yaw, 2 * std::numbers::pi);
    mount.travel_yaw = std::remainder(mount.previous_travel_yaw +
        std::clamp(turn, -12 * limits::step, 12 * limits::step), 2 * std::numbers::pi);
    if (!mount.riding())
        return;
    if (!indoors(actor.position))
        mount.indoor_until = 0;
    else if (!mount.indoor_until)
        mount.indoor_until = stats_.ticks + limits::indoor_dismount_ticks;
    else if (stats_.ticks >= mount.indoor_until) {
        dismount(actor, !actor.moving && !actor.airborne);
        return;
    }
    if (actor.airborne || actor.values.velocity <= still_threshold)
        return;
    const auto &design = *mount.design;
    const auto before = mount.gait;
    mount.gait += actor.values.velocity * limits::step / (4.6 * design.stride * design.cycle);
    for (unsigned leg = 0; leg < catalog_.riding_motion.phase.size(); ++leg) {
        const double phase = catalog_.riding_motion.phase[leg];
        if (std::floor(before + phase) == std::floor(mount.gait + phase))
            continue;
        const double x = (leg % 2 ? 1 : -1) * design.leg_width * 1.25;
        const double z = (leg < 2 ? 1 : -1) * design.body[2] * .62;
        sound(design.step_sound, space.offset(actor.position, x, .08, z, mount.travel_yaw), .52f);
    }
    if (std::floor(before * .5) != std::floor(mount.gait * .5))
        sound(design.tack_sound, space.offset(actor.position, 0, design.seat_y, 0, actor.yaw), .32f);
}

void World::try_daze(Actor &target, const Actor &attacker) {
    if (target.controller != Controller::Player || attacker.controller != Controller::SquadAI ||
        catalog_.units.at(target.base).mount.empty() || relation(attacker.faction, target.faction) != -1)
        return;
    const auto &space = terrain_.space();
    const auto toward = space.log(target.position, attacker.position);
    if (space.dot(toward, space.frame(target.position, target.yaw).north) >= 0 || random() >= daze_chance)
        return;
    if (target.mount.riding())
        dismount(target, false);
    apply_ability_effect(target, false, {.id = dazed_effect, .expires = stats_.ticks + limits::dazed_ticks,
                                        .data = {limits::dazed_speed_factor, 0}, .source = attacker.handle.ref});
}
} // namespace curved
