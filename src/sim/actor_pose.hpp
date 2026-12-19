#pragma once
#include "sim/weapon.hpp"

namespace curved {
using LocalPoint = std::array<double, 3>;

struct RigFrame {
    const h3::Space &space;
    h3::Vec origin;
    h3::Frame axes;
    h3::Vec at(double x, double y, double z) const;
    h3::Frame at(h3::Vec point) const;
};

struct ActorMeshPose {
    h3::Vec position;
    double yaw, walk, moving, role, flash, phase, time;
    double pitch = 0, scale = 1.08;
    bool animated = true, airborne = false;
};
ActorMeshPose actor_mesh_pose(const h3::Space &space, const Actor &actor, WeaponStyle style,
                             h3::Vec position, double yaw, double walk, double lag, double time);
ActorMeshPose corpse_mesh_pose(const h3::Space &space, h3::Vec position, double yaw, double age,
                              double life, RefId ref);

struct BowPose {
    h3::Vec grip, top, bottom, nock;
    h3::Frame limbs;
    double scale;
};
BowPose bow_pose(const RigFrame &rig, double draw, double snap, bool first);
double focus_lift(const Actor &actor, const AttackDef &attack, double elapsed);
NativeShield shield_pose(const h3::Space &space, const Actor &actor, h3::Vec feet, double yaw, double time);
struct WorldArms {
    h3::Vec right, left;
    std::optional<BowPose> bow;
    std::optional<NativeShield> shield;
};
WorldArms world_arms(const Actor &actor, const UnitDef &def, const AttackDef &attack, const RigFrame &rig,
                    double yaw, double stride, double elapsed, double time);

enum class ArrowPart { Body, LegOne, LegTwo, MeshArm, RightArm, LeftArm, Shield, Corpse, Structure };
struct PartPose {
    h3::Vec position;
    h3::Frame frame;
    double scale = 1, pitch = 0, pivot = 0, angle = 0, lift = 0, lean = 0;
    LocalPoint coordinates(const h3::Space &space, h3::Vec point) const;
    LocalPoint unpose(LocalPoint point) const;
    LocalPoint local(const h3::Space &space, h3::Vec point) const { return unpose(coordinates(space, point)); }
    h3::Vec point(const h3::Space &space, LocalPoint local) const;
};
std::optional<PartPose> segment_pose(const RigFrame &rig, h3::Vec from, h3::Vec to);
PartPose mesh_part_pose(const ActorMeshPose &mesh, h3::Frame frame, ArrowPart part);
ArrowPart mesh_arrow_part(double motion);
std::optional<PartPose> actor_part_pose(const h3::Space &space, const Actor &actor, const UnitDef &unit,
                                       const AttackDef &attack, const ActorMeshPose &mesh, ArrowPart part,
                                       double lag);
} // namespace curved
