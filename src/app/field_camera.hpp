#pragma once
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace curved {
// Frame the selected encounter once. These views do not lock the camera or
// change selection, possession or the fighters' controllers.
inline bool frame_field_lane(CameraRig &camera, const World &world, Handle trainee) {
    const auto *drill = world.combat_drill();
    if (!drill) return false;
    const auto &space = world.terrain().space();
    for (const auto &lane : drill->lanes()) {
        if (lane.trainee != trainee) continue;
        const auto *pilot = world.inspect(trainee), *target = world.inspect(lane.target);
        if (!pilot) return false;
        if (!target || space.dist(pilot->position, target->position) < 1.) {
            camera.focus(pilot->position, 12.);
            camera.pitch = .42;
            return true;
        }
        const auto middle = space.interpolate(pilot->position, target->position, .5);
        const auto frame = space.frame(middle);
        const auto line = space.log(middle, pilot->position);
        camera.focus(space.offset(middle, 0, .95, 0), std::max(13., space.norm(line) * 2.55));
        camera.yaw = std::atan2(space.dot(line, frame.east), space.dot(line, frame.north)) + .82;
        camera.pitch = .52;
        return true;
    }
    return false;
}

inline void frame_field_match(CameraRig &camera, const World &world) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    std::array<h3::Vec, 2> camp{}, sum{};
    std::array<int, 2> count{};
    for (auto handle : world.actors()) {
        const auto *actor = world.inspect(handle);
        if (!actor || actor->role != ActorRole::Field || actor->faction < 0 || actor->faction > 1) continue;
        const int i = actor->faction;
        if (!count[i]++) camp[i] = actor->position;
        else sum[i] = sum[i] + space.log(camp[i], actor->position);
    }
    if (!count[0] || !count[1]) return;
    for (int i = 0; i < 2; ++i)
        camp[i] = space.exp(camp[i], sum[i] * (1. / count[i]));
    const auto middle = terrain.surface(space.interpolate(camp[0], camp[1], .5));
    const auto frame = space.frame(middle);
    const auto line = space.log(middle, camp[0]);
    const auto span = space.dist(camp[0], camp[1]);
    camera.focus(space.offset(middle, 0, 1., 0), std::clamp(span * .95, 21., 49.));
    camera.yaw = std::atan2(space.dot(line, frame.east), space.dot(line, frame.north)) + std::numbers::pi * .46;
    camera.pitch = .77;
}
} // namespace curved
