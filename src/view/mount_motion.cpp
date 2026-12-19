#include "view/mount_motion.hpp"
#include <cmath>
#include <numbers>
#include <span>

namespace curved {
namespace {
constexpr double tau = 2 * std::numbers::pi;
double ease(double value) {
    value = std::clamp(value, 0., 1.);
    return value * value * (3 - 2 * value);
}
RiderKey sample_keys(std::span<const RiderKey> keys, double time) {
    time = std::clamp(time, 0., 1.);
    std::size_t next = 1;
    while (next + 1 < keys.size() && time > keys[next].time)
        ++next;
    const auto &from = keys[next - 1], &to = keys[next];
    const double width = to.time - from.time;
    const double blend = (time - from.time) / width;
    // Shape-preserving cubic tangents keep a limb moving through intermediate
    // keys without overshooting a planted foot or pausing at every key.
    const auto sample = [&](auto value) {
        const auto slope = [&](std::size_t i) {
            return (value(keys[i + 1]) - value(keys[i])) / (keys[i + 1].time - keys[i].time);
        };
        const auto tangent = [&](std::size_t i) {
            if (i == 0 || i + 1 == keys.size()) return 0.;
            const double left = slope(i - 1), right = slope(i);
            if (left * right <= 0) return 0.;
            const double before = keys[i].time - keys[i - 1].time;
            const double after = keys[i + 1].time - keys[i].time;
            const double a = 2 * after + before, b = after + 2 * before;
            return (a + b) / (a / left + b / right);
        };
        const double t2 = blend * blend, t3 = t2 * blend;
        return (2 * t3 - 3 * t2 + 1) * value(from) + (t3 - 2 * t2 + blend) * width * tangent(next - 1) +
               (-2 * t3 + 3 * t2) * value(to) + (t3 - t2) * width * tangent(next);
    };
    RiderKey result{};
    for (unsigned i = 0; i < 3; ++i) {
        result.hip[i] = sample([&](const RiderKey &key) { return key.hip[i]; });
        result.left[i] = sample([&](const RiderKey &key) { return key.left[i]; });
        result.right[i] = sample([&](const RiderKey &key) { return key.right[i]; });
    }
    result.reach = sample([](const RiderKey &key) { return key.reach; });
    result.lean = sample([](const RiderKey &key) { return key.lean; });
    return result;
}
}

RigFrame mount_frame(const RigFrame &root, const Actor &actor, double time) {
    const auto &state = actor.mount;
    const double lag = std::clamp(std::ceil(time / limits::step - 1e-8) * limits::step - time, 0., limits::step);
    const double turn = std::remainder(state.travel_yaw - state.previous_travel_yaw, tau);
    const double yaw = state.travel_yaw - turn * lag / limits::step;
    return {root.space, root.origin,
            root.space.transport_frame(actor.position, root.origin, root.space.frame(actor.position, yaw))};
}

MountMotionPose mount_motion_pose(const h3::Space &space, const Actor &actor, double time) {
    const auto &state = actor.mount;
    const auto &d = *state.design;
    const auto &motion = *state.motion;
    const double age = std::max(0., time - state.since * limits::step);
    const bool casting = state.casting(), leaving = state.phase == MountPhase::Dismount;
    const double transition = casting ? age / (limits::mount_cast_ticks * limits::step) :
                              leaving ? age / motion.dismount_seconds : 1.;
    const double lag = std::clamp(std::ceil(time / limits::step - 1e-8) * limits::step - time, 0., limits::step);
    const double cycle = state.gait - actor.values.velocity * lag / (4.6 * d.stride * d.cycle);
    const double speed = state.riding() ? std::clamp(actor.values.velocity / std::max(.1, actor.movement_speed()), 0., 1.) : 0;
    const auto frame = mount_frame({space, actor.position, space.frame(actor.position, actor.yaw)}, actor, time).axes;
    const double length = space.norm(actor.velocity_tangent);
    const double x = length > .01 ? space.dot(actor.velocity_tangent, frame.east) / length : 0;
    const double z = length > .01 ? space.dot(actor.velocity_tangent, frame.north) / length : 1;
    const double idle = std::sin(time * 1.9);
    double special = 0;
    if (state.special_at >= 0 && speed < .025 && !actor.airborne) {
        const double fraction = (time - state.special_at) / motion.special_seconds;
        if (fraction >= 0 && fraction < 1)
            special = fraction < motion.rise_until ? ease(fraction / motion.rise_until) :
                      fraction < motion.hold_until ? 1 : 1 - ease((fraction - motion.hold_until) / (1 - motion.hold_until));
    }
    const double rear = d.equine() || d.family == MountFamily::Ram ? 1 : .43;
    MountMotionPose pose{};
    // Summon after the rider steps aside; dismiss after their feet land. The
    // standing endpoints share the ordinary actor origin, avoiding a side snap.
    pose.presence = casting ? ease((transition - .10) / .18) :
                    leaving ? 1 - ease((transition - .72) / .25) : 1.;
    pose.body_y = std::sin(cycle * tau * 2) * motion.body_bob * speed + idle * motion.idle_breath * (1 - speed);
    pose.body_y += special * .06;
    pose.body_pitch = -special * motion.rear_angle * rear;
    pose.body_roll = std::sin(cycle * tau) * motion.body_roll * speed + x * .025 * speed;
    pose.head_pitch = idle * motion.idle_head - special * motion.head_toss;
    pose.tail_yaw = std::sin(time * 1.35) * motion.tail_sway;
    RiderKey key = motion.mount.back();
    if (casting)
        key = sample_keys(motion.mount, transition);
    else if (leaving)
        key = sample_keys(motion.dismount, transition);
    const double span = d.body[0] + .58, stirrup = d.seat_y - .78;
    pose.hip = {key.hip[0] * span, .99 + (d.seat_y - .99) * key.hip[1] + pose.body_y * ease(key.hip[1]), key.hip[2]};
    const auto foot = [&](const LocalPoint &key) -> LocalPoint {
        return {key[0] * span, .04 + std::min(key[1], 1.) * (stirrup - .04) +
                    std::max(0., key[1] - 1) * .88 + pose.body_y * ease(key[1]), key[2]};
    };
    pose.left = foot(key.left);
    pose.right = foot(key.right);
    pose.reach = key.reach;
    pose.lean = (casting || leaving ? key.lean : z * .045 * speed + special * .12) + pose.body_pitch;
    const auto body_point = [&](LocalPoint point) -> LocalPoint {
        const double y = point[1] - pose.body_y;
        const double pitched_y = y * std::cos(pose.body_pitch) - point[2] * std::sin(pose.body_pitch);
        const double z = y * std::sin(pose.body_pitch) + point[2] * std::cos(pose.body_pitch);
        return {point[0] * std::cos(pose.body_roll) - (pitched_y - d.seat_y) * std::sin(pose.body_roll),
                pose.body_y + d.seat_y + (pitched_y - d.seat_y) * std::cos(pose.body_roll) +
                    point[0] * std::sin(pose.body_roll), z};
    };
    pose.hip = body_point(pose.hip);
    pose.left = body_point(pose.left);
    pose.right = body_point(pose.right);
    for (unsigned i = 0; i < pose.legs.size(); ++i) {
        const double side = i % 2 ? 1 : -1;
        const bool front = i < 2;
        const double phase = cycle + motion.phase[i] - std::floor(cycle + motion.phase[i]);
        const bool stance = phase < motion.stance;
        const double swing = (phase - motion.stance) / (1 - motion.stance);
        const double travel = (stance ? .5 - phase / motion.stance : -.5 + ease(swing)) * d.stride * speed;
        const double lift = stance ? 0 : std::sin(std::numbers::pi * swing) * d.lift * speed;
        const double base_x = side * d.leg_width * 1.25, base_z = (front ? 1 : -1) * d.body[2] * .62;
        pose.legs[i] = {{base_x, d.body_y - .08 + pose.body_y, base_z},
                        {base_x + x * travel, .12 + lift, base_z + z * travel},
                        {side * .1, 0, front ? .65 : -.75}};
        if (front) {
            pose.legs[i].foot[1] += motion.front_lift * special * rear;
            pose.legs[i].foot[2] -= .12 * special * rear;
        }
        pose.legs[i].hip = body_point(pose.legs[i].hip);
        if (actor.airborne) {
            pose.legs[i].foot[1] += .36;
            pose.legs[i].foot[2] -= front ? .15 : -.10;
        }
    }
    return pose;
}
} // namespace curved
