#include "view/actor_rig.hpp"
#include "view/actor_gesture.hpp"
#include "view/mount_motion.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <numbers>

namespace curved {
namespace {
constexpr double pi = std::numbers::pi;
constexpr std::array right_leg{Bone::RightThigh, Bone::RightShin, Bone::RightBoot};
constexpr std::array left_leg{Bone::LeftThigh, Bone::LeftShin, Bone::LeftBoot};
constexpr std::array right_arm{Bone::RightUpperArm, Bone::RightForearm, Bone::RightHand};
constexpr std::array left_arm{Bone::LeftUpperArm, Bone::LeftForearm, Bone::LeftHand};

h3::Frame tilt(h3::Frame f, double pitch, double roll = 0) {
    const auto up = f.up * std::cos(pitch) + f.north * std::sin(pitch);
    return {f.east * std::cos(roll) + up * std::sin(roll), up * std::cos(roll) - f.east * std::sin(roll),
            f.north * std::cos(pitch) - f.up * std::sin(pitch)};
}

h3::Frame roll_about_forward(h3::Frame f, double roll) {
    return tilt(f, 0., roll);
}

h3::Frame carry(const h3::Space &h, h3::Vec from, h3::Vec to, h3::Frame f) {
    return h.transport_frame(from, to, f);
}

PartPose rigid(const RigFrame &rig, h3::Vec point, double scale = 1, double pitch = 0) {
    return {point, tilt(rig.at(point), pitch), scale};
}

h3::Vec perpendicular(const h3::Space &h, h3::Vec axis, h3::Vec pole) {
    return pole - axis * h.dot(axis, pole);
}

h3::Vec cross(const h3::Space &h, h3::Frame axes, h3::Vec a, h3::Vec b) {
    const double ax = h.dot(a, axes.east), ay = h.dot(a, axes.up), az = h.dot(a, axes.north);
    const double bx = h.dot(b, axes.east), by = h.dot(b, axes.up), bz = h.dot(b, axes.north);
    return axes.east * (ay * bz - az * by) + axes.up * (az * bx - ax * bz) + axes.north * (ax * by - ay * bx);
}

// Intrinsic triangle at the shoulder/hip. Leg endpoints retain their native
// world supports. Extra reach is reserved for the native extreme action poses.
h3::Vec hinge(const RigFrame &guide, h3::Vec start, h3::Vec end, h3::Vec pole, double upper, double lower) {
    const auto &h = guide.space;
    const auto ray = h.log(start, end);
    const double d = std::max(.0001, h.norm(ray));
    const auto direction = ray * (1 / d);
    const auto axes = guide.at(start);
    auto bend = perpendicular(h, direction, h.transport(guide.origin, start, pole));
    if (h.norm(bend) < .055)
        bend = perpendicular(h, direction, axes.east);
    if (h.norm(bend) < .055)
        bend = perpendicular(h, direction, axes.up);
    const double stretch = std::max(1., d / (upper + lower - .007));
    upper *= stretch;
    lower *= stretch;
    const auto joint = [&](double cosine) {
        const double c = std::clamp(cosine, -.995, .995);
        return h.exp(start, (direction * c + h.unit(bend) * std::sqrt(1 - c * c)) * upper);
    };
    if (h.flat())
        return joint((upper * upper + d * d - lower * lower) / (2 * upper * d));
    const double length = h.radius();
    const double sign = h.spherical() ? 1. : -1.;
    return joint((h.cosine(lower / length) - h.cosine(upper / length) * h.cosine(d / length)) /
                 (sign * h.sine(upper / length) * h.sine(d / length)));
}

void chain(SkeletonPose &rig, const std::array<Bone, 3> &bones, const RigFrame &guide, h3::Vec base,
           const PartPose &end, h3::Vec endpoint, h3::Vec pole, double upper, double lower) {
    const auto &h = guide.space;
    const auto joint = hinge(guide, base, endpoint, pole, upper, lower);
    const auto upper_ray = h.log(base, joint), target_ray = h.log(base, endpoint);
    const auto axes = guide.at(base);
    auto normal = cross(h, axes, upper_ray, target_ray);
    if (h.norm(normal) < .00001)
        normal = axes.east;
    const auto part = [&](h3::Vec from, h3::Vec ray, h3::Vec across) {
        const double length = h.norm(ray);
        const auto forward = ray * (1 / length);
        const auto east = h.unit(perpendicular(h, forward, across));
        const auto up = h.unit(cross(h, guide.at(from), forward, east));
        return PartPose{from, {east, up, forward}, length};
    };
    rig[bones[0]] = part(base, upper_ray, normal);
    rig[bones[1]] = part(joint, h.log(joint, endpoint), h.transport(base, joint, normal));
    rig[bones[2]] = end;
}

void add(ActorRigPose &rig, std::string_view visual, PartPose pose, Bone mount = Bone::Count, bool segment = false,
         double width = 1) {
    rig.equipment.at(rig.count++) = {visual, pose, mount, segment, width, {}};
}

void line(ActorRigPose &rig, std::string_view visual, const RigFrame &root, h3::Vec from, h3::Vec to,
          Bone mount = Bone::Count, double width = 1) {
    if (const auto part = segment_pose(root, from, to))
        add(rig, visual, *part, mount, true, width);
}

// Rigidly move a hand and its held pieces in the actor's tangent frame. Each
// piece is reconstructed from the same hand pivot, so multi-part bows and
// strings stay together in flat, spherical and hyperbolic worlds.
void gesture_hand_pose(const RigFrame &root, PartPose &part, h3::Vec anchor,
                       const GestureHand &gesture, bool eye) {
    const auto &h = root.space;
    const double scale = eye ? .68 : 1.;
    const auto axes = root.at(anchor);
    const auto rotate = [&](h3::Vec v) {
        double x = h.dot(v, axes.east), y = h.dot(v, axes.up), z = h.dot(v, axes.north);
        const auto turn = [](double &a, double &b, double radians) {
            const double first = a * std::cos(radians) - b * std::sin(radians);
            b = a * std::sin(radians) + b * std::cos(radians);
            a = first;
        };
        turn(y, z, gesture.rotation[0] * scale);
        turn(z, x, gesture.rotation[1] * scale);
        turn(x, y, gesture.rotation[2] * scale);
        return axes.east * x + axes.up * y + axes.north * z;
    };
    const auto moved_anchor = h.exp(anchor, (axes.east * gesture.offset[0] + axes.up * gesture.offset[1] +
                                              axes.north * gesture.offset[2]) * scale);
    const auto relative = rotate(h.log(anchor, part.position));
    const auto position = h.exp(moved_anchor, h.transport(anchor, moved_anchor, relative));
    const auto at_anchor = carry(h, part.position, anchor, part.frame);
    const h3::Frame frame{rotate(at_anchor.east), rotate(at_anchor.up), rotate(at_anchor.north)};
    part.position = position;
    part.frame = carry(h, moved_anchor, position, carry(h, anchor, moved_anchor, frame));
}

bool has_gesture_motion(const GestureHand &hand) {
    return std::any_of(hand.offset.begin(), hand.offset.end(), [](double x) { return x != 0; }) ||
           std::any_of(hand.rotation.begin(), hand.rotation.end(), [](double x) { return x != 0; });
}

void gesture_equipment(ActorRigPose &rig, const RigFrame &root, PartPose &hand, Bone mount,
                       const GestureHand &gesture, bool eye) {
    if (!has_gesture_motion(gesture))
        return;
    const auto anchor = hand.position;
    for (unsigned i = 0; i < rig.count; ++i)
        if (rig.equipment[i].mount == mount)
            gesture_hand_pose(root, rig.equipment[i].pose, anchor, gesture, eye);
    gesture_hand_pose(root, hand, anchor, gesture, eye);
}

double strike(const WeaponAction &w) {
    if (w.phase != WeaponPhase::Blade)
        return 0;
    const double prepare = pose_ease(w.elapsed / blade_windup(w));
    return prepare * (1 - pose_ease((w.elapsed - blade_follow(w)) /
                                  (std::max(sword_cycle, w.ready_at) - blade_follow(w))));
}

RigFrame aimed(const RigFrame &root, const WeaponAction &w, double weight) {
    const auto &h = root.space;
    const auto target = h.frame(root.origin, w.yaw);
    const double angle = std::atan2(h.dot(target.north, root.axes.east), h.dot(target.north, root.axes.north)) * weight;
    const h3::Frame f{root.axes.east * std::cos(angle) - root.axes.north * std::sin(angle), root.axes.up,
                      root.axes.north * std::cos(angle) + root.axes.east * std::sin(angle)};
    return {h, root.origin, tilt(f, -w.pitch * weight)};
}

double strike_progress(const WeaponAction &w);
double strike_response(const WeaponAction &w);

struct Counterbalance {
    double twist = 0, bank = 0;
};

Counterbalance legs(SkeletonPose &rig, const RigFrame &root, const ActorMotion &m, double time, double action,
                    bool grounded = true) {
    const auto &h = root.space;
    const RigFrame hips{h, root.origin, h.frame(root.origin, m.hips_yaw)};
    std::array<h3::Vec, 2> ankle{};
    std::array<LocalPoint, 2> placement{};
    double height = .946 - m.compression - m.crouch * .21 - action * .025;
    for (int i = 0; i < 2; ++i) {
        const auto &step = m.boots[i];
        const auto axes = tilt(h.frame(step.sole, step.yaw), step.pitch, step.bank);
        const PartPose foot{step.sole, axes};
        ankle[i] = foot.point(h, {0, .108, -.044});
        const auto v = h.log(root.origin, ankle[i]);
        placement[i] = {h.dot(v, hips.axes.east) - (i == 0 ? -.17 : .17), h.dot(v, hips.axes.up), h.dot(v, hips.axes.north)};
        rig[i == 0 ? Bone::RightBoot : Bone::LeftBoot] = foot;
    }
    // Counter-rotate from actual foot separation. A single foot lift shifts
    // the load toward the opposite boot, independent of frame rate or stride
    // direction. Don't model a planted support during flight.
    const double travel = grounded ? m.pace * (1. - .71 * action) : 0.;
    const double lift = std::clamp((placement[0][1] - placement[1][1]) * 5.5, -1., 1.) * travel;
    const double stride = std::clamp((placement[0][2] - placement[1][2]) * 1.45, -1., 1.) * travel;
    const double lateral = std::clamp((placement[0][0] + placement[1][0]) * .29 + .054 * lift, -.14, .14);
    const auto &w = m.action.weapon;
    const double drive = w.phase == WeaponPhase::Blade && grounded ?
        action * (std::lerp(-.039, w.thrust ? .115 : .083, strike_progress(w)) - .061 * strike_response(w)) : 0.;
    const double forward = std::clamp((placement[0][2] + placement[1][2]) * .31 + drive, -.19, .19);
    for (const auto &p : placement) {
        const double x = p[0] - lateral, z = p[2] - forward;
        height = std::min(height, std::max(.63, p[1] + std::sqrt(std::max(.16, .887 * .887 - x * x - z * z))));
    }
    const double breath = std::sin(time * 2.4) * .004;
    const auto pelvis = hips.at(lateral, height + breath - .031 * stride * stride, forward);
    rig[Bone::Pelvis] = rigid(hips, pelvis, 1, m.lean * .22);
    rig[Bone::Pelvis].frame = roll_about_forward(rig[Bone::Pelvis].frame, -.044 * lift);
    const RigFrame pelvis_frame{h, pelvis, rig[Bone::Pelvis].frame};
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto &bones = i == 0 ? right_leg : left_leg;
        chain(rig, bones, pelvis_frame, pelvis_frame.at(.17 * side, -.026, 0), rig[bones[2]], ankle[i],
              pelvis_frame.axes.north + pelvis_frame.axes.east * (.15 * side), .451, .446);
    }
    return {-.166 * stride, .061 * lift};
}

void swim_legs(SkeletonPose &rig, const RigFrame &root, const ActorMotion &motion, double time) {
    const auto &h = root.space;
    const RigFrame hips{h, root.origin, h.frame(root.origin, motion.hips_yaw)};
    const double cycle = time * 3.6;
    const auto pelvis = hips.at(0, .95 + .018 * std::sin(cycle), 0);
    rig[Bone::Pelvis] = rigid(hips, pelvis);
    const RigFrame pelvis_frame{h, pelvis, rig[Bone::Pelvis].frame};
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1., phase = cycle + i * std::numbers::pi;
        const auto &bones = i == 0 ? right_leg : left_leg;
        rig[bones[2]] = rigid(hips, hips.at(side * .19, .09 + .07 * std::sin(phase), .15 * std::cos(phase)),
                               1, .20 * std::sin(phase));
        const auto ankle = rig[bones[2]].point(h, {0, .108, -.044});
        chain(rig, bones, pelvis_frame, pelvis_frame.at(.17 * side, -.026, 0), rig[bones[2]], ankle,
              pelvis_frame.axes.north + pelvis_frame.axes.east * (.15 * side), .451, .446);
    }
}

// Drive the body through a free swing but check it at actual contact.
// The arms still solve to the weapon's independently sampled native sockets.
double strike_progress(const WeaponAction &w) {
    const double stop = w.contact == BladeContact::None ? w.elapsed : std::min(w.elapsed, w.contact_at);
    return pose_ease((stop - blade_windup(w)) / (blade_follow(w) - blade_windup(w)));
}

double strike_response(const WeaponAction &w) {
    if (w.contact == BladeContact::None || w.elapsed < w.contact_at)
        return 0.;
    const double age = w.elapsed - w.contact_at;
    const double strength = w.contact == BladeContact::Body ? .42 : 1.;
    return strength * 1.68 * std::sin(34 * age) * std::exp(-14 * age);
}

PartPose blend_part(const h3::Space &h, const PartPose &a, const PartPose &b, double amount) {
    if (amount <= 0)
        return a;
    if (amount >= 1)
        return b;
    const auto point = h.interpolate(a.position, b.position, amount);
    const auto start = carry(h, a.position, point, a.frame), end = carry(h, b.position, point, b.frame);
    const auto normal = [&](h3::Vec first, h3::Vec last, h3::Vec fallback) {
        const auto v = first * (1 - amount) + last * amount;
        return h.norm(v) < .0001 ? fallback : h.unit(v);
    };
    const auto forward = normal(start.north, end.north, start.north);
    const auto across = normal(start.east, end.east, start.east);
    auto tangent = perpendicular(h, forward, across);
    if (h.norm(tangent) < .0001)
        tangent = perpendicular(h, forward, start.up);
    if (h.norm(tangent) < .0001)
        tangent = perpendicular(h, forward, start.east);
    const auto east = h.unit(tangent);
    const auto up = h.unit(cross(h, start, forward, east));
    return {point, {east, up, forward}, std::lerp(a.scale, b.scale, amount)};
}

PartPose shield_at(const RigFrame &root, const Actor &a, const ActionPose &action, double time, bool eye,
                   std::optional<h3::Vec> eye_feet) {
    const auto &h = root.space;
    const double kick = charge_fraction(a.shield_recoil_until - time, guard_impact_time);
    if (eye) {
        const auto p = root.at(.68 + kick * .06, -.62 - kick * .04, 1.01 - kick * .12);
        auto axes = root.at(p);
        constexpr double angle = .38;
        axes = {axes.east * std::cos(angle) - axes.north * std::sin(angle), axes.up,
                axes.east * std::sin(angle) + axes.north * std::cos(angle)};
        const double rattle = kick * std::sin(10. * (1. - kick));
        const PartPose ready{p, tilt(axes, .22 + .09 * rattle, -.065 * rattle), .82};
        if (action.guard <= 0.)
            return ready;
        // Keep the lower-left carry, but bring the raised rim to the actual
        // intercept plane. The eye frame may use the opposite lateral sign.
        const auto mesh = actor_mesh_pose(h, a, WeaponStyle::Blade, eye_feet.value_or(a.position),
                                          a.yaw, a.walk, 0, time);
        const auto raised = native_shield(h, mesh.position, a.yaw, 1.);
        const auto center = h.exp(raised.center, raised.frame.north * (-.14 * kick));
        auto frame = carry(h, raised.center, center, raised.frame);
        if (h.dot(frame.east, root.at(center).east) < 0)
            frame.east = frame.east * -1;
        return blend_part(h, ready, {center, frame}, pose_ease(action.guard));
    }
    const double yaw = std::atan2(h.dot(root.axes.north, h.frame(root.origin).east),
                                  h.dot(root.axes.north, h.frame(root.origin).north));
    // The collision owner uses the same native hurt offset for the shield.
    const auto mesh = actor_mesh_pose(h, a, WeaponStyle::Blade, root.origin, yaw, a.walk, 0, time);
    const auto shield = native_shield(h, mesh.position, yaw, action.guard);
    const auto point = h.exp(shield.center, shield.frame.north * (-.14 * kick));
    return {point, carry(h, shield.center, point, shield.frame)};
}

void blade(ActorRigPose &rig, const RigFrame &root, h3::Vec feet, const WeaponAction &w, double reach,
           double body_yaw, double crouch, std::string_view visual, Bone mount, PartPose &hand, bool eye,
           double breath, double sway, double guard = 0.) {
    const auto &h = root.space;
    const bool left = mount == Bone::LeftHand;
    const double side = left ? 1. : -1.;
    const bool active = w.phase == WeaponPhase::Blade && left == w.left_hand;
    const double yaw = active ? w.yaw : body_yaw;
    auto [grip, tip] = native_blade(h, feet, yaw, w.pitch, w.elapsed, w, reach, left, crouch);
    if (eye) {
        // Frame the ready weapon in the foreground, then blend into the exact
        // native blade at the start of the live stroke and after its contact.
        const auto brace = pose_ease(guard);
        const auto ready = root.at(side * (.46 + .093 * brace) + sway * .18,
                                   -.44 + .14 * crouch + breath - std::abs(sway) * .21 + .068 * brace,
                                   .91 + side * sway * .23 - .054 * brace);
        const auto f = root.at(ready);
        const auto ready_tip = h.exp(ready, h.unit(f.east * (-side * .12 + sway * .21) +
                                                  f.up * (.63 + breath * 1.4) + f.north * .77) *
                                         (sword_length(reach) * .65));
        const double end = w.contact == BladeContact::None ? blade_follow(w) : w.contact_at + .125;
        const double weight = active ? pose_ease(w.elapsed / blade_windup(w)) *
            (1. - pose_ease((w.elapsed - end) / std::max(.05, w.ready_at - end))) : 0.;
        grip = h.interpolate(ready, grip, weight);
        tip = h.interpolate(ready_tip, tip, weight);
    }
    if (auto edge = segment_pose(root, grip, tip)) {
        // Turn the wrist around the grip-tip axis. Expose the bevel at rest,
        // lead with the cutting edge and let the hilt ring against a guard.
        const double load = active ? strike(w) : 0.;
        const double rest_roll = side * (.38 + breath * 2. + sway * .34);
        const double cut_roll = w.overhead ? 1.46 : w.thrust ? .34 : w.reverse ? .27 : -.27;
        const double roll = std::lerp(rest_roll, cut_roll + .18 * side * strike_response(w), load);
        edge->frame = roll_about_forward(edge->frame, roll);
        add(rig, visual, *edge, mount, true);
        hand = {grip, edge->frame, eye ? .90 : 1.};
    }
}

void bow(ActorRigPose &rig, const RigFrame &root, const ActionPose &m, PartPose &right, PartPose &left, bool eye) {
    const auto &h = root.space;
    const double raised = m.bow_raise, pull = m.bow_pull;
    const auto aim = eye ? root : aimed(root, m.weapon, raised);
    // At a level full draw, the shaft runs through the native 1.45 m
    // launch line. A grip is below the arrow shelf and remains on the riser.
    const auto base = eye ? root.at(0, -.075, 0) : root.at(0, 1.45, 0);
    const RigFrame shelf{h, base, aim.at(base)};
    // Braced hand recoils into the shoulder before the limbs finish ringing.
    // Nothing shifts during the draw, including the last loaded frame.
    const double age = m.weapon.phase == WeaponPhase::Recover && !m.arrow ? m.weapon.elapsed : 0.;
    const double shock = raised * std::exp(-19 * age) * std::sin(42 * age);
    const auto center = eye ? shelf.at(std::lerp(.32, -.038, raised), -.28 * (1 - raised) + .035 * shock,
                                       std::lerp(.77, 1., raised) - .08 * shock)
                            : shelf.at(std::lerp(.45, -.041, raised), -.37 * (1 - raised) + .025 * shock,
                                       std::lerp(.25, .59, raised) - .06 * shock);
    const auto axes = roll_about_forward(shelf.at(center), std::lerp(-.64, eye ? .31 : .16, raised) + .11 * shock);
    const RigFrame stave{h, center, axes};
    const double size = eye ? 1.02 : 1.;
    const auto grip = stave.at(0, -.111 * size, 0);
    left = {grip, stave.at(grip), eye ? .90 : 1.};
    add(rig, "core:rig_bow_riser", rigid(stave, center, size), Bone::LeftHand);
    // The riser's shelf is left of its centerline in the authored mesh.
    constexpr double shelf_x = -.028, shaft_y = .0085;
    const auto rest_point = stave.at(shelf_x * size, shaft_y * size, 0);
    const auto nock_at = [&](double extension) {
        return stave.at((shelf_x - (eye ? .028 * extension : 0)) * size,
                        (shaft_y - (eye ? .048 * extension : 0)) * size,
                        (-.103 - (eye ? .47 : .49) * extension) * size);
    };
    const auto nock = nock_at(pull);
    for (const double side : {-1., 1.}) {
        const auto base_limb = stave.at(0, side * .086 * size, 0);
        const auto belly = stave.at(0, side * (.32 - .023 * pull) * size, (.037 - .067 * pull) * size);
        const auto hook = stave.at(0, side * (.56 - .053 * pull) * size, (.015 - .115 * pull + .013 * shock) * size);
        const auto tip = stave.at(0, side * (.666 - .081 * pull) * size, (-.075 - .148 * pull + .035 * shock) * size);
        line(rig, "core:rig_bow_limb", stave, base_limb, belly, Bone::LeftHand, 1.06 * size);
        line(rig, "core:rig_bow_limb", stave, belly, hook, Bone::LeftHand, .78 * size);
        line(rig, "core:rig_bow_limb", stave, hook, tip, Bone::LeftHand, .53 * size);
        // Retain the world-view gauge for distant silhouettes. At full
        // draw the nock sits centimetres from the lens.
        line(rig, "core:rig_string", stave, tip, nock, Bone::LeftHand, eye ? .43 : 1.);
    }
    const auto hand_nock = nock_at(m.bow_hand_pull);
    const auto nock_frame = stave.at(hand_nock);
    const auto draw_hand = h.exp(hand_nock, nock_frame.east * -.045 - nock_frame.up * .015);
    const auto rest = eye ? root.at(-.31, -.56, .69) : root.at(-.365, .86, .07);
    const auto drawing = h.interpolate(rest, draw_hand, m.bow_seat);
    // Hook the leather tab over the string, then turn the wrist as the
    // string snaps forward and the hand follows through toward the cheek.
    const double release = m.bow_hand_pull - pull;
    const auto wrist = roll_about_forward(nock_frame, m.bow_seat * (.30 + .24 * release));
    right = {drawing, carry(h, hand_nock, drawing, wrist), eye ? .90 : 1.};
    if (m.arrow) {
        const auto axis = h.unit(h.log(nock, rest_point));
        const auto shaft = h.exp(nock, axis * (.35 * size));
        const auto arrow = segment_pose(stave, nock, rest_point);
        if (arrow)
            add(rig, "core:rig_arrow", {shaft, carry(h, nock, shaft, arrow->frame), size}, Bone::RightHand);
    }
}

void focus(ActorRigPose &rig, const RigFrame &root, const ActionPose &m, PartPose &right, PartPose &left,
           bool eye, bool staff, const NativeStaff *physical) {
    const auto &h = root.space;
    const double lift = m.cast;
    const double release = m.weapon.phase == WeaponPhase::Recover ? std::exp(-m.weapon.elapsed * 13.) : 0.;
    const double inscribe = has_staff_action(m.weapon) ? 0 : m.ground_cast;
    const auto aim = eye ? root : aimed(root, m.weapon, m.orb ? lift * .6 : 0.);
    const auto p = physical ? physical->grip
                             : eye ? root.at(-.43 + .19 * lift, -.49 + .21 * lift - .12 * inscribe, .92 + .20 * lift)
                                   : root.at(-.44 + .16 * lift, 1.14 + .25 * lift - .14 * inscribe, .16 + .40 * lift + .12 * inscribe);
    auto f = physical ? physical->frame : tilt(aim.at(p), .10 + lift * (staff ? .46 : .18), -.14);
    if (inscribe > 0 && h.valid(m.ground_target)) {
        const auto tip = h.log(p, m.ground_target);
        if (h.norm(tip) > .07) {
            const auto toward = h.unit(f.up * (1 - inscribe * .90) + h.unit(tip) * (.90 * inscribe));
            const auto east = h.unit(perpendicular(h, toward, f.east));
            f = {east, toward, h.unit(cross(h, aim.at(p), east, toward))};
        }
    }
    right = {p, f, eye ? .90 : 1.};
    add(rig, staff ? "core:rig_staff" : "core:rig_focus", {p, f, eye && !physical ? .76 : 1.}, Bone::RightHand);
    const auto palm = eye ? root.at(.40 - .16 * lift, -.53 + .26 * lift + .025 * release,
                                    .69 + .24 * lift + .07 * release)
                          : root.at(.38 - .08 * lift, .86 + .44 * lift - .11 * inscribe + .04 * release,
                                    .07 + .43 * lift + .13 * inscribe + .10 * release);
    left = {palm, tilt(root.at(palm), .35 + lift * .80 + .15 * release, .22), eye ? .90 : 1.};
    if (m.orb) {
        const auto top = physical ? physical->tip : root.space.exp(p, f.up * (eye ? .245 : .305) + f.north * .038);
        add(rig, "core:arcane_bolt", rigid(aim, top, lift * (.16 + .26 * m.charge)), Bone::RightHand);
    }
}

void siege(ActorRigPose &rig, const RigFrame &root, const ActorMotion &m, bool eye) {
    const auto &h = root.space;
    const auto &a = m.action;
    if (!eye) {
        for (int i = 0; i < 4; ++i) {
            const int side = i / 2;
            const double sign = side == 0 ? -1. : 1.;
            const double axle = i % 2 == 0 ? -.91 : .91;
            const auto wheel = root.at(sign * 1.06, .494 + m.suspension[i], axle);
            rig.wheels[i] = rigid(root, wheel, 1, m.wheel[side]);
            line(rig, "core:rig_bow_limb", root, root.at(sign * .81, .50, axle), wheel, Bone::Count, 2.7);
        }
    }
    const auto pivot = eye ? root.at(-.46, -.58, 1.28) : root.at(0, 1.05, 0);
    const auto lever = rigid(root, pivot, eye ? .90 : 1.35, a.arm_angle - pi * .5);
    add(rig, "core:rig_siege_arm", lever);
    if (a.stone) {
        const auto cup = lever.point(h, {0, 0, 1});
        const auto tray = eye ? root.at(-.47, -.85, .67) : root.at(0, .55, -1.02);
        const auto center = h.interpolate(tray, cup, a.stone_seat);
        add(rig, "core:effect", rigid(root, center, eye ? .46 : .58));
        rig.equipment[rig.count - 1].tint = std::array{.53f, .49f, .41f};
    }
    const auto place = eye ? root.at(-.47, -.57, .98) : root.at(0, .75, -.85);
    const auto crank = rigid(root, place, eye ? .83 : 1., a.winch);
    add(rig, "core:rig_winch", crank);
    const auto cord_a = crank.point(h, {0, .10, 0});
    const auto cord_b = lever.point(h, {0, 0, .36});
    line(rig, "core:rig_string", root, cord_a, cord_b, Bone::Count, 4.5);
    if (eye) {
        const auto grip = crank.point(h, {.336, .25, 0});
        const auto wrist = carry(h, crank.position, grip, crank.frame);
        const auto left = root.at(.31, -.50, .70);
        const std::array ends{PartPose{grip, wrist, .9}, PartPose{left, root.at(left), .9}};
        for (int i = 0; i < 2; ++i) {
            const double side = i == 0 ? -1. : 1.;
            chain(rig.skeleton, i == 0 ? right_arm : left_arm, root, root.at(side * .46, -.76, .39), ends[i],
                  ends[i].position, root.axes.east * side - root.axes.up, .32, .35);
        }
    }
}

LocalPoint components(const h3::Space &h, h3::Frame f, h3::Vec v) {
    return {h.dot(v, f.east), h.dot(v, f.up), h.dot(v, f.north)};
}

h3::Vec vector(h3::Frame f, LocalPoint v) {
    return f.east * v[0] + f.up * v[1] + f.north * v[2];
}

bool segmented(Bone bone) {
    return actor_bones[static_cast<unsigned>(bone)].segment;
}

h3::Vec socket(const h3::Space &h, const SkeletonPose &rig, Bone bone, LocalPoint local) {
    const auto &pose = rig[bone];
    if (segmented(bone)) {
        local[0] /= pose.scale;
        local[1] /= pose.scale;
    }
    return pose.point(h, local);
}

ActorRigPose resting_rig(const RigFrame &root, const Actor &actor, const BuildingUse &use, double time) {
    const auto &h = root.space;
    const auto &post = use.pose;
    ActorRigPose result;
    auto &rig = result.skeleton;
    const auto action = post.activity;
    const bool asleep = action == PostActivity::Sleep, sitting = seated_activity(action);
    const bool praying = action == PostActivity::Pray, fire = action == PostActivity::TendFire;
    const bool leaving = use.phase == ActivityPhase::Leave;
    const bool entering = use.phase == ActivityPhase::Enter;
    const double stage = activity_stage(use, time), weight = activity_weight(use, time);
    const auto frame = h.frame(post.position, post.yaw);
    const RigFrame station{h, post.position, frame};
    const double yaw = h.transport_yaw(post.position, root.origin, post.yaw);
    const RigFrame feet_frame{h, root.origin, h.frame(root.origin, yaw)};
    const bool hip_anchor = sitting || asleep || action == PostActivity::Drink;
    const double cycle = time + (actor.handle.ref & 0xffU) * .023;
    const auto wave = [&](double period) { return std::sin(cycle * 2 * pi / period); };
    const auto phrase = [](double beat, double begin, double peak, double relax, double end) {
        return pose_ease((beat - begin) / (peak - begin)) * (1 - pose_ease((beat - relax) / (end - relax)));
    };
    const auto turned = [](h3::Frame f, double angle) {
        return h3::Frame{f.east * std::cos(angle) - f.north * std::sin(angle), f.up,
                         f.north * std::cos(angle) + f.east * std::sin(angle)};
    };
    const double lift = sitting || praying
        ? (leaving ? pose_ease(stage / .23) * (1 - pose_ease((stage - .31) / .51)) * use.leave_from
                   : entering ? .48 * std::sin(pi * stage) : 0)
        : 0;
    const auto low_hip = hip_anchor ? post.position
                                  : station.at(0, praying ? .49 : fire ? .75 : .94, praying ? .04 : 0.);
    std::array<LocalPoint, 2> hands{{{-.28, .07, .10}, {.28, .07, .10}}};
    double lean = .03, twist = 0., nod = 0., glance = 0.;
    double sway = 0., reach = 0., drop = 0., grip_pitch = .08, grip_roll = 0., page = -1.;
    std::string_view tool;
    switch (action) {
    case PostActivity::Sit: {
        const double beat = std::fmod(cycle, 9.4);
        const double look = phrase(beat, 1.05, 1.65, 2.35, 2.95) -
                            .75 * phrase(beat, 5.3, 5.9, 6.62, 7.37);
        glance = .50 * look;
        twist = .12 * look;
        sway = .025 * look;
        lean = .07 + .036 * wave(3.2);
        hands = {{{-.245, -.02, .38}, {.245, -.02, .38 + .06 * look}}};
        break;
    }
    case PostActivity::Eat:
    case PostActivity::Drink: {
        const bool drinking = action == PostActivity::Drink;
        const double beat = std::fmod(cycle, 5.9);
        const double taste = phrase(beat, .45, 1.25, 1.95, 2.75);
        const double swallow = phrase(beat, 1.25, 1.63, 1.85, 2.23);
        const double chew = phrase(beat, 1.95, 2.17, 3.13, 3.41) * wave(.32);
        hands[0] = {std::lerp(-.24, -.045, taste), std::lerp(.25, .61, taste), std::lerp(.44, .21, taste)};
        hands[1] = {.26, drinking ? .04 + .20 * swallow : .05, drinking ? .08 + .10 * swallow : .37};
        lean = drinking ? -.08 * swallow : .12 + .055 * taste;
        nod = drinking ? -.18 * swallow : .12 * taste + .032 * chew;
        glance = .29 * phrase(beat, 3.7, 4.0, 4.7, 5.4);
        tool = drinking ? "core:garrison_cup" : "core:garrison_bread";
        grip_pitch = drinking ? -.20 * taste - .57 * swallow : -.21 * taste;
        break;
    }
    case PostActivity::Read: {
        const double beat = std::fmod(cycle, 7.1);
        const double lift_page = phrase(beat, 2.56, 2.93, 3.52, 3.85);
        const double across = pose_ease((beat - 2.83) / .72) * (1 - pose_ease((beat - 3.57) / .42));
        const double look_up = phrase(beat, 5.0, 5.55, 6.0, 6.63);
        hands = {{{-.165, .335 + .032 * look_up, .405}, {.169 - .29 * across, .35 + .16 * lift_page, .407}}};
        nod = .30 + .09 * wave(1.83) - .37 * look_up;
        glance = .12 * wave(1.83) + .32 * look_up;
        lean = .12 - .15 * look_up;
        grip_pitch = .16 - .12 * look_up;
        page = (beat - 2.85) / .68;
        tool = "core:amenity_ledger";
        break;
    }
    case PostActivity::Smith: {
        const double beat = std::fmod(cycle, 4.65);
        const double raise = .56 * phrase(beat, .15, .53, .61, .72) +
                             .70 * phrase(beat, .94, 1.32, 1.42, 1.53) +
                             phrase(beat, 1.92, 2.68, 2.91, 3.08);
        const double strike = .55 * phrase(beat, .57, .72, .76, .93) +
                              .63 * phrase(beat, 1.40, 1.53, 1.59, 1.80) +
                              phrase(beat, 2.85, 3.08, 3.16, 3.48);
        hands = {{{-.13 - .19 * raise, .44 + .40 * raise + .17 * strike, .54 - .43 * raise},
                  {.21, .38 + .11 * strike, .57 - .10 * strike}}};
        lean = .09 + .23 * strike - .20 * raise;
        twist = -.25 * raise + .16 * strike;
        reach = .075 * strike;
        drop = .065 * strike;
        nod = .13 + .10 * strike;
        grip_pitch = .16 - 1.60 * raise - .45 * strike;
        tool = "core:amenity_mallet";
        break;
    }
    case PostActivity::TendFire: {
        const double beat = std::fmod(cycle, 4.9);
        const double push = phrase(beat, .44, 1.39, 2.52, 3.63);
        const double rake = std::sin(beat * 4.1) * push;
        hands = {{{-.14 + .14 * rake, .148, .23 + .23 * push},
                  {.14 + .12 * rake, .11, .32 + .12 * push}}};
        lean = .22 + .26 * push;
        twist = .16 * rake;
        sway = .04 * rake;
        reach = .14 * push;
        nod = .16 + .19 * push;
        grip_pitch = .08 - .07 * push;
        grip_roll = .29 * rake;
        tool = "core:amenity_poker";
        break;
    }
    case PostActivity::Pray: {
        const double beat = std::fmod(cycle, 6.8);
        const double bow = phrase(beat, 2.8, 3.64, 4.32, 5.18);
        const double open = phrase(beat, .28, .94, 1.24, 2.08);
        const double span = .053 + .19 * open;
        hands = {{{-span, .39 + .14 * open, .30}, {span, .39 + .14 * open, .30}}};
        lean = .18 + .43 * bow;
        nod = .21 + .32 * bow - .17 * open;
        grip_pitch = -.67 + .45 * bow;
        grip_roll = .55 * open;
        break;
    }
    case PostActivity::Stock: {
        const double beat = std::fmod(cycle, 5.1);
        const double shelf = std::max(phrase(beat, .04, .65, .76, 1.41), phrase(beat, 2.92, 3.62, 3.79, 4.49));
        const double inspect = phrase(beat, 1.2, 1.77, 2.38, 2.99);
        hands = {{{-.16, .26 + .17 * inspect - .10 * shelf, .23 + .33 * shelf},
                  {.16, .26 + .16 * inspect - .10 * shelf, .23 + .33 * shelf}}};
        lean = .12 + .29 * shelf - .07 * inspect;
        reach = .09 * shelf;
        nod = .19 + .23 * inspect;
        grip_roll = .21 * inspect;
        if (beat >= .65 && beat <= 3.74)
            tool = "core:amenity_parcel";
        break;
    }
    case PostActivity::Sleep:
        nod = .034 * wave(4.1);
        hands = {{{-.30, .11, .10}, {.30 - .019 * wave(4.1), .11, .10}}};
        break;
    case PostActivity::Stand:
    case PostActivity::Lookout:
        break;
    }

    auto pelvis = h.interpolate(root.at(0, .92, 0), low_hip, weight);
    const auto pelvis_axes = station.at(pelvis);
    pelvis = h.exp(pelvis, pelvis_axes.north * (reach * weight + (leaving ? .24 * lift : .09 * lift)) +
                           pelvis_axes.east * (sway * weight) - pelvis_axes.up * (drop * weight));
    const double pitch = asleep ? -pi * .5 * weight : lean * weight + .40 * lift;
    const RigFrame trunk{h, pelvis, tilt(turned(station.at(pelvis), twist * weight), pitch)};
    rig[Bone::Pelvis] = {pelvis, trunk.axes};
    rig[Bone::Torso] = {pelvis, trunk.axes};
    const auto head = trunk.at(0, .655, .018);
    rig[Bone::Head] = {head, tilt(turned(trunk.at(head), glance * weight), nod * weight)};

    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto standing_boot = feet_frame.at(side * .17, .012, 0);
        auto planted = standing_boot;
        if (sitting || praying) {
            const auto base = h.ground(station.at(side * .17, 0, sitting ? .54 : -.35));
            planted = h.lift(base, h.height(root.origin) + .014);
        } else if (asleep)
            planted = station.at(side * .16, .058, .83);
        const auto boot = h.interpolate(standing_boot, planted, weight);
        const auto boot_axes = tilt(station.at(boot), asleep ? -pi * .5 * weight : praying ? -.58 * weight : 0.);
        const PartPose shoe{boot, boot_axes};
        chain(rig, i == 0 ? right_leg : left_leg, trunk, trunk.at(side * .161, -.04, 0), shoe,
              shoe.point(h, {0, .09, 0}), asleep ? station.axes.up : station.axes.north, .45, .44);
        // On standing up the hands press on the knees as the weight shifts forward.
        const auto [x, y, z] = hands[i];
        const auto hand_point = trunk.at(std::lerp(side * .28, x, weight),
                                         std::lerp(.025, y, weight) - lift * (leaving ? .16 : .05),
                                         std::lerp(.08, z, weight) + lift * (leaving ? .27 : .15));
        const PartPose hand{hand_point, tilt(trunk.at(hand_point), grip_pitch * weight, -side * grip_roll * weight)};
        chain(rig, i == 0 ? right_arm : left_arm, trunk, trunk.at(side * .307, .545, .008),
              hand, hand.position, trunk.axes.east * (side * .48) - trunk.axes.up, .372, .371);
        if (i == 0 && !tool.empty() && weight > .53 && (!leaving || stage < .23)) {
            const RigFrame grip{h, hand.position, hand.frame};
            const auto held = action == PostActivity::Read ? grip.at(.158, .034, .03)
                            : action == PostActivity::Stock ? grip.at(.145, .025, .065)
                            : grip.at(0, .026, .057);
            const auto held_pose = rigid(grip, held);
            add(result, tool, held_pose, Bone::RightHand);
            if (action == PostActivity::Read && page > 0 && page < 1) {
                const RigFrame book{h, held, held_pose.frame};
                const auto spine = book.at(0, .018, 0);
                const PartPose leaf{spine, roll_about_forward(book.at(spine), pi * pose_ease(page))};
                add(result, "core:amenity_ledger_page", leaf, Bone::RightHand);
            }
        }
    }
    return result;
}
} // namespace

std::optional<ActorRigPose> actor_activity_rig(const RigFrame &root, const Actor &actor, double time) {
    if (!actor.activity || actor.activity->phase == ActivityPhase::Approach)
        return {};
    return resting_rig(root, actor, *actor.activity, time);
}
h3::Vec limb_hinge(const RigFrame &guide, h3::Vec start, h3::Vec end, h3::Vec pole, double upper, double lower) {
    return hinge(guide, start, end, pole, upper, lower);
}
std::optional<ActorRigPose> actor_mount_rig(const RigFrame &actor_root, const Actor &actor, double time) {
    if (actor.mount.phase == MountPhase::Foot || !actor.mount.design)
        return {};
    const auto root = mount_frame(actor_root, actor, time);
    const auto pose = mount_motion_pose(root.space, actor, time);
    const auto &h = root.space;
    const auto &design = *actor.mount.design;
    const auto at = [&](LocalPoint point) { return root.at(point[0], point[1], point[2]); };
    ActorRigPose result;
    auto &rig = result.skeleton;
    const auto hip = at(pose.hip);
    rig[Bone::Pelvis] = rigid(root, hip);
    const RigFrame torso{h, hip, tilt(root.at(hip), pose.lean, -pose.body_roll)};
    rig[Bone::Torso] = {hip, torso.axes};
    rig[Bone::Head] = {torso.at(0, .64, 0), torso.at(torso.at(0, .64, 0))};
    for (unsigned i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1 : 1;
        const auto sole = at(i == 0 ? pose.left : pose.right);
        const auto ankle = h.exp(sole, h.up(sole) * .09);
        chain(rig, i == 0 ? left_leg : right_leg, root,
              at({pose.hip[0] + side * .17, pose.hip[1] - .015, pose.hip[2]}),
              rigid(root, sole), ankle, root.axes.east * (side * .12) + root.axes.up * .08 + root.axes.north, .45, .44);
        const double seated = pose_ease(1 - std::abs(pose.hip[0]) / (design.body[0] + .58));
        const auto shoulder = torso.at(side * .26, .50, 0);
        const auto relaxed = torso.at(side * .34, .01, .09);
        const auto hand_on_mount = h.interpolate(root.at(-design.body[0] - .09, design.seat_y + .12,
                                                        i == 0 ? .28 : -.18),
                                                  root.at(side * .22, design.seat_y + .24, .38), seated);
        auto hand = h.interpolate(relaxed, hand_on_mount, pose.reach);
        const auto ray = h.log(shoulder, hand);
        if (h.norm(ray) > .735)
            hand = h.exp(shoulder, h.unit(ray) * .735);
        chain(rig, i == 0 ? left_arm : right_arm, root, shoulder, rigid(root, hand), hand,
              root.axes.east * side - root.axes.north * .35, .372, .371);
    }
    return result;
}

h3::Vec activity_camera_target(const h3::Space &space, const Actor &actor, h3::Vec feet, double standing_height,
                               double time, bool first_person) {
    if (const auto mount = actor_mount_rig({space, feet, space.frame(feet, actor.yaw)}, actor, time))
        return first_person ? mount->skeleton[Bone::Head].point(space, {0, .185, .077}) :
                              mount->skeleton[Bone::Torso].point(space, {0, .32, .05});
    const auto use = actor_activity_rig({space, feet, space.frame(feet, actor.yaw)}, actor, time);
    if (!use)
        return space.offset(feet, 0, standing_height, 0);
    if (first_person)
        return use->skeleton[Bone::Head].point(space, {0, .185, .077});
    return use->skeleton[Bone::Torso].point(space, {0, .32, .05});
}

NativeStaff observed_staff(const h3::Space &h, h3::Vec position, double yaw, const Actor &actor,
                           const ActionPose &action, bool healing) {
    if (has_staff_action(action.weapon))
        yaw = action.weapon.yaw;
    return staff_cast_pose(h, position, yaw, staff_pitch(actor, action.weapon), healing);
}

ActorRigPose actor_rig_pose(const RigFrame &root, const Actor &a, const UnitDef &unit, const AttackDef &attack,
                            const ActorMotion &m, double time, bool eye, const NativeStaff *eye_staff,
                            std::optional<h3::Vec> eye_feet) {
    const auto &h = root.space;
    const auto style = weapon_style(unit, attack);
    ActorRigPose result;
    if (style == WeaponStyle::Siege) {
        siege(result, root, m, eye);
        return result;
    }
    if (!eye)
        if (auto mount = actor_mount_rig(root, a, time))
            return *mount;
    if (!eye)
        if (auto activity = actor_activity_rig(root, a, time))
            return *activity;
    const double active = strike(m.action.weapon);
    const double exertion = std::max({active, m.action.bow_raise * .60, m.action.cast * .52});
    // Native attacks always win over cosmetic gestures. In particular, an
    // arrow, blade stroke, or staff crystal stays on its real launch/contact
    // trajectory even when a cast was accepted in the same interval.
    auto gesture = sample_gesture(m.action.gesture, m.action.gesture_time, m.action.visuals);
    const auto *gesture_recipe = m.action.visuals ? m.action.visuals->gesture(m.action.gesture.presentation_id, m.action.gesture.kind) : nullptr;
    // Radiance is published at a completed staff release. Its free hand may
    // continue that cast while the other stays bound to the native crystal.
    const bool radiance_release = unit.staff_cast && style == WeaponStyle::Staff &&
                                   gesture_recipe && gesture_recipe->allow_staff_recovery &&
                                   m.action.weapon.phase == WeaponPhase::Recover;
    if ((m.action.weapon.phase != WeaponPhase::Idle && !radiance_release) || m.action.arrow || m.action.orb ||
        (style == WeaponStyle::Bow && m.action.bow_raise > .01))
        gesture = {};
    auto &rig = result.skeleton;
    if (!eye) {
        Counterbalance balance;
        if (a.water.swimming())
            swim_legs(rig, root, m, time + (a.handle.ref % 71) * .19);
        else
            balance = legs(rig, root, m, time + (a.handle.ref % 71) * .19, exertion, !a.airborne);
        const auto &pelvis = rig[Bone::Pelvis];
        double twist = gesture.twist + balance.twist, action_pitch = 0, action_bank = balance.bank;
        if (active > 0) {
            const auto &w = m.action.weapon;
            const double stroke = strike_progress(w);
            const double side = w.reverse != w.left_hand ? -1. : 1.;
            if (w.thrust) {
                twist += side * std::lerp(-.17, .12, stroke) * active;
                action_pitch = std::lerp(-.09, .22, stroke) * active;
            } else if (w.overhead) {
                twist += side * std::lerp(-.16, .14, stroke) * active;
                action_pitch = std::lerp(-.20, .26, stroke) * active;
                action_bank = side * std::lerp(-.08, .06, stroke) * active;
            } else {
                twist += side * std::lerp(-.39, .48, stroke) * active;
                action_pitch = std::lerp(-.06, .12, stroke) * active;
                action_bank = side * std::lerp(-.10, .08, stroke) * active;
            }
            const double check = strike_response(w) * active;
            twist -= side * .18 * check;
            action_pitch -= .12 * check;
            action_bank -= side * .07 * check;
        } else if (style == WeaponStyle::Bow) {
            twist -= .68 * m.action.bow_raise;
            if (m.action.weapon.phase == WeaponPhase::Recover) {
                const double age = m.action.weapon.elapsed;
                const double recoil = std::exp(-age * 16.) * std::cos(age * 31.);
                action_pitch -= .075 * recoil;
                action_bank += .035 * recoil;
            }
        }
        const auto f = h.frame(pelvis.position, h.transport_yaw(root.origin, pelvis.position, m.hips_yaw + twist));
        double recoil_pitch = 0, recoil_bank = 0;
        if (a.hurt_until > time) {
            const auto direction = h.log(root.origin, a.hurt_from);
            const auto horizontal = perpendicular(h, root.axes.up, direction);
            if (h.norm(horizontal) > .02) {
                const double impact = charge_fraction(a.hurt_until - time, hurt_recoil_time);
                const double kick = pose_ease((1 - impact) / .16) * impact * .16;
                const auto from = h.unit(horizontal);
                recoil_pitch = -h.dot(from, root.axes.north) * kick;
                recoil_bank = h.dot(from, root.axes.east) * kick;
            }
        }
        const double inhale = std::sin(time * 2.4 + (a.handle.ref % 71) * .19) *
                              .016 * (1. - m.pace) * (1. - exertion);
        const auto torso = tilt(f, m.lean + m.crouch * .32 + exertion * .16 + recoil_pitch + action_pitch + gesture.pitch + inhale,
                                m.bank + recoil_bank + action_bank + gesture.bank);
        rig[Bone::Torso] = {pelvis.position, torso};
        const RigFrame upper{h, pelvis.position, torso};
        const auto neck = upper.at(0, .655, .019);
        const auto frame = h.frame(root.origin);
        const double yaw = std::atan2(h.dot(root.axes.north, frame.east), h.dot(root.axes.north, frame.north));
        const auto sight = h.frame(neck, h.transport_yaw(root.origin, neck, yaw));
        const double aim = std::max(active, m.action.bow_raise);
        const double pitch = m.lean * .20 - std::clamp(m.action.weapon.pitch, -.76, .76) * .74 * aim;
        rig[Bone::Head] = {neck, tilt(sight, pitch + recoil_pitch * .57, recoil_bank * .55)};
    }
    const double sway = std::sin(m.walk) * m.pace * .105;
    const double idle = std::sin(time * 2.4 + (a.handle.ref % 71) * .19) * .009;
    const auto idle_r = eye ? root.at(-.36, -.51 + idle, .79 - sway * .21) : root.at(-.43, 1.02, .09 - sway);
    const auto idle_l = eye ? root.at(.37, -.52 + idle, .75 + sway * .21) : root.at(.37, .86, .09 + sway);
    PartPose right = rigid(root, idle_r, eye ? .90 : 1., .23), left = rigid(root, idle_l, eye ? .90 : 1., .23);
    if (style == WeaponStyle::Blade) {
        if (attack.mode == AttackMode::Melee) {
            const auto feet = eye ? eye_feet.value_or(a.position) : root.origin;
            const auto frame = h.frame(root.origin);
            const double yaw = eye ? a.yaw : std::atan2(h.dot(root.axes.north, frame.east), h.dot(root.axes.north, frame.north));
            const double reach = attack.reach(a.values);
            const std::string_view visual = attack.melee_visual.empty() ? std::string_view{"core:rig_sword"} : attack.melee_visual;
            blade(result, root, feet, m.action.weapon, reach, yaw, m.crouch, visual, Bone::RightHand, right, eye,
                  idle, sway, m.action.guard);
            if (!unit.offhand_visual.empty())
                blade(result, root, feet, m.action.weapon, reach, yaw, m.crouch, unit.offhand_visual, Bone::LeftHand, left, eye, idle, sway);
        }
    } else if (style == WeaponStyle::Bow)
        bow(result, root, m.action, right, left, eye);
    else {
        std::optional<NativeStaff> staff;
        if (unit.staff_cast && !eye) {
            const auto frame = h.frame(root.origin);
            const double yaw = std::atan2(h.dot(root.axes.north, frame.east), h.dot(root.axes.north, frame.north));
            staff = observed_staff(h, root.origin, yaw, a, m.action, style == WeaponStyle::Staff);
        }
        focus(result, root, m.action, right, left, eye, style == WeaponStyle::Staff, staff ? &*staff : eye_staff);
    }
    if (unit.has(Capability::Shield)) {
        const auto shield = shield_at(root, a, m.action, time, eye, eye_feet);
        const std::string_view visual = unit.shield_visual.empty() ? std::string_view{"core:rig_shield"} : unit.shield_visual;
        add(result, visual, shield, Bone::LeftHand);
        const auto handle = shield.point(h, {-.016, -.014, -.116});
        left = {handle, carry(h, shield.position, handle, shield.frame), eye ? .90 : 1.};
    }

    // Staff crystals remain on their native launch socket. Shields can catch
    // blows even when lowered, so they always stay on their native plane.
    // Their free hands and body may still perform the accepted cast.
    if (!unit.staff_cast)
        gesture_equipment(result, root, right, Bone::RightHand, gesture.right, eye);
    if (!unit.has(Capability::Shield))
        gesture_equipment(result, root, left, Bone::LeftHand, gesture.left, eye);

    // Prepared attacks are visible on the equipment that will deliver them.
    // These small procedural accents observe the native state; they neither
    // alter the weapon pose nor outlive the simulation-owned expiry.
    const bool poisoned = a.primed_poison && time < a.primed_poison_until &&
                          (a.ability_gesture.kind != AbilityKind::WoundPoison ||
                           time >= a.ability_gesture.start);
    const bool charged_arrow = a.primed_arrow && time < a.primed_arrow_until &&
                               (a.ability_gesture.kind != AbilityKind::ConcussiveShot ||
                                time >= a.ability_gesture.start);
    const unsigned equipment_count = result.count;
    for (unsigned i = 0; i < equipment_count; ++i) {
        const auto &item = result.equipment[i];
        const bool blade = poisoned && style == WeaponStyle::Blade && item.segment &&
                           (item.mount == Bone::RightHand ||
                            (item.mount == Bone::LeftHand && !unit.has(Capability::Shield)));
        const bool arrow = charged_arrow && style == WeaponStyle::Bow && item.visual == "core:rig_arrow";
        if (!blade && !arrow)
            continue;
        const auto position = item.pose.point(h, {0, 0, blade ? .60 : .37});
        const auto frame = carry(h, item.pose.position, position, item.pose.frame);
        const double scale = item.pose.scale * (blade ? .65 : .25);
        add(result, "core:healing_wisp", {position, frame, scale}, item.mount);
        result.equipment[result.count - 1].tint = blade ? std::array<float, 3>{.23f, 1.f, .16f}
                                                         : std::array<float, 3>{1.f, .72f, .18f};
    }

    const auto &torso = rig[Bone::Torso];
    const RigFrame upper = eye ? root : RigFrame{h, torso.position, torso.frame};
    const std::array hands{right, left};
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto &hand = hands[i];
        auto shoulder = eye ? root.at(side * .49, -.73, .42) : upper.at(side * .307, .545, .008);
        double upper_length = eye ? .32 : .372, lower_length = eye ? .34 : .371;
        if (eye && style == WeaponStyle::Blade && active > 0) {
            // Follow the native grip through the shoulder instead of moving
            // the camera or introducing another weapon path.
            const auto &w = m.action.weapon;
            const double stroke = strike_progress(w);
            const double lead = std::sin(pi * stroke) * active;
            shoulder = root.at(side * (.49 - .035 * lead), -.73 + .075 * lead,
                               .42 + (i == static_cast<int>(w.left_hand) ? .08 * lead - .065 * strike_response(w) * active
                                                                       : -.02 * lead));
        }
        if (eye && style == WeaponStyle::Bow) {
            const double raise = m.action.bow_raise;
            shoulder = i == 1 ? root.at(.49, std::lerp(-.73, -.50, raise), std::lerp(.42, .30, raise))
                              : root.at(-.47, -.66, std::lerp(.42, .16, raise));
            if (i == 1) {
                upper_length = std::lerp(.32, .45, raise);
                lower_length = std::lerp(.34, .50, raise);
            }
        }
        if (!eye) {
            // The shoulder blade advances slightly on a far reach while the
            // hand stays fixed on the native blade or shield socket.
            const auto reach = h.log(shoulder, hand.position);
            const double distance = h.norm(reach);
            if (distance > .70)
                shoulder = h.exp(shoulder, reach * (std::min(.17, distance - .70) / distance));
        }
        const double outside = style == WeaponStyle::Bow && i == 0 ? .31 + .44 * m.action.bow_raise : .29;
        auto pole = eye && style == WeaponStyle::Bow && i == 1
                              ? upper.axes.east * .31 - upper.axes.up * .93 - upper.axes.north * .17
                              : upper.axes.east * (side * outside) - upper.axes.up * .66 - upper.axes.north * .76;
        if (!eye && style == WeaponStyle::Bow && i == 0) {
            const auto forward = h.transport(root.origin, upper.origin, root.axes.north);
            const auto draw_elbow = upper.axes.east * -.34 + upper.axes.up * .40 - forward * .92;
            pole = pole * (1 - m.action.bow_raise) + draw_elbow * m.action.bow_raise;
        }
        chain(rig, i == 0 ? right_arm : left_arm, upper, shoulder, hand, hand.position, pole,
              upper_length, lower_length);
    }
    return result;
}

SkeletonPose fallen_rig(const World &world, const ActorMeshPose &mesh, double *ground_lift) {
    const auto &h = world.terrain().space();
    const auto f = h.frame(mesh.position, mesh.yaw);
    const RigFrame stand{h, mesh.position, f};
    ActorMotion m;
    m.hips_yaw = mesh.yaw;
    m.compression = .025;
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        m.boots[i] = {stand.at(.177 * side, .014, .10 * side), mesh.yaw + .10 * side, .16};
    }
    SkeletonPose pose;
    legs(pose, stand, m, 0, 0);
    const auto waist = pose[Bone::Pelvis].position;
    const RigFrame trunk{h, waist, stand.at(waist)};
    pose[Bone::Torso] = rigid(trunk, waist, 1, .17);
    pose[Bone::Head] = rigid(trunk, trunk.at(0, .64, .065), 1, -.16);
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto hand = trunk.at(.63 * side, .16, .16 * side);
        chain(pose, i == 0 ? right_arm : left_arm, trunk, trunk.at(side * .31, .54, 0), rigid(trunk, hand),
              hand, trunk.axes.east * side - trunk.axes.up * .3, .37, .36);
    }
    const RigFrame laid{h, mesh.position, tilt(f, mesh.pitch)};
    const double scale = mesh.scale / 1.08;
    for (auto &bone : pose.parts) {
        const auto p = components(h, f, h.log(stand.origin, bone.position));
        const auto local = carry(h, bone.position, stand.origin, bone.frame);
        bone.position = laid.at(p[0] * scale, p[1] * scale, p[2] * scale);
        const h3::Frame changed{vector(laid.axes, components(h, f, local.east)), vector(laid.axes, components(h, f, local.up)),
                                vector(laid.axes, components(h, f, local.north))};
        bone.frame = carry(h, laid.origin, bone.position, changed);
        bone.scale *= scale;
    }
    const std::array probes{
        std::pair{Bone::Pelvis, LocalPoint{0, 0, .18}}, std::pair{Bone::Pelvis, LocalPoint{0, 0, -.18}},
        std::pair{Bone::Torso, LocalPoint{0, .35, .22}}, std::pair{Bone::Torso, LocalPoint{0, .34, -.20}},
        std::pair{Bone::Head, LocalPoint{0, .16, .18}}, std::pair{Bone::Head, LocalPoint{0, .16, -.19}},
        std::pair{Bone::RightHand, LocalPoint{0, -.06, .04}}, std::pair{Bone::LeftHand, LocalPoint{0, -.06, .04}},
        std::pair{Bone::RightBoot, LocalPoint{0, 0, .20}}, std::pair{Bone::LeftBoot, LocalPoint{0, 0, .20}},
    };
    const double sink = (1 - scale) * 4;
    const double floor = h.height(mesh.position) + sink;
    const bool terrain = std::abs(floor - world.terrain().height(mesh.position)) < .30;
    double rise = 0;
    for (const auto &[bone, local] : probes) {
        const auto p = pose[bone].point(h, local);
        const auto below = h.lift(h.ground(p), floor);
        const double height = terrain ? world.terrain().height(p) : h.height(world.acoustic_footing(below).point);
        rise = std::max(rise, height - h.height(p) + .040 - sink);
    }
    rise = std::min(.83, rise) * pose_ease(std::abs(mesh.pitch) / .64);
    for (auto &bone : pose.parts) {
        const auto p = h.exp(bone.position, h.up(bone.position) * rise);
        bone.frame = carry(h, bone.position, p, bone.frame);
        bone.position = p;
    }
    if (ground_lift)
        *ground_lift = rise;
    return pose;
}

SkeletonPose ragdoll_rig(const h3::Space &h, const Corpse &corpse, double alpha) {
    const auto points = ragdoll_points(h, corpse, alpha);
    constexpr auto bone = [](RagdollBone id) { return 1U << bone_index(id); };
    constexpr unsigned used = bone(RagdollBone::Torso) | bone(RagdollBone::Head) |
                              bone(RagdollBone::RightShin) | bone(RagdollBone::LeftShin);
    const auto native = ragdoll_pose(h, points, corpse.yaw, used);
    const auto native_bone = [&](RagdollBone bone) -> const PartPose & { return native[bone_index(bone)]; };
    const auto &chest = native_bone(RagdollBone::Torso);
    const RigFrame root{h, chest.position, chest.frame};
    const auto joint = [&](Ragdoll::Joint id) { return points[id]; };
    SkeletonPose art;
    const auto waist = root.at(0, -.054, 0);
    art[Bone::Pelvis] = art[Bone::Torso] = rigid(root, waist);
    const auto &head = native_bone(RagdollBone::Head);
    const auto shoulder_center = h.interpolate(joint(Ragdoll::RightShoulder), joint(Ragdoll::LeftShoulder), .5);
    const auto neck_direction = h.log(shoulder_center, head.position);
    const auto neck = h.exp(shoulder_center, h.unit(neck_direction) * .063);
    art[Bone::Head] = {neck, carry(h, head.position, neck, head.frame)};
    constexpr std::array hips{Ragdoll::RightHip, Ragdoll::LeftHip}, knees{Ragdoll::RightKnee, Ragdoll::LeftKnee},
                         ankles{Ragdoll::RightFoot, Ragdoll::LeftFoot};
    constexpr std::array shoulders{Ragdoll::RightShoulder, Ragdoll::LeftShoulder},
                         elbows{Ragdoll::RightElbow, Ragdoll::LeftElbow}, hands{Ragdoll::RightHand, Ragdoll::LeftHand};
    constexpr std::array shins{RagdollBone::RightShin, RagdollBone::LeftShin};
    const auto segment = [&](h3::Vec a, h3::Vec b) {
        if (const auto part = segment_pose(root, a, b))
            return *part;
        return PartPose{a, root.at(a), .018};
    };
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto &leg = i == 0 ? right_leg : left_leg;
        const auto &arm = i == 0 ? right_arm : left_arm;
        const auto hip = joint(hips[i]), knee = joint(knees[i]), ankle = joint(ankles[i]);
        const auto shoulder = joint(shoulders[i]), elbow = joint(elbows[i]), wrist = joint(hands[i]);
        const auto inset_hip = h.exp(hip, root.at(hip).east * (-side * .039));
        const auto inset_shoulder = h.exp(shoulder, root.at(shoulder).east * (-side * .092));
        art[leg[0]] = segment(inset_hip, knee);
        art[leg[1]] = segment(knee, ankle);
        const auto boot_axes = carry(h, knee, ankle, native_bone(shins[i]).frame);
        const auto sole = h.exp(ankle, boot_axes.up * -.108 + boot_axes.north * .044);
        art[leg[2]] = {sole, carry(h, ankle, sole, boot_axes)};
        art[arm[0]] = segment(inset_shoulder, elbow);
        art[arm[1]] = segment(elbow, wrist);
        art[arm[2]] = {wrist, carry(h, elbow, wrist, art[arm[1]].frame)};
    }
    return art;
}

SkeletonPose blend_skeleton(const h3::Space &h, const SkeletonPose &from, const SkeletonPose &to, double amount) {
    if (amount <= 0)
        return from;
    if (amount >= 1)
        return to;
    SkeletonPose mixed;
    for (std::size_t i = 0; i < mixed.parts.size(); ++i)
        mixed.parts[i] = blend_part(h, from.parts[i], to.parts[i], amount);
    return mixed;
}

JointMount bind_joint_mount(const h3::Space &h, const SkeletonPose &rig, const HeldPiece &piece) {
    const auto &bone = rig[piece.mount];
    auto local = bone.coordinates(h, piece.pose.position);
    if (segmented(piece.mount)) {
        local[0] *= bone.scale;
        local[1] *= bone.scale;
    }
    const auto basis = carry(h, piece.pose.position, bone.position, piece.pose.frame);
    return {piece.mount, local, {components(h, bone.frame, basis.east), components(h, bone.frame, basis.up),
                                components(h, bone.frame, basis.north)}, piece.pose.scale};
}

PartPose joint_mount_pose(const h3::Space &h, const SkeletonPose &rig, const JointMount &mount) {
    const auto &bone = rig[mount.bone];
    const auto p = socket(h, rig, mount.bone, mount.offset);
    const h3::Frame axes{vector(bone.frame, mount.basis[0]), vector(bone.frame, mount.basis[1]),
                        vector(bone.frame, mount.basis[2])};
    return {p, carry(h, bone.position, p, axes), mount.scale};
}

std::optional<JointArrow> bind_joint_arrow(ArrowPart part, LocalPoint tip, LocalPoint tail) {
    Bone joint = Bone::Torso;
    if (part == ArrowPart::RightArm || part == ArrowPart::LeftArm) {
        const auto &arm = part == ArrowPart::RightArm ? right_arm : left_arm;
        const bool upper = tip[2] < .53;
        joint = arm[upper ? 0 : 1];
        const double from = upper ? 0. : .53, length = upper ? .53 : .47;
        for (auto *p : {&tip, &tail})
            *p = {(*p)[0] * .53, (*p)[1] * .53, ((*p)[2] - from) / length};
    } else if (part == ArrowPart::LegOne || part == ArrowPart::LegTwo) {
        const auto &leg = part == ArrowPart::LegOne ? right_leg : left_leg;
        const double old_x = part == ArrowPart::LegOne ? -.22 : .22;
        const int segment = tip[1] < .22 ? 2 : tip[1] < .50 ? 1 : 0;
        joint = leg[segment];
        for (auto *p : {&tip, &tail}) {
            const double x = ((*p)[0] - old_x) * .77;
            const double y = (*p)[1] * 1.08;
            const double z = (*p)[2] * .86;
            *p = segment == 2 ? LocalPoint{x, y * .66, z} : LocalPoint{x, z, ((segment == 0 ? .995 : .55) - y) / .45};
        }
    } else if (part == ArrowPart::Body || part == ArrowPart::MeshArm) {
        joint = tip[1] > 1.51 ? Bone::Head : tip[1] < 1.0 ? Bone::Pelvis : Bone::Torso;
        const double y = joint == Bone::Head ? 1.60 : .945;
        for (auto *p : {&tip, &tail})
            *p = {(*p)[0] * .95, (*p)[1] * 1.08 - y, (*p)[2] * .96};
    } else
        return {};
    return JointArrow{joint, tip, tail};
}

ProjectilePose joint_arrow_pose(const h3::Space &h, const SkeletonPose &rig, const JointArrow &arrow) {
    const auto tip = socket(h, rig, arrow.bone, arrow.tip), tail = socket(h, rig, arrow.bone, arrow.tail);
    return {tip, h.unit(h.log(tip, tail) * -1)};
}
} // namespace curved
