#include "view/actor_spectator.hpp"
#include "sim/world.hpp"
#include "view/actor_rig.hpp"
#include "view/motion.hpp"
#include <numbers>

namespace curved {
bool hold_death_camera(CameraRig &camera, const World &world, Handle previous, double alpha) {
    camera.death_hold = false;
    if (!previous || world.inspect(previous))
        return false;
    const auto corpse = std::ranges::find(world.corpses(), previous.ref, &Corpse::ref);
    if (corpse == world.corpses().end() ||
        std::max(0., corpse->age - (1 - std::clamp(alpha, 0., 1.)) * limits::step) >= death_camera_seconds)
        return false;
    camera.death_hold = true;
    camera.set_mounted(false);
    if (camera.first_person)
        camera.toggle_first_person();
    const auto &space = world.terrain().space();
    camera.track(space, space.offset(corpse->position, 0, .65, 0), true);
    camera.distance = 7.2;
    camera.pitch = .38;
    camera.follow = false;
    camera.free = false;
    return true;
}

const Actor *spectatable_actor(const World &world, Handle handle) {
    if (world.possessed() || world.player_respawning())
        return nullptr;
    const auto *actor = world.inspect(handle);
    return actor && actor->values.alive() && actor->role != ActorRole::Animal ? actor : nullptr;
}

namespace {
std::pair<double, double> actor_aim(const Actor &actor) {
    if (actor.facing_requested)
        return {actor.facing_yaw, actor.facing_pitch};
    // Scripted attacks publish their aim on the weapon action.
    if (actor.weapon.phase != WeaponPhase::Idle && actor.weapon.phase != WeaponPhase::Recover)
        return {actor.weapon.yaw, actor.weapon.pitch};
    return {actor.yaw, 0.};
}

Camera eye_view(CameraRig rig, const h3::Space &space, h3::Vec eye, double yaw, double pitch, double aspect,
                Handle actor) {
    rig.free = false;
    rig.first_person = true;
    rig.target = eye;
    rig.yaw = yaw + std::numbers::pi;
    rig.pitch = pitch;
    auto view = rig.view(space, aspect);
    view.spectator = actor;
    return view;
}
} // namespace

std::optional<SpectatorView> spectator_view(const World &world, Handle handle, const CameraRig &watch_camera,
                                            bool first_person, double aspect, const MotionHistory *motion, double alpha) {
    const auto *actor = spectatable_actor(world, handle);
    if (!actor)
        return {};
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto pose = motion ? motion->pose(world, handle, alpha) : std::nullopt;
    const auto feet = pose ? pose->position : actor->position;
    const auto [yaw, pitch] = actor_aim(*actor);
    const double heading = pose ? pose->yaw + std::remainder(yaw - actor->yaw, 2 * std::numbers::pi) : yaw;
    const auto &unit = world.catalog().units.at(actor->base);
    const auto style = weapon_style(unit, world.catalog().attacks.at(unit.attack));
    const double crouch = unit.has(Capability::Sneak) && motion ? motion->art(world, *actor, style, feet, alpha).crouch
                                                                : static_cast<double>(actor->sneaking);
    const double time = world.time() - (motion ? (1 - alpha) * limits::step : 0);
    const double drop = sneak_crouch * crouch;
    const auto eye = activity_camera_target(space, *actor, feet, CameraRig::eye_height - drop, time, true);
    CameraRig rig;
    rig.map_radius = watch_camera.map_radius;
    rig.far_distance = watch_camera.far_distance;
    rig.reflected_chart = watch_camera.reflected_chart;
    const auto first = eye_view(rig, space, eye, space.transport_yaw(feet, eye, heading), pitch, aspect, handle);
    const auto aim = space.exp(eye, first.forward * 15.);
    const bool mounted = actor->mount.phase != MountPhase::Foot;
    if (first_person && !mounted)
        return SpectatorView{first, aim, handle, true};

    const auto pivot = activity_camera_target(space, *actor, feet, CameraRig::orbit_height - drop, time, false);
    rig.focus(pivot, 7.2);
    rig.yaw = space.transport_yaw(feet, pivot, heading) + std::numbers::pi;
    rig.set_mounted(mounted);
    rig.pitch = std::clamp((style == WeaponStyle::Siege ? .68 : .33) - pitch,
                           CameraRig::minimum_orbit_pitch, 1.53);
    const auto anchor = terrain.underground(pivot) || terrain.ground_hole(pivot) ? eye : pivot;
    rig.collision_distance = world.camera_clearance(anchor, rig.view(space, aspect).position);
    if (!mounted && rig.collision_distance < CameraRig::minimum_orbit_clearance)
        return SpectatorView{first, aim, handle, true};
    auto view = rig.view(space, aspect);
    view.spectator = handle;
    return SpectatorView{view, aim, rig.collision_distance < 3. ? handle : Handle{}, false};
}

Camera spectator_listener(const World &world, Handle handle, const Camera &watch_view) {
    const auto *actor = spectatable_actor(world, handle);
    if (!actor)
        return watch_view;
    const auto &space = world.terrain().space();
    const auto [yaw, pitch] = actor_aim(*actor);
    const double height = CameraRig::eye_height - (actor->sneaking ? sneak_crouch : 0.);
    const auto eye = activity_camera_target(space, *actor, actor->position, height, world.time(), true);
    CameraRig rig;
    rig.reflected_chart = watch_view.reflected_chart;
    return eye_view(rig, space, eye, space.transport_yaw(actor->position, eye, yaw), pitch, watch_view.aspect, handle);
}
} // namespace curved
