#pragma once
#include "content/catalog.hpp"
#include "sim/entities.hpp"
#include <numbers>
#include <numeric>

namespace curved {
// Shared physical trajectory metadata, independent of controller policy.
double ballistic_gravity(const AttackDef &attack);
enum class WeaponStyle { Blade, Bow, Siege, Staff, Focus };
inline WeaponStyle weapon_style(const UnitDef &unit, const AttackDef &attack) {
    if (attack.mode == AttackMode::Melee || attack.mode == AttackMode::None)
        return WeaponStyle::Blade;
    if (attack.mode == AttackMode::Heal)
        return WeaponStyle::Staff;
    if (unit.has(Capability::Siege))
        return WeaponStyle::Siege;
    return attack.magical ? WeaponStyle::Focus : WeaponStyle::Bow;
}
inline constexpr double sword_windup = .16, sword_follow = .36, sword_cycle = .64;
inline constexpr double thrust_windup = .21, thrust_follow = .37;
inline constexpr double bow_draw_time = .40, bow_min_draw = .17, bow_recovery_time = .20;
inline constexpr double siege_load_time = .52, siege_recovery_time = .58;
inline double weapon_recovery(const UnitDef &unit, const AttackDef &attack) {
    const auto style = weapon_style(unit, attack);
    return style == WeaponStyle::Bow ? bow_recovery_time : style == WeaponStyle::Siege ? siege_recovery_time : .24;
}
inline constexpr double magic_charge_time = .90, magic_charge_cost = .75, magic_charge_damage = .85;
inline constexpr double guard_impact_time = .19, hurt_recoil_time = .24;
inline constexpr double actor_turn_speed = 270. * std::numbers::pi / 180.;
inline constexpr double shield_turn_speed = 165. * std::numbers::pi / 180.;
inline constexpr double pulse_radius = 3.4;
inline constexpr double projectile_aim_height = 1.15;
inline constexpr double character_eye_height = 1.65;
inline double blade_windup(const WeaponAction &action) {
    return action.overhead ? .31 : action.thrust ? thrust_windup : sword_windup;
}
inline double blade_follow(const WeaponAction &action) {
    return action.overhead ? .49 : action.thrust ? thrust_follow : sword_follow;
}
inline double blade_crossing(const WeaponAction &action) {
    return action.thrust ? blade_follow(action) : std::midpoint(blade_windup(action), blade_follow(action));
}
inline double charge_fraction(double elapsed, double duration) { return std::clamp(elapsed / duration, 0., 1.); }
inline double magic_power(const Actor &actor, const AttackDef &attack, double elapsed) {
    const double charge = charge_fraction(elapsed - attack.minimum_charge, magic_charge_time - attack.minimum_charge);
    if (actor.god || attack.mana_cost <= 0)
        return charge;
    return std::clamp((actor.values.mana() / attack.mana_cost - 1) / magic_charge_cost, 0., charge);
}

struct LocalBlade {
    double x, y, z, dx, dy, dz;
};
inline constexpr LocalBlade blade_rest{-.55, 1.11, .37, -.12, .96, .23};
struct NativeBlade {
    h3::Vec grip, tip;
};
inline constexpr double shield_half_width = .378, shield_half_height = .487, shield_half_depth = .064;
struct NativeShield {
    h3::Vec center;
    h3::Frame frame;
    double upper = shield_half_height, lower = shield_half_height;
};
struct NativeStaff {
    h3::Vec grip, tip;
    h3::Frame frame;
};
inline constexpr double focus_crystal_height = .61, focus_crystal_forward = .026;
inline constexpr double staff_crystal_height = .743;
bool has_staff_action(const WeaponAction &action);
double staff_pitch(const Actor &actor, const WeaponAction &action);
NativeStaff staff_cast_pose(const h3::Space &space, h3::Vec feet, double yaw, double pitch, bool healing);
double sword_length(double reach);
NativeBlade native_blade(const h3::Space &space, h3::Vec feet, double yaw, double pitch, double elapsed,
                         const WeaponAction &action, double reach, bool left = false, double crouch = 0.);
NativeShield native_shield(const h3::Space &space, h3::Vec feet, double yaw, double raised);
std::optional<double> shield_contact(const h3::Space &space, const NativeShield &shield,
                                     h3::Vec from, h3::Vec to, double radius);
} // namespace curved
