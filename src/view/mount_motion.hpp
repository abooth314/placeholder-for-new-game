#pragma once
#include "sim/actor_pose.hpp"
#include "content/mounts.hpp"

namespace curved {
struct MountMotionPose {
    struct Leg { LocalPoint hip, foot, pole; };
    std::array<Leg, 4> legs;
    LocalPoint hip, left, right;
    double reach, lean, body_y, body_pitch, body_roll, head_pitch, tail_yaw;
    double presence = 1;
};
MountMotionPose mount_motion_pose(const h3::Space &space, const Actor &actor, double time);
RigFrame mount_frame(const RigFrame &root, const Actor &actor, double time);
} // namespace curved
