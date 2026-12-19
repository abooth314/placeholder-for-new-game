#pragma once
#include "sim/actor_pose.hpp"
#include <optional>

namespace curved {
enum class RagdollBone : unsigned {
    Torso,
    Head,
    RightThigh,
    RightShin,
    LeftThigh,
    LeftShin,
    RightUpperArm,
    RightForearm,
    LeftUpperArm,
    LeftForearm,
    Count
};
constexpr unsigned bone_index(RagdollBone bone) {
    return static_cast<unsigned>(bone);
}
using RagdollPose = std::array<PartPose, bone_index(RagdollBone::Count)>;

struct Ragdoll {
    enum Joint : unsigned {
        Pelvis,
        RightShoulder,
        LeftShoulder,
        RightHip,
        LeftHip,
        ChestFront,
        ChestBack,
        Head,
        RightKnee,
        RightFoot,
        LeftKnee,
        LeftFoot,
        RightElbow,
        RightHand,
        LeftElbow,
        LeftHand,
        JointCount
    };
    struct Particle {
        h3::Vec position, previous, velocity;
    };
    std::array<Particle, JointCount> joints{};
    std::array<double, 31> lengths{};
    double quiet_time = 0;
    bool asleep = false;
    std::uint64_t geometry_revision = 0;
};

struct Corpse {
    std::string base;
    h3::Vec position;
    double yaw, age = 0, life = 6;
    int faction;
    RefId ref;
    std::optional<Ragdoll> ragdoll{};
    std::optional<h3::Vec> animal_ground{};
};

LocalPoint ragdoll_pivot(RagdollBone bone);
RagdollBone ragdoll_mesh_bone(double motion, double height);
using RagdollPoints = std::array<h3::Vec, Ragdoll::JointCount>;
RagdollPoints ragdoll_points(const h3::Space &space, const Corpse &corpse, double alpha);
RagdollPose ragdoll_pose(const h3::Space &space, const RagdollPoints &points, double yaw, unsigned bones);
RagdollPose ragdoll_pose(const h3::Space &space, const Corpse &corpse, double alpha = 1);
PartPose corpse_part_pose(const h3::Space &space, const Corpse &corpse, RagdollBone bone, double alpha = 1);
} // namespace curved
