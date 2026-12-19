#pragma once
#include "sim/world.hpp"
#include "view/camera.hpp"

namespace curved::character_aim {
// An orbit has parallax. Aim its lens at a fixed point on the weapon's
// *unobstructed* look ray, then use this same optical axis for the player's
// local melee command. No actor, target marker, or impact can move the lens.
struct Crossing {
    h3::Vec eye{}, point{};
    double distance=0;
};

inline std::optional<Crossing> crossing(const CameraRig &rig,const World &world) {
    if(rig.free || rig.first_person || rig.death_hold ||
       rig.collision_distance<CameraRig::minimum_orbit_clearance)return {};
    const auto *actor=world.inspect(world.possessed());
    if(!actor || actor->mount.traveling() || actor->attached_to)return {};
    const auto &def=world.catalog().units.at(actor->base);
    const auto &attack=world.catalog().attacks.at(def.attack);
    if(attack.mode!=AttackMode::Melee)return {};
    const auto &h=world.terrain().space();
    const auto eye=h.offset(rig.target,0,CameraRig::eye_height-CameraRig::orbit_height,0);
    const auto frame=h.frame(eye,h.transport_yaw(rig.target,eye,rig.yaw+std::numbers::pi));
    const double pitch=rig.aim_elevation(false);
    const auto forward=frame.north*std::cos(pitch)+frame.up*std::sin(pitch);
    const double distance=sword_length(attack.reach(actor->values))+.68;
    return Crossing{eye,h.exp(eye,forward*distance),distance};
}

inline Camera view(const CameraRig &rig,const World &world,double aspect) {
    const auto &h=world.terrain().space();
    auto camera=rig.view(h,aspect);
    const auto sight=crossing(rig,world);
    if(!sight || h.dist(camera.position,sight->point)<.2)return camera;
    const auto forward=h.unit(h.log(camera.position,sight->point));
    // Preserve handedness on reflected maps and avoid a roll around the
    // character when the tangent frame changes across a curved surface.
    const auto right=camera.right-forward*h.dot(camera.right,forward);
    if(h.norm(right)<1.e-6)return camera;
    camera.right=h.unit(right);
    const auto up=camera.up-forward*h.dot(camera.up,forward)-camera.right*h.dot(camera.up,camera.right);
    if(h.norm(up)<1.e-6)return rig.view(h,aspect);
    camera.up=h.unit(up);
    camera.forward=forward;
    camera.projection_offset={};
    return camera;
}

inline double parallax(const CameraRig &rig,const World &world) {
    const auto sight=crossing(rig,world);
    if(!sight)return 0.;
    const auto &h=world.terrain().space();
    // Aspect and vertical FOV have no influence on a centered optical axis.
    const auto camera=rig.view(h,1.);
    if(h.dist(camera.position,sight->point)<.2)return 0.;
    const auto back=h.unit(h.log(sight->point,camera.position));
    const auto rear=h.unit(h.log(sight->point,sight->eye));
    const auto up=h.transport(sight->eye,sight->point,h.up(sight->eye));
    const auto normal=h.unit(up-rear*h.dot(up,rear));
    return std::atan2(h.dot(normal,back),h.dot(rear,back));
}
} // namespace curved::character_aim
