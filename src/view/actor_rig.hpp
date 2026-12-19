#pragma once
#include "sim/actor_pose.hpp"
#include "view/actor_motion.hpp"
#include <span>

namespace curved {
// Stable transform order for animation, corpse poses, and a future physics
// pose provider. The draw path accepts this palette from any provider.
enum class Bone : unsigned {
    Pelvis, Torso, Head, RightThigh, RightShin, RightBoot, LeftThigh, LeftShin, LeftBoot,
    RightUpperArm, RightForearm, RightHand, LeftUpperArm, LeftForearm, LeftHand, Count
};
struct BoneSpec {
    Bone parent;
    ArtJoint mesh;
    bool segment;
};
inline constexpr std::array<BoneSpec, static_cast<unsigned>(Bone::Count)> actor_bones{{
    {Bone::Count, ArtJoint::Pelvis, false}, {Bone::Pelvis, ArtJoint::Torso, false}, {Bone::Torso, ArtJoint::Head, false},
    {Bone::Pelvis, ArtJoint::Thigh, true}, {Bone::RightThigh, ArtJoint::Shin, true}, {Bone::RightShin, ArtJoint::Boot, false},
    {Bone::Pelvis, ArtJoint::Thigh, true}, {Bone::LeftThigh, ArtJoint::Shin, true}, {Bone::LeftShin, ArtJoint::Boot, false},
    {Bone::Torso, ArtJoint::UpperArm, true}, {Bone::RightUpperArm, ArtJoint::Forearm, true},
    {Bone::RightForearm, ArtJoint::Hand, false}, {Bone::Torso, ArtJoint::UpperArm, true},
    {Bone::LeftUpperArm, ArtJoint::Forearm, true}, {Bone::LeftForearm, ArtJoint::Hand, false},
}};

struct SkeletonPose {
    std::array<PartPose, actor_bones.size()> parts{};
    PartPose &operator[](Bone bone) { return parts[static_cast<unsigned>(bone)]; }
    const PartPose &operator[](Bone bone) const { return parts[static_cast<unsigned>(bone)]; }
};

struct HeldPiece {
    std::string_view visual;
    PartPose pose;
    Bone mount = Bone::Count;
    bool segment = false;
    double width = 1;
    std::optional<std::array<float, 3>> tint;
};
struct ActorRigPose {
    SkeletonPose skeleton;
    std::array<PartPose, 4> wheels{};
    std::array<HeldPiece, 24> equipment{};
    unsigned count = 0;
    std::span<const HeldPiece> held() const { return {equipment.data(), count}; }
};

// Segment meshes use physical X/Y and a normalized length along Z. Sockets
// use that same convention so a loaded shaft keeps the same joint and roll.
struct JointMount {
    Bone bone;
    LocalPoint offset;
    std::array<LocalPoint, 3> basis;
    double scale;
};
JointMount bind_joint_mount(const h3::Space &space, const SkeletonPose &rig, const HeldPiece &piece);
PartPose joint_mount_pose(const h3::Space &space, const SkeletonPose &rig, const JointMount &mount);
struct JointArrow {
    Bone bone;
    LocalPoint tip, tail;
};
std::optional<JointArrow> bind_joint_arrow(ArrowPart part, LocalPoint tip, LocalPoint tail);
struct ProjectilePose;
ProjectilePose joint_arrow_pose(const h3::Space &space, const SkeletonPose &rig, const JointArrow &arrow);

ActorRigPose actor_rig_pose(const RigFrame &root, const Actor &actor, const UnitDef &unit, const AttackDef &attack,
                            const ActorMotion &motion, double time, bool eye = false, const NativeStaff *eye_staff = nullptr,
                            std::optional<h3::Vec> eye_feet = {});
std::optional<ActorRigPose> actor_activity_rig(const RigFrame &root, const Actor &actor, double time);
std::optional<ActorRigPose> actor_mount_rig(const RigFrame &root, const Actor &actor, double time);
h3::Vec limb_hinge(const RigFrame &guide, h3::Vec start, h3::Vec end, h3::Vec pole, double upper, double lower);
h3::Vec activity_camera_target(const h3::Space &space, const Actor &actor, h3::Vec feet, double standing_height,
                               double time, bool first_person);
NativeStaff observed_staff(const h3::Space &space, h3::Vec position, double yaw, const Actor &actor,
                           const ActionPose &action, bool healing);
SkeletonPose fallen_rig(const World &world, const ActorMeshPose &mesh, double *ground_lift = nullptr);
struct Corpse;
SkeletonPose ragdoll_rig(const h3::Space &space, const Corpse &corpse, double alpha);
SkeletonPose blend_skeleton(const h3::Space &space, const SkeletonPose &from, const SkeletonPose &to, double fraction);
} // namespace curved
