#pragma once
#include "sim/animals.hpp"
#include "sim/ragdoll.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
struct AnimalDeathPose {
    h3::Vec point;
    h3::Frame frame;
    double fold, pitch, scale;
};

inline AnimalDeathPose animal_death_pose(const h3::Space &space, const Corpse &corpse, AnimalMotion motion, double age) {
    const auto ground = corpse.animal_ground.value_or(corpse.position);
    const double fall = std::max(0., space.height(corpse.position) - space.height(ground));
    const double fall_seconds = std::sqrt(2 * fall / limits::body_gravity);
    const double drop = fall > .01 ? std::min(1., age * age / (fall_seconds * fall_seconds)) : 1.;
    const auto ease = [](double t) {
        t = std::clamp(t, 0., 1.);
        return t * t * (3 - 2 * t);
    };
    const double side = corpse.ref % 2 ? 1. : -1.;
    const double fade = ease((corpse.life - age) / 1.15);
    const auto base = space.interpolate(corpse.position, ground, drop);
    double fold = 0, pitch = 0, roll = 0, lift = 0;
    switch (motion) {
    case AnimalMotion::Graze: {
        fold = ease(age / .68);
        roll = side * 1.48 * ease((age - .14) / .68);
        pitch = .22 * (ease(age / .26) - ease((age - .31) / .48));
        lift = 1.24 * (1 - std::cos(roll)) - .76 * fold;
        break;
    }
    case AnimalMotion::Crawl:
        fold = ease(age / .42);
        roll = side * .28 * fold;
        pitch = -.16 * fold;
        break;
    case AnimalMotion::Fly: {
        const double spin = ease(age / std::max(.28, fall_seconds));
        fold = ease(age / .26);
        roll = side * (2 * std::numbers::pi + .65) * spin;
        pitch = -.72 * std::sin(spin * std::numbers::pi);
        lift = .13 * spin;
        break;
    }
    }
    if (motion == AnimalMotion::Graze)
        lift = std::max(lift, -.36);
    const auto point = space.offset(base, 0, lift - (1 - fade) * (motion == AnimalMotion::Graze ? .74 : .24), 0);
    const auto yaw = space.transport_yaw(corpse.position, point, corpse.yaw);
    auto frame = space.frame(point, yaw);
    const auto east = frame.east, up = frame.up;
    frame.east = east * std::cos(roll) + up * std::sin(roll);
    frame.up = up * std::cos(roll) - east * std::sin(roll);
    return {point, frame, fold, pitch, std::lerp(.74, 1., fade)};
}
} // namespace curved
