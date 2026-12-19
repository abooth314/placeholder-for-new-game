#include "sim/actor_pose.hpp"
#include <cmath>
#include <numbers>

namespace curved {
h3::Vec RigFrame::at(double x, double y, double z) const {
    return space.exp(origin, axes.east * x + axes.up * y + axes.north * z);
}
h3::Frame RigFrame::at(h3::Vec p) const {
    return space.transport_frame(origin, p, axes);
}

ActorMeshPose actor_mesh_pose(const h3::Space &h, const Actor &actor, WeaponStyle style,
                             h3::Vec position, double yaw, double walk, double lag, double time) {
    auto body = position;
    if (actor.hurt_until > time) {
        const auto up = h.up(position), from = h.log(position, actor.hurt_from);
        const auto toward = from - up * h.dot(from, up);
        if (h.norm(toward) > .01) {
            const double flinch = charge_fraction(actor.hurt_until - time, hurt_recoil_time);
            body = h.exp(position, h.unit(toward) * (-.14 * flinch * flinch));
        }
    }
    if (style == WeaponStyle::Siege && actor.weapon.phase == WeaponPhase::Recover) {
        const double recoil = 1 - charge_fraction(actor.weapon.elapsed - lag, siege_recovery_time);
        body = h.offset(body, 0, .035 * recoil, -.25 * recoil * recoil * recoil, yaw);
    }
    const double role = style == WeaponStyle::Siege ? 3 : style == WeaponStyle::Staff ? 2 :
                        style == WeaponStyle::Blade ? 0 : 1;
    const double moving = std::clamp(actor.values.velocity /
                                         std::max(.1, actor.values.effective(Value::MoveSpeed)), 0., 1.);
    // The animated body also owns hit geometry. Only the spawn serial is
    // part of a match. The high bits guard against stale cross-world handles.
    const auto serial = static_cast<std::uint32_t>(actor.handle.ref);
    return {body, yaw, walk, moving, role, actor.attack_flash, (serial % 113) * .43, time,
            0, 1.08, true, actor.airborne};
}

ActorMeshPose corpse_mesh_pose(const h3::Space &h, h3::Vec position, double yaw, double age, double life, RefId ref) {
    const double fall = charge_fraction(age, .65), eased = fall * fall * (3 - 2 * fall);
    const double fade = std::clamp((life - age) / 1.2, 0., 1.);
    return {h.offset(position, 0, -(1 - fade) * .8, 0), yaw, 0, 0, 0, 0, 0, 0,
            (ref % 2 ? 1. : -1.) * eased * 1.48, 1.08 * (.8 + .2 * fade), false, false};
}

BowPose bow_pose(const RigFrame &rig, double raw, double snap, bool first) {
    const auto grip = first ? rig.at(.36 - .26 * raw, -.39 + .23 * raw, 1.36 + .65 * raw)
                            : rig.at(.44 - .11 * raw, 1.14 + .37 * raw, .38 + .52 * raw + .14 * snap);
    const auto bow = rig.at(grip);
    const double draw = raw * raw * (3 - 2 * raw), scale = first ? .92 : 1.;
    const double roll = .17 + .43 * (1 - raw);
    const h3::Frame limbs{bow.east * std::cos(roll) - bow.up * std::sin(roll),
                          bow.up * std::cos(roll) + bow.east * std::sin(roll), bow.north};
    return {grip, rig.space.exp(grip, limbs.up * (.66 * scale) - limbs.north * (.02 * scale)),
            rig.space.exp(grip, limbs.up * (-.66 * scale) - limbs.north * (.02 * scale)),
            rig.space.exp(grip, limbs.north * (-.085 - .56 * draw) + limbs.up * .045), limbs, scale};
}

double focus_lift(const Actor &a, const AttackDef &attack, double elapsed) {
    return a.weapon.phase == WeaponPhase::Charge ? .45 + .40 * magic_power(a, attack, elapsed) :
           std::sin(charge_fraction(a.attack_flash, .30) * std::numbers::pi);
}

NativeShield shield_pose(const h3::Space &h, const Actor &a, h3::Vec feet, double yaw, double time) {
    auto shield = native_shield(h, feet, yaw, a.guard_raise);
    if (a.aegis) {
        shield.upper = .55;
        shield.lower = .62;
    }
    const double recoil = charge_fraction(a.shield_recoil_until - time, guard_impact_time);
    if (recoil == 0)
        return shield;
    const auto place = h.exp(shield.center, shield.frame.north * (-recoil * .14));
    return {place, {h.transport(shield.center, place, shield.frame.east),
                    h.transport(shield.center, place, shield.frame.up),
                    h.transport(shield.center, place, shield.frame.north)}, shield.upper, shield.lower};
}

WorldArms world_arms(const Actor &a, const UnitDef &def, const AttackDef &attack, const RigFrame &rig,
                    double yaw, double stride, double elapsed, double time) {
    WorldArms result{{}, rig.at(.49, 1.04, .06 + stride * .24), {}, {}};
    const auto style = weapon_style(def, attack);
    if (style == WeaponStyle::Blade) {
        const bool strike = a.weapon.phase == WeaponPhase::Blade;
        const double reach = attack.reach(a.values);
        const double aim_yaw = strike ? a.weapon.yaw : yaw;
        result.right = native_blade(rig.space, rig.origin, aim_yaw, a.weapon.pitch, elapsed, a.weapon, reach,
                                    false, double(a.sneaking)).grip;
        if (!def.offhand_visual.empty())
            result.left = native_blade(rig.space, rig.origin, aim_yaw, a.weapon.pitch, elapsed, a.weapon, reach,
                                       true, double(a.sneaking)).grip;
    } else if (style == WeaponStyle::Bow) {
        const bool drawing = a.weapon.phase == WeaponPhase::Draw;
        const double snap = charge_fraction(a.attack_flash, .30);
        result.bow = bow_pose(rig, drawing ? charge_fraction(elapsed, bow_draw_time) : 0., snap, false);
        result.left = result.bow->grip;
        result.right = drawing ? result.bow->nock : snap > 0 ? rig.at(-.30, 1.16 + .42 * snap, .45 - .23 * snap)
                                                            : rig.at(-.49, 1.04, .05 - stride * .24);
    } else {
        const double lift = focus_lift(a, attack, elapsed);
        result.right = rig.at(-.55 + .16 * lift, 1.13 + .32 * lift, .19 + .42 * lift);
    }
    if (def.has(Capability::Shield)) {
        result.shield = shield_pose(rig.space, a, rig.origin, yaw, time);
        result.left = rig.space.exp(result.shield->center, result.shield->frame.north * -.10);
    }
    return result;
}

namespace {
void rotate(LocalPoint &p, double angle, double pivot = 0) {
    const double y = p[1] - pivot, z = p[2], c = std::cos(angle), s = std::sin(angle);
    p[1] = pivot + y * c - z * s;
    p[2] = y * s + z * c;
}
} // namespace

LocalPoint PartPose::coordinates(const h3::Space &h, h3::Vec point) const {
    const auto v = h.log(position, point);
    return {h.dot(v, frame.east) / scale, h.dot(v, frame.up) / scale, h.dot(v, frame.north) / scale};
}
LocalPoint PartPose::unpose(LocalPoint p) const {
    rotate(p, -pitch);
    p[2] -= lean * std::max(0., p[1] - lift);
    p[1] -= lift;
    rotate(p, -angle, pivot);
    return p;
}
h3::Vec PartPose::point(const h3::Space &h, LocalPoint p) const {
    rotate(p, angle, pivot);
    p[2] += lean * std::max(0., p[1]);
    p[1] += lift;
    rotate(p, pitch);
    return h.exp(position, (frame.east * p[0] + frame.up * p[1] + frame.north * p[2]) * scale);
}

std::optional<PartPose> segment_pose(const RigFrame &rig, h3::Vec from, h3::Vec to) {
    const auto &h = rig.space;
    const auto ray = h.log(from, to);
    const double length = h.norm(ray);
    if (length < .018)
        return {};
    const auto axes = rig.at(from);
    const auto forward = ray * (1 / length);
    const auto across = axes.east - forward * h.dot(axes.east, forward);
    const bool use_east = h.norm(across) > .12;
    const auto east = h.unit(use_east ? across : axes.north - forward * h.dot(axes.north, forward));
    // Forward crossed with the guide axis sets the roll continuously when a
    // shoulder-to-hand segment passes through vertical.
    const double vertical = h.dot(axes.up, forward);
    const auto up = use_east ? axes.up * h.dot(axes.north, forward) - axes.north * vertical
                             : axes.east * vertical - axes.up * h.dot(axes.east, forward);
    return PartPose{from, {east, h.unit(up), forward}, length};
}

ArrowPart mesh_arrow_part(double motion) {
    if (motion > .5 && motion < 2.5)
        return motion < 1.5 ? ArrowPart::LegOne : ArrowPart::LegTwo;
    return motion > 2.5 && motion < 3.5 ? ArrowPart::MeshArm : ArrowPart::Body;
}

PartPose mesh_part_pose(const ActorMeshPose &mesh, h3::Frame frame, ArrowPart part) {
    // Match the mesh shader's local rotations, bob, lean and final pitch.
    PartPose pose{mesh.position, frame, mesh.scale, mesh.pitch};
    const double airborne = mesh.airborne ? 1. : 0., move = mesh.moving * (1 - airborne);
    const double stride = std::sin(mesh.walk) * move;
    const double attack = std::sin(charge_fraction(mesh.flash, .30) * std::numbers::pi);
    if (part == ArrowPart::LegOne || part == ArrowPart::LegTwo) {
        pose.pivot = .9;
        pose.angle = part == ArrowPart::LegOne ? .52 * stride - .45 * airborne : -.52 * stride + .60 * airborne;
    } else if (part == ArrowPart::MeshArm) {
        pose.pivot = 1.4;
        const double swing = mesh.role < .5 ? 1.15 : mesh.role < 1.5 ? -.36 : mesh.role < 2.5 ? -.72 : 1.;
        pose.angle = attack * swing + stride * .13 - airborne * .22;
    }
    if (mesh.animated) {
        pose.lift = move * .045 * (1 - std::cos(mesh.walk * 2)) +
                    (1 - move) * std::sin(mesh.time * 2.1 + mesh.phase) * .012;
        pose.lean = attack * (mesh.role < .5 ? .10 : -.035);
    }
    return pose;
}

std::optional<PartPose> actor_part_pose(const h3::Space &h, const Actor &a, const UnitDef &def,
                                       const AttackDef &attack, const ActorMeshPose &mesh, ArrowPart part,
                                       double lag) {
    if (part == ArrowPart::Shield) {
        const auto shield = shield_pose(h, a, mesh.position, mesh.yaw, mesh.time);
        return PartPose{shield.center, shield.frame};
    }
    if (part != ArrowPart::RightArm && part != ArrowPart::LeftArm)
        return mesh_part_pose(mesh, h.frame(mesh.position, mesh.yaw), part);
    const RigFrame rig{h, mesh.position, h.frame(mesh.position, a.weapon.phase == WeaponPhase::Blade
                                                                      ? a.weapon.yaw : mesh.yaw)};
    const auto arms = world_arms(a, def, attack, rig, mesh.yaw, std::sin(mesh.walk) * mesh.moving,
                                std::max(0., a.weapon.elapsed - lag), mesh.time);
    return part == ArrowPart::RightArm ? segment_pose(rig, rig.at(-.43, 1.53, -.02), arms.right)
                                      : segment_pose(rig, rig.at(.43, 1.53, -.02), arms.left);
}
} // namespace curved
