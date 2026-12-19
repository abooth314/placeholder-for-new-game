#include "sim/world.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
using Joint = Ragdoll::Joint;
using Bone = RagdollBone;
struct JointSpec {
    LocalPoint bind;
    double radius, inverse_mass;
};
constexpr std::array<JointSpec, Ragdoll::JointCount> joints{{{{0, .98, 0}, .25, .45},
                                                             {{-.43, 1.53, -.02}, .18, .6},
                                                             {{.43, 1.53, -.02}, .18, .6},
                                                             {{-.22, .92, 0}, .16, .65},
                                                             {{.22, .92, 0}, .16, .65},
                                                             {{0, 1.33, .17}, .19, .55},
                                                             {{0, 1.33, -.17}, .19, .55},
                                                             {{0, 2.02, 0}, .32, .85},
                                                             {{-.22, .55, 0}, .15, 1.15},
                                                             {{-.22, .19, .035}, .16, 1.15},
                                                             {{.22, .55, 0}, .15, 1.15},
                                                             {{.22, .19, .035}, .16, 1.15},
                                                             {{-.49, 1.26, 0}, .12, 1.3},
                                                             {{-.49, 1.04, .08}, .11, 1.4},
                                                             {{.49, 1.26, 0}, .12, 1.3},
                                                             {{.49, 1.04, .08}, .11, 1.4}}};
struct Link {
    Joint a, b;
};
// The braced torso keeps its shape. The neck, shoulders, elbows, hips and
// knees retain segment length while their orientations respond to contact.
constexpr std::array<Link, 31> links{{{Joint::Pelvis, Joint::RightShoulder},
                                      {Joint::Pelvis, Joint::LeftShoulder},
                                      {Joint::Pelvis, Joint::RightHip},
                                      {Joint::Pelvis, Joint::LeftHip},
                                      {Joint::Pelvis, Joint::ChestFront},
                                      {Joint::Pelvis, Joint::ChestBack},
                                      {Joint::RightShoulder, Joint::LeftShoulder},
                                      {Joint::RightHip, Joint::LeftHip},
                                      {Joint::RightShoulder, Joint::RightHip},
                                      {Joint::RightShoulder, Joint::LeftHip},
                                      {Joint::LeftShoulder, Joint::LeftHip},
                                      {Joint::LeftShoulder, Joint::RightHip},
                                      {Joint::ChestFront, Joint::ChestBack},
                                      {Joint::ChestFront, Joint::RightShoulder},
                                      {Joint::ChestFront, Joint::LeftShoulder},
                                      {Joint::ChestBack, Joint::RightShoulder},
                                      {Joint::ChestBack, Joint::LeftShoulder},
                                      {Joint::ChestFront, Joint::RightHip},
                                      {Joint::ChestFront, Joint::LeftHip},
                                      {Joint::ChestBack, Joint::RightHip},
                                      {Joint::ChestBack, Joint::LeftHip},
                                      {Joint::RightShoulder, Joint::Head},
                                      {Joint::LeftShoulder, Joint::Head},
                                      {Joint::RightHip, Joint::RightKnee},
                                      {Joint::RightKnee, Joint::RightFoot},
                                      {Joint::LeftHip, Joint::LeftKnee},
                                      {Joint::LeftKnee, Joint::LeftFoot},
                                      {Joint::RightShoulder, Joint::RightElbow},
                                      {Joint::RightElbow, Joint::RightHand},
                                      {Joint::LeftShoulder, Joint::LeftElbow},
                                      {Joint::LeftElbow, Joint::LeftHand}}};

h3::Vec cross(const h3::Space &space, const h3::Frame &axes, h3::Vec a, h3::Vec b) {
    const auto ax = space.dot(a, axes.east), ay = space.dot(a, axes.up), az = space.dot(a, axes.north);
    const auto bx = space.dot(b, axes.east), by = space.dot(b, axes.up), bz = space.dot(b, axes.north);
    return axes.east * (ay * bz - az * by) + axes.up * (az * bx - ax * bz) + axes.north * (ax * by - ay * bx);
}
h3::Frame upright_frame(const h3::Space &space, const h3::Frame &guide, h3::Vec up, h3::Vec east) {
    if (space.norm(up) < .02)
        return guide;
    up = space.unit(up);
    auto across = east - up * space.dot(east, up);
    if (space.norm(across) < .02) {
        const auto axis = std::abs(space.dot(guide.east, up)) < .8 ? guide.east : guide.north;
        across = axis - up * space.dot(axis, up);
    }
    east = space.unit(across);
    return {east, up, space.unit(cross(space, guide, east, up))};
}

void constrain_link(const h3::Space &space, Ragdoll &body, Link link, double length, bool minimum = false) {
    auto &a = body.joints[link.a].position;
    auto &b = body.joints[link.b].position;
    const auto tangent = space.log(a, b);
    const auto current = space.norm(tangent);
    if (current < 1e-5 || (minimum && current >= length) || std::abs(current - length) < .0004)
        return;
    const double weight = joints[link.a].inverse_mass + joints[link.b].inverse_mass;
    const auto delta = tangent * (std::clamp(current - length, -.18, .18) / (current * weight));
    const auto other = space.transport(a, b, delta);
    a = space.exp(a, delta * joints[link.a].inverse_mass);
    b = space.exp(b, other * -joints[link.b].inverse_mass);
}
} // namespace

LocalPoint ragdoll_pivot(RagdollBone bone) {
    switch (bone) {
    case Bone::Head:
        return joints[Joint::Head].bind;
    case Bone::RightThigh:
        return joints[Joint::RightHip].bind;
    case Bone::RightShin:
        return joints[Joint::RightKnee].bind;
    case Bone::LeftThigh:
        return joints[Joint::LeftHip].bind;
    case Bone::LeftShin:
        return joints[Joint::LeftKnee].bind;
    default:
        return joints[Joint::Pelvis].bind;
    }
}
RagdollBone ragdoll_mesh_bone(double motion, double height) {
    const auto part = mesh_arrow_part(motion);
    if (part == ArrowPart::LegOne)
        return height >= .55 ? Bone::RightThigh : Bone::RightShin;
    if (part == ArrowPart::LegTwo)
        return height >= .55 ? Bone::LeftThigh : Bone::LeftShin;
    return height >= 1.78 ? Bone::Head : Bone::Torso;
}

RagdollPoints ragdoll_points(const h3::Space &space, const Corpse &corpse, double alpha) {
    RagdollPoints points;
    for (unsigned i = 0; i < points.size(); ++i) {
        const auto &joint = corpse.ragdoll->joints[i];
        points[i] = alpha >= 1 || corpse.ragdoll->asleep
                        ? joint.position
                        : space.interpolate(joint.previous, joint.position, alpha);
    }
    return points;
}
RagdollPose ragdoll_pose(const h3::Space &space, const RagdollPoints &points, double yaw, unsigned bones) {
    const auto pelvis = points[Joint::Pelvis];
    const auto right = space.log(pelvis, points[Joint::RightShoulder]);
    const auto left = space.log(pelvis, points[Joint::LeftShoulder]);
    const auto frame = upright_frame(space, space.frame(pelvis, yaw), right + left, left - right);
    const RigFrame rig{space, pelvis, frame};
    RagdollPose result{};
    result[bone_index(Bone::Torso)] = {pelvis, frame, 1.08};
    const auto shoulders = space.interpolate(points[Joint::RightShoulder], points[Joint::LeftShoulder], .5);
    auto upright = [&](Bone bone, Joint joint, h3::Vec toward) {
        if (!(bones & (1U << bone_index(bone))))
            return;
        const auto at = points[joint];
        const auto guide = rig.at(at);
        result[bone_index(bone)] = {at, upright_frame(space, guide, space.log(at, toward) * -1, guide.east),
                                    1.08};
    };
    upright(Bone::Head, Joint::Head, shoulders);
    upright(Bone::RightThigh, Joint::RightHip, points[Joint::RightKnee]);
    upright(Bone::RightShin, Joint::RightKnee, points[Joint::RightFoot]);
    upright(Bone::LeftThigh, Joint::LeftHip, points[Joint::LeftKnee]);
    upright(Bone::LeftShin, Joint::LeftKnee, points[Joint::LeftFoot]);
    auto limb = [&](Bone bone, Joint from, Joint to) {
        if (!(bones & (1U << bone_index(bone))))
            return;
        if (auto pose = segment_pose(rig, points[from], points[to]))
            result[bone_index(bone)] = *pose;
        else
            result[bone_index(bone)] = {points[from], rig.at(points[from]), .018};
    };
    limb(Bone::RightUpperArm, Joint::RightShoulder, Joint::RightElbow);
    limb(Bone::RightForearm, Joint::RightElbow, Joint::RightHand);
    limb(Bone::LeftUpperArm, Joint::LeftShoulder, Joint::LeftElbow);
    limb(Bone::LeftForearm, Joint::LeftElbow, Joint::LeftHand);
    return result;
}
RagdollPose ragdoll_pose(const h3::Space &space, const Corpse &corpse, double alpha) {
    return ragdoll_pose(space, ragdoll_points(space, corpse, alpha), corpse.yaw, ~0U);
}
PartPose corpse_part_pose(const h3::Space &space, const Corpse &corpse, RagdollBone bone, double alpha) {
    if (corpse.ragdoll)
        return ragdoll_pose(space, corpse, alpha)[bone_index(bone)];
    const auto age = std::max(0., corpse.age - (1 - alpha) * limits::step);
    const auto mesh = corpse_mesh_pose(space, corpse.position, corpse.yaw, age, corpse.life, corpse.ref);
    return mesh_part_pose(mesh, space.frame(mesh.position, mesh.yaw), ArrowPart::Body);
}

void World::add_corpse(const Actor &actor, std::optional<h3::Vec> impact) {
    if (corpses_.size() >= limits::corpses)
        corpses_.erase(corpses_.begin());
    auto &corpse = corpses_.emplace_back(
        Corpse{actor.base, actor.position, actor.yaw, 0, 6, actor.faction, actor.handle.ref});
    const auto &unit = catalog_.units.at(actor.base);
    if (unit.animal) {
        corpse.animal_ground = animal_landing(actor.position);
        corpse.life = 9;
    }
    // Match rules still read the native place and age of a death. Articulated
    // joints and embedded arrows are only read by the presenter.
    if (fast_forward_)
        return;
    const auto &attack = catalog_.attacks.at(unit.attack);
    const auto style = weapon_style(unit, attack);
    if (unit.rigged && style != WeaponStyle::Siege) {
        const auto &space = terrain_.space();
        const auto mesh =
            actor_mesh_pose(space, actor, style, actor.position, actor.yaw, actor.walk, 0, time());
        const auto frame = space.frame(actor.position, actor.yaw);
        const auto mesh_frame = space.frame(mesh.position, mesh.yaw);
        auto kick = frame.north * -.8 + frame.east * (actor.handle.ref % 2 ? -.45 : .45);
        if (impact && terrain_.valid_position(*impact) && space.dist(actor.position, *impact) < 12) {
            const auto away = space.log(actor.position, *impact) * -1;
            const auto horizontal = away - frame.up * space.dot(away, frame.up);
            if (space.norm(horizontal) > .04)
                kick = space.unit(horizontal);
        }
        auto &body = corpse.ragdoll.emplace();
        body.geometry_revision = geometry_revision_;
        auto put = [&](unsigned i, h3::Vec point) {
            const double height = joints[i].bind[1];
            const auto velocity = actor.velocity_tangent * .84 + kick * (.20 + height * .85);
            body.joints[i] = {point, point, space.transport(actor.position, point, velocity)};
        };
        for (unsigned i = 0; i < joints.size(); ++i) {
            const auto part = i == Joint::RightKnee || i == Joint::RightFoot ? ArrowPart::LegOne
                              : i == Joint::LeftKnee || i == Joint::LeftFoot ? ArrowPart::LegTwo
                                                                             : ArrowPart::Body;
            put(i, mesh_part_pose(mesh, mesh_frame, part).point(space, joints[i].bind));
        }
        auto place_arm = [&](ArrowPart part, Joint shoulder, Joint elbow, Joint hand) {
            if (const auto pose = actor_part_pose(space, actor, unit, attack, mesh, part, 0)) {
                const auto tip = pose->point(space, {0, 0, 1});
                put(hand, tip);
                const auto middle = space.interpolate(body.joints[shoulder].position, tip, .5);
                put(elbow, space.exp(middle, space.frame(middle).north * -.065));
            }
        };
        place_arm(ArrowPart::RightArm, Joint::RightShoulder, Joint::RightElbow, Joint::RightHand);
        place_arm(ArrowPart::LeftArm, Joint::LeftShoulder, Joint::LeftElbow, Joint::LeftHand);
        for (unsigned i = 0; i < links.size(); ++i)
            body.lengths[i] =
                std::max(.06, space.dist(body.joints[links[i].a].position, body.joints[links[i].b].position));
    }
    attach_arrows_to_corpse(actor, corpse);
}

void World::step_corpses() {
    const auto &space = terrain_.space();
    constexpr double dt = limits::step;
    for (auto &corpse : corpses_) {
        corpse.age += dt;
        if (fast_forward_ || !corpse.ragdoll || corpse.age >= corpse.life)
            continue;
        auto &body = *corpse.ragdoll;
        if (body.asleep && body.geometry_revision == geometry_revision_)
            continue;
        body.asleep = false;
        body.geometry_revision = geometry_revision_;
        const auto candidates = structures_.query(body.joints[Joint::Pelvis].position, 4.5);
        auto clear = [&](h3::Vec point, double radius) {
            if (!terrain_.valid_position(point) || terrain_.solid_at(point, radius))
                return false;
            if (candidates.empty())
                return true;
            const auto feet = space.exp(point, space.up(point) * -radius);
            return std::none_of(candidates.begin(), candidates.end(), [&](const WorldObject *object) {
                return object->enabled && object_overlap(*object, space, feet, radius, radius * 2);
            });
        };
        std::array<bool, Ragdoll::JointCount> blocked{};
        auto sweep = [&](unsigned i, h3::Vec from, h3::Vec to) {
            const double radius = joints[i].radius;
            const auto delta = space.log(from, to);
            const double length = space.norm(delta);
            if (length < .00005)
                return from;
            const int samples = std::max(1, static_cast<int>(std::ceil(length / .13)));
            const bool endpoint_clear = clear(to, radius);
            // A moving live pose can initially overlap a floor or a nearby
            // collider. Allow a free endpoint to resolve that overlap.
            if (endpoint_clear && (samples == 1 || !clear(from, radius)))
                return to;
            double low = 0;
            for (int j = 1; j <= samples; ++j) {
                double high = static_cast<double>(j) / samples;
                if (j == samples ? endpoint_clear : clear(space.exp(from, delta * high), radius)) {
                    low = high;
                    continue;
                }
                blocked[i] = true;
                for (int refine = 0; refine < 5; ++refine) {
                    const double middle = (low + high) * .5;
                    if (clear(space.exp(from, delta * middle), radius))
                        low = middle;
                    else
                        high = middle;
                }
                return low > 0 ? space.exp(from, delta * low) : from;
            }
            return to;
        };
        for (unsigned i = 0; i < body.joints.size(); ++i) {
            auto &joint = body.joints[i];
            joint.previous = joint.position;
            auto velocity = joint.velocity * .986 - space.up(joint.position) * (limits::body_gravity * dt);
            const double speed = space.norm(velocity);
            if (speed > limits::terminal_fall_speed)
                velocity = velocity * (limits::terminal_fall_speed / speed);
            joint.position = sweep(i, joint.position, space.exp(joint.position, velocity * dt));
        }
        for (int iteration = 0; iteration < 4; ++iteration) {
            std::array<h3::Vec, Ragdoll::JointCount> admitted;
            for (unsigned i = 0; i < admitted.size(); ++i)
                admitted[i] = body.joints[i].position;
            for (unsigned i = 0; i < links.size(); ++i)
                constrain_link(space, body, links[i], body.lengths[i]);
            constexpr double folded_leg_length = .48;
            constrain_link(space, body, {Joint::RightHip, Joint::RightFoot}, folded_leg_length, true);
            constrain_link(space, body, {Joint::LeftHip, Joint::LeftFoot}, folded_leg_length, true);
            for (unsigned i = 0; i < admitted.size(); ++i)
                body.joints[i].position = sweep(i, admitted[i], body.joints[i].position);
        }
        double fastest = 0;
        for (unsigned i = 0; i < body.joints.size(); ++i) {
            auto &joint = body.joints[i];
            const auto motion = space.log(joint.previous, joint.position);
            joint.velocity = space.transport(joint.previous, joint.position, motion) * (1 / dt);
            if (blocked[i]) {
                const auto up = space.up(joint.position);
                joint.velocity = (joint.velocity - up * std::min(0., space.dot(joint.velocity, up))) * .67;
            }
            fastest = std::max(fastest, space.norm(motion) / dt);
        }
        const auto contacts = std::count(blocked.begin(), blocked.end(), true);
        body.quiet_time = contacts >= 2 && fastest < .3 ? body.quiet_time + dt : 0;
        if (body.quiet_time >= .3) {
            body.asleep = true;
            for (auto &joint : body.joints) {
                joint.previous = joint.position;
                joint.velocity = {};
            }
        }
    }
    std::erase_if(corpses_, [](const Corpse &corpse) { return corpse.age >= corpse.life; });
}
} // namespace curved
