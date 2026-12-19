#include "view/actor_motion.hpp"
#include "content/combat_content.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <numbers>

namespace curved {
namespace {
constexpr double pi = std::numbers::pi;
constexpr double tick = limits::step;
constexpr double wheel_radius = .49;

double turn(double from, double to) {
    return std::remainder(to - from, 2 * pi);
}

double yaw_between(const h3::Space &h, const BootPose &a, const BootPose &b, h3::Vec at, double t) {
    const double from = h.transport_yaw(a.sole, at, a.yaw);
    const double to = h.transport_yaw(b.sole, at, b.yaw);
    return from + turn(from, to) * t;
}

std::optional<AcousticFooting> stride_footing(const World &world, h3::Vec root, h3::Vec desired) {
    const auto &h = world.terrain().space();
    // Continue the body's actual support through the stride footprint. A
    // lower slab can be closer to the raw probe where it overlaps a ramp.
    if (const auto anchor = world.authored_footing(root))
        for (const auto &sample : structure_support_samples(*anchor->object, h, desired))
            if (sample.surface == anchor->surface)
                return AcousticFooting{sample.point, anchor->material, anchor->object, sample.normal, sample.surface};
    return world.authored_footing(desired);
}

BootPose structure_boot(const h3::Space &h, const AcousticFooting &support, double heading) {
    const auto frame = h.frame(support.point, heading);
    const double up = h.dot(support.normal, frame.up), north = h.dot(support.normal, frame.north);
    const double pitch = std::atan2(north, up);
    const double bank = std::atan2(-h.dot(support.normal, frame.east), std::hypot(up, north));
    return {h.exp(support.point, frame.up * .018), heading,
            std::clamp(pitch, -.66, .66), std::clamp(bank, -.66, .66)};
}

BootPose stance(const World &world, h3::Vec root, double yaw, int foot, h3::Vec lead = {}) {
    const auto &h = world.terrain().space();
    const auto axes = h.frame(root, yaw);
    const double side = foot == 0 ? -1. : 1.;
    const auto desired = h.exp(root, axes.east * (.177 * side) + axes.north * (.065 * side) + lead);
    if (const auto support = stride_footing(world, root, desired))
        return structure_boot(h, *support, h.transport_yaw(root, support->point, yaw + side * .087));
    const auto &terrain = world.terrain();
    const bool ground = !terrain.ground_hole(desired);
    const bool terrain_stance = ground && std::abs(terrain.height(root) - h.height(root)) < .19;
    const double height = h.height(desired), surface = terrain.height(desired);
    const auto sole = ground && (terrain_stance || std::abs(surface - height) <= .32)
                          ? h.lift(h.ground(desired), surface) : desired;
    const double heading = h.transport_yaw(root, sole, yaw + side * .087);
    double pitch = 0, bank = 0;
    if (terrain_stance) {
        const auto at = [&](double x, double z) { return terrain.height(h.offset(sole, x, 0, z, heading)); };
        pitch = -std::atan2(at(0, .16) - at(0, -.10), .26);
        bank = std::atan2(at(.085, .03) - at(-.085, .03), .17);
    }
    return {h.lift(h.ground(sole), h.height(sole) + .018), heading,
            std::clamp(pitch, -.66, .66), std::clamp(bank, -.66, .66)};
}

double soften(double a, double b, double seconds) {
    return std::lerp(a, b, 1 - std::exp(-tick / seconds));
}

double swing_progress(double t) {
    if (t < .25)
        return t * t / .375;
    if (t > .75)
        return 1 - (1 - t) * (1 - t) / .375;
    return (t - .125) / .75;
}

double siege_recoil(double age) {
    if (age <= .13)
        return .71 * pose_ease(age / .13);
    return std::lerp(.71, -1.24, pose_ease((age - .13) / (siege_recovery_time - .13)));
}

std::array<double, 4> suspension(const World &world, const Actor &a) {
    const auto &h = world.terrain().space();
    std::array<double, 4> height{};
    const bool terrain = std::abs(world.terrain().height(a.position) - h.height(a.position)) < .18;
    for (int i = 0; i < 4; ++i) {
        const auto sample = h.offset(a.position, i < 2 ? -1.06 : 1.06, 0, i % 2 == 0 ? -.91 : .91, a.yaw);
        // An axle can be on a deck while the chassis is still on the bank.
        const auto footing = world.acoustic_footing(sample);
        const double surface = terrain && !footing.object && !world.terrain().ground_hole(sample)
                                   ? world.terrain().height(sample) : h.height(footing.point);
        height[i] = std::clamp(surface - h.height(sample), -.32, .39);
    }
    return height;
}
} // namespace

double pose_ease(double x) {
    x = std::clamp(x, 0., 1.);
    return x * x * (3 - 2 * x);
}

void ActorTrack::reset(const World &world, const Actor &a, WeaponStyle style) {
    *this = {};
    current_.hips_yaw = a.yaw;
    current_.walk = a.walk;
    current_.crouch = a.sneaking ? 1. : 0.;
    if (style == WeaponStyle::Siege) {
        for (auto &boot : current_.boots)
            boot = {a.position, a.yaw, 0};
        const double phase = a.walk / (2.2 * wheel_radius);
        current_.wheel = {phase, phase};
        current_.suspension = suspension(world, a);
    } else if (a.airborne) {
        const auto &h = world.terrain().space();
        for (int i = 0; i < 2; ++i) {
            const double side = i == 0 ? -1. : 1.;
            takeoff_[i] = {.177 * side, .025, .065 * side};
            current_.boots[i] = {h.offset(a.position, takeoff_[i][0], .025, takeoff_[i][2], a.yaw), a.yaw, 0};
        }
        airborne_ = true;
        air_age_ = .12;
    } else {
        for (int i = 0; i < 2; ++i)
            current_.boots[i] = stance(world, a.position, a.yaw, i);
    }
    action(world, a, style);
    previous_ = current_;
}

void ActorTrack::ground(const World &world, const Actor &a, h3::Vec velocity, double speed) {
    const auto &h = world.terrain().space();
    const bool walking = speed > .19;
    const bool starting = walking && previous_.pace < .072;
    const auto direction = walking ? velocity * (1 / speed) : h3::Vec{};
    // A pivot or a settling step yields to the first actual stride. Otherwise
    // the new root can travel a full step while both boots are still behind it.
    if (walking && swing_ && !swing_->traveling) {
        next_ = swing_->foot;
        swing_.reset();
    }
    if (swing_) {
        auto &step = *swing_;
        const double remaining = step.duration - step.age;
        const auto to = h.log(a.position, step.to.sole);
        if (!step.adjusted && step.traveling && remaining >= 2 * tick - 1e-6) {
            const double forward = h.dot(to, direction);
            const bool changed = walking && forward < speed * remaining - .16;
            const bool stopping = !walking && h.norm(to) > .32;
            if (changed || stopping) {
                const double duration = changed ? std::min(remaining, speed > 4.5 ? 3 * tick : 4 * tick) : .20;
                const auto lead = changed ? direction * (speed * duration * 1.38) : h3::Vec{};
                step = {current_.boots[step.foot], stance(world, a.position, current_.hips_yaw, step.foot, lead),
                        0, duration, step.lift * .66, step.foot, walking, true};
            }
        }
        step.age += tick;
        const double t = charge_fraction(step.age, step.duration);
        const double weight = swing_progress(t);
        const auto path = h.interpolate(step.from.sole, step.to.sole, weight);
        const double lift = step.lift * std::pow(std::sin(pi * t), 1.55);
        const auto &terrain = world.terrain();
        double surface = terrain.height(path);
        const bool low_support = !terrain.ground_hole(path) &&
                                 std::abs(terrain.height(a.position) - h.height(a.position)) < .19;
        const auto probe = h.lift(h.ground(path), h.height(a.position));
        const auto floor = stride_footing(world, a.position, probe);
        if (floor)
            surface = h.height(floor->point);
        const double y = h.height(path) + lift;
        const double sole = low_support || floor ? std::max(y, surface + .018 + lift * .40) : y;
        const auto lifted = h.lift(h.ground(path), sole);
        current_.boots[step.foot] = {
            lifted, yaw_between(h, step.from, step.to, path, weight),
            std::lerp(step.from.pitch, step.to.pitch, weight) + .20 * std::sin(2 * pi * t),
            std::lerp(step.from.bank, step.to.bank, weight)};
        if (t >= 1) {
            if (floor)
                current_.boots[step.foot] = structure_boot(h, *floor, step.to.yaw);
            swing_.reset();
        }
    }
    if (swing_)
        return;

    const double yaw = current_.hips_yaw;
    const auto axes = h.frame(a.position, yaw);
    std::array<double, 2> error{};
    std::array<double, 2> ahead{};
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto &foot = current_.boots[i];
        const auto delta = h.log(a.position, foot.sole);
        const double x = h.dot(delta, axes.east) - .177 * side;
        const double y = h.dot(delta, axes.up);
        const double z = h.dot(delta, axes.north) - .065 * side;
        const double foot_yaw = h.transport_yaw(foot.sole, a.position, foot.yaw);
        error[i] = std::hypot(x, z) + .28 * std::abs(y) + .20 * std::abs(turn(foot_yaw, yaw + .087 * side));
        ahead[i] = h.dot(delta, direction);
    }
    if (!walking && std::max(error[0], error[1]) < .147)
        return;
    const int foot = walking ? (ahead[next_] > ahead[1 - next_] + .21 ? 1 - next_ : next_)
                             : (error[1] > error[0] ? 1 : 0);
    const int steps = walking ? std::clamp(static_cast<int>((starting ? .54 : .64) / (speed * tick)), 4, 8) : 6;
    const double duration = steps * tick;
    const double stride = std::min(speed * duration, .81);
    const auto lead = walking ? velocity * (stride * 1.38 / speed) : h3::Vec{};
    const auto goal = stance(world, a.position, yaw, foot, lead);
    const double lift = walking ? std::clamp(.075 + speed * .024, .095, .22) : .082;
    swing_ = Swing{current_.boots[foot], goal, 0, duration, lift, foot, walking};
    next_ = 1 - foot;
}

void ActorTrack::air(const World &world, const Actor &a, h3::Vec before) {
    const auto &h = world.terrain().space();
    const auto axes = h.frame(a.position, current_.hips_yaw);
    if (!airborne_) {
        const auto from = h.frame(before, previous_.hips_yaw);
        for (int i = 0; i < 2; ++i) {
            const auto delta = h.log(before, current_.boots[i].sole);
            takeoff_[i] = {h.dot(delta, from.east), std::max(.013, h.dot(delta, from.up)), h.dot(delta, from.north)};
        }
        air_age_ = 0;
        swing_.reset();
    }
    air_age_ += tick;
    // Extend the legs into the same stance used at the next support. The last
    // metres of a long fall still use the native root and vertical speed.
    const double launch = pose_ease(air_age_ / .145);
    const auto below = h.offset(a.position, 0, -.29, 0);
    const auto support = world.acoustic_footing(below);
    const double height = h.height(a.position) - (support.object ? h.height(support.point) : world.terrain().height(a.position));
    const double tuck = a.vertical_speed >= 0 ? 1. : pose_ease(height / .64);
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? -1. : 1.;
        const auto &start = takeoff_[i];
        const double x = std::lerp(start[0], .177 * side, launch);
        const double y = std::lerp(start[1], .013 + (i == 0 ? .27 : .15) * tuck, launch);
        const double z = std::lerp(std::clamp(start[2], -.43, .43), side * .065 + (i == 0 ? .23 : -.22) * tuck, launch);
        const auto sole = h.exp(a.position, axes.east * x + axes.up * y + axes.north * z);
        const double heading = current_.hips_yaw + side * .087;
        current_.boots[i] = {sole, h.transport_yaw(a.position, sole, heading), .27 * tuck * launch};
    }
}

void ActorTrack::action(const World &world, const Actor &a, WeaponStyle style) {
    auto &out = current_.action;
    const auto phase = a.weapon.phase;
    const auto prior = out.weapon.phase;
    const double elapsed = a.weapon.elapsed;
    out.guard = a.guard_raise;
    out.weapon = a.weapon;
    out.gesture = a.ability_gesture;
    out.visuals = world.catalog().visuals_content.get();
    out.gesture_time = world.time();
    if (style == WeaponStyle::Bow) {
        out.arrow = phase == WeaponPhase::Draw && elapsed >= .085;
        if (phase == WeaponPhase::Draw) {
            out.bow_raise = bow_raise_ = pose_ease(elapsed / bow_min_draw);
            out.bow_seat = bow_seat_ = pose_ease(elapsed / .12);
            out.bow_pull = bow_pull_ = pose_ease((elapsed - .075) / (bow_draw_time - .075));
            out.bow_hand_pull = bow_pull_;
            relax_ = 0;
        } else {
            if (prior == WeaponPhase::Draw)
                released_ = phase == WeaponPhase::Recover;
            else
                relax_ += tick;
            const double ease_down = 1 - pose_ease(relax_ / (released_ ? .31 : .24));
            out.bow_raise = bow_raise_ * ease_down;
            out.bow_seat = bow_seat_ * (released_ ? 1 - pose_ease((relax_ - .063) / .21) : ease_down);
            // The nock springs forward after the actual projectile is released.
            const double string = released_ ? std::exp(-relax_ * 27) * std::cos(relax_ * 76) : ease_down;
            out.bow_pull = bow_pull_ * string;
            out.bow_hand_pull = released_ ? bow_pull_ + .13 * pose_ease(relax_ / .073) : bow_pull_ * ease_down;
        }
    } else if (style == WeaponStyle::Staff || style == WeaponStyle::Focus) {
        const auto &attack = world.catalog().attacks.at(world.catalog().units.at(a.base).attack);
        const double flash = charge_fraction(a.attack_flash, .30);
        out.orb = phase == WeaponPhase::Charge;
        out.charge = out.orb ? magic_power(a, attack, elapsed) : 0;
        const double cast = out.orb ? pose_ease(elapsed / .17) * (.62 + .38 * out.charge)
                                    : std::sin(flash * pi * .83);
        out.cast = soften(out.cast, cast, cast > out.cast ? .030 : .072);
        out.ground_cast = 0;
        if (style == WeaponStyle::Focus) {
            const auto &runes = world.runes();
            const auto rune = std::find_if(runes.begin(), runes.end(), [&](const auto &mark) {
                return mark.caster == a.handle.ref;
            });
            if (rune != runes.end()) {
                const double age = world.time() - (rune->expires_at - combat_number(world.catalog(),"rune.lifetime",75.));
                out.ground_cast = pose_ease(age / .075) * (1 - pose_ease((age - .09) / .30));
                out.ground_target = rune->site.position;
            }
        }
    } else if (style == WeaponStyle::Siege) {
        out.stone = phase == WeaponPhase::Load;
        if (out.stone) {
            const double wind = pose_ease(elapsed / siege_load_time);
            out.arm_angle = std::lerp(-1.24, 0., wind);
            out.winch = -4 * pi * wind;
            out.stone_seat = pose_ease(elapsed / .28);
            siege_angle_ = out.arm_angle;
            siege_winch_ = out.winch;
            siege_stone_ = out.stone_seat;
            relax_ = 0;
        } else if (phase == WeaponPhase::Recover) {
            out.arm_angle = siege_recoil(elapsed);
            out.winch = -.28 * std::sin(pi * pose_ease(elapsed / siege_recovery_time));
            siege_angle_ = out.arm_angle;
            siege_winch_ = out.winch;
            siege_stone_ = 0;
        } else {
            relax_ += tick;
            const double settle = pose_ease(relax_ / .33);
            out.arm_angle = std::lerp(siege_angle_, -1.24, settle);
            out.winch = std::lerp(siege_winch_, 0., settle);
            out.stone_seat = siege_stone_ * (1 - settle);
            // A cancelled stone returns to the rear tray. A launched one is
            // owned by the native projectile from the moment of release.
            if (prior == WeaponPhase::Recover)
                siege_stone_ = out.stone_seat = 0;
            out.stone = out.stone_seat > .0001;
        }
    }
}

void ActorTrack::advance(const World &world, const Actor &a, WeaponStyle style, h3::Vec before) {
    previous_ = current_;
    const auto &h = world.terrain().space();
    const auto up = h.up(a.position);
    auto velocity = h.log(a.position, before) * (-1 / tick);
    velocity = velocity - up * h.dot(velocity, up);
    const double speed = h.norm(velocity);
    const double heading = h.transport_yaw(before, a.position, previous_.hips_yaw);
    current_.hips_yaw = heading + std::clamp(turn(heading, a.yaw), -.25, .25);
    current_.walk = a.walk;
    const auto axes = h.frame(a.position, current_.hips_yaw);
    current_.lean = soften(previous_.lean, std::clamp(h.dot(velocity, axes.north) * .036, -.13, .21), .10);
    current_.bank = soften(previous_.bank, std::clamp(h.dot(velocity, axes.east) * .030, -.14, .14), .12);
    current_.pace = soften(previous_.pace, std::min(speed / 5.8, 1.), .09);
    current_.crouch = soften(previous_.crouch, a.sneaking ? 1. : 0., .085);
    if (style == WeaponStyle::Siege) {
        const double advance = h.dot(velocity, h.frame(a.position, a.yaw).north) * tick;
        const double differential = turn(heading, current_.hips_yaw) * .91;
        current_.wheel[0] += (advance + differential) / wheel_radius;
        current_.wheel[1] += (advance - differential) / wheel_radius;
        const auto height = suspension(world, a);
        for (int i = 0; i < 4; ++i)
            current_.suspension[i] = soften(previous_.suspension[i], height[i], .035);
        for (auto &boot : current_.boots)
            boot = {a.position, a.yaw, 0};
    } else if (a.airborne) {
        air(world, a, before);
        land_age_ = 1;
    } else if (airborne_) {
        for (int i = 0; i < 2; ++i)
            current_.boots[i] = stance(world, a.position, current_.hips_yaw, i);
        land_age_ = 0;
        land_depth_ = std::clamp(h.dist(before, a.position) * .55, .08, .18);
    } else {
        land_age_ += tick;
        ground(world, a, velocity, speed);
    }
    airborne_ = a.airborne;
    const double cushion = land_age_ < .29 ? land_depth_ * std::sin(pi * pose_ease(land_age_ / .29)) : 0;
    const double settle = a.airborne ? .025 * pose_ease(air_age_ / .15) : .043 * current_.pace;
    current_.compression = soften(previous_.compression, cushion + settle, .046);
    action(world, a, style);
}

ActorMotion ActorTrack::sample(const h3::Space &h, h3::Vec before, h3::Vec after, h3::Vec root, double alpha) const {
    if (alpha >= 1)
        return current_;
    if (alpha <= 0)
        return previous_;
    ActorMotion pose = current_;
    const auto blend = [&](double a, double b) { return std::lerp(a, b, alpha); };
    for (int i = 0; i < 2; ++i) {
        const auto &a = previous_.boots[i], &b = current_.boots[i];
        if (a.sole.t == b.sole.t && a.sole.x == b.sole.x && a.sole.y == b.sole.y && a.sole.z == b.sole.z)
            pose.boots[i] = a;
        else {
            const auto p = h.interpolate(a.sole, b.sole, alpha);
            pose.boots[i] = {p, yaw_between(h, a, b, p, alpha), blend(a.pitch, b.pitch), blend(a.bank, b.bank)};
        }
        pose.wheel[i] = blend(previous_.wheel[i], current_.wheel[i]);
    }
    const double from = h.transport_yaw(before, root, previous_.hips_yaw);
    const double to = h.transport_yaw(after, root, current_.hips_yaw);
    pose.hips_yaw = from + turn(from, to) * alpha;
    pose.lean = blend(previous_.lean, pose.lean);
    pose.bank = blend(previous_.bank, pose.bank);
    pose.pace = blend(previous_.pace, pose.pace);
    pose.walk = blend(previous_.walk, pose.walk);
    pose.compression = blend(previous_.compression, pose.compression);
    pose.crouch = blend(previous_.crouch, pose.crouch);
    for (int i = 0; i < 4; ++i)
        pose.suspension[i] = blend(previous_.suspension[i], pose.suspension[i]);
    auto &a = pose.action;
    const auto &p = previous_.action;
    a.gesture_time = blend(p.gesture_time, a.gesture_time);
    // A cast published at the end of this step must not appear in the prior
    // interpolated snapshot. Preserve the prior gesture until its start.
    if (a.gesture.start > a.gesture_time)
        a.gesture = p.gesture;
    a.guard = blend(p.guard, a.guard);
    a.bow_raise = blend(p.bow_raise, a.bow_raise);
    a.bow_seat = blend(p.bow_seat, a.bow_seat);
    a.bow_pull = blend(p.bow_pull, a.bow_pull);
    a.bow_hand_pull = blend(p.bow_hand_pull, a.bow_hand_pull);
    a.cast = blend(p.cast, a.cast);
    a.charge = blend(p.charge, a.charge);
    a.ground_cast = blend(p.ground_cast, a.ground_cast);
    if (a.ground_cast > 0 && current_.action.ground_cast == 0)
        a.ground_target = p.ground_target;
    a.arm_angle = blend(p.arm_angle, a.arm_angle);
    a.winch = p.winch + turn(p.winch, a.winch) * alpha;
    a.stone_seat = blend(p.stone_seat, a.stone_seat);
    a.arrow = p.arrow;
    a.orb = p.orb;
    a.stone = p.stone;
    if (a.weapon.phase == p.weapon.phase) {
        if (a.weapon.phase != WeaponPhase::Idle) {
            const double first = h.transport_yaw(before, root, p.weapon.yaw);
            const double last = h.transport_yaw(after, root, a.weapon.yaw);
            a.weapon.yaw = first + turn(first, last) * alpha;
            a.weapon.pitch = blend(p.weapon.pitch, a.weapon.pitch);
            a.weapon.elapsed = blend(p.weapon.elapsed, a.weapon.elapsed);
        }
    } else {
        a.weapon = p.weapon;
        a.weapon.elapsed += tick * alpha;
        if (a.weapon.phase != WeaponPhase::Idle)
            a.weapon.yaw = h.transport_yaw(before, root, a.weapon.yaw);
    }
    return pose;
}

ActorMotion actor_motion_now(const World &world, const Actor &actor, WeaponStyle style) {
    ActorTrack track;
    track.reset(world, actor, style);
    return track.sample(world.terrain().space(), actor.position, actor.position, actor.position, 1);
}
} // namespace curved
