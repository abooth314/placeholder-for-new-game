#include "sim/actor_pose.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include "sim/animals.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
constexpr double blade_edge_radius = .025;

std::optional<NativeShield> melee_shield(const h3::Space &space, const Actor &actor,
                                        const UnitDef &unit, double time) {
    if (!unit.has(Capability::Shield) || actor.guard_broken_until > time)
        return {};
    const auto mesh = actor_mesh_pose(space, actor, WeaponStyle::Blade, actor.position, actor.yaw,
                                      actor.walk, 0, time);
    return shield_pose(space, actor, mesh.position, mesh.yaw, time);
}

std::optional<double> body_contact(const h3::Space &h, const Actor &actor, double body_radius,
                                   h3::Vec grip, h3::Vec tip) {
    const auto f = h.frame(actor.position);
    const auto a = h.log(actor.position, grip), b = h.log(actor.position, tip);
    const std::array origin{h.dot(a, f.east), h.dot(a, f.up), h.dot(a, f.north)};
    const std::array step{h.dot(b - a, f.east), h.dot(b - a, f.up), h.dot(b - a, f.north)};
    const double low = .34, high = std::max(1.44, body_radius * 2 - .36) - (actor.sneaking ? sneak_crouch : 0);
    const double radius = body_radius * .80 + .07;
    const auto distance = [&](double t) {
        const double x = origin[0] + step[0] * t, y = origin[1] + step[1] * t, z = origin[2] + step[2] * t;
        const double rise = y - std::clamp(y, low, high);
        return x * x + rise * rise + z * z;
    };
    // On either cap or the vertical interval the squared distance is a
    // quadratic. Test the stationary point of each piece and its endpoints.
    std::array<double, 4> cuts{0., 1., 0., 1.};
    if (std::abs(step[1]) > 1e-8) {
        cuts[2] = std::clamp((low - origin[1]) / step[1], 0., 1.);
        cuts[3] = std::clamp((high - origin[1]) / step[1], 0., 1.);
    }
    std::sort(cuts.begin(), cuts.end());
    if (distance(0) <= radius * radius)
        return 0;
    for (std::size_t i = 1; i < cuts.size(); ++i) {
        double left = cuts[i - 1], right = cuts[i];
        const double y = origin[1] + step[1] * ((left + right) * .5);
        const bool cap = y < low || y > high;
        const double slope = cap ? step[1] : 0, dy = cap ? origin[1] - (y < low ? low : high) : 0;
        const double norm = step[0] * step[0] + slope * slope + step[2] * step[2];
        right = norm > 1e-12 ? std::clamp(-(origin[0] * step[0] + dy * slope + origin[2] * step[2]) / norm,
                                          left, right) : left;
        if (distance(right) > radius * radius)
            continue;
        for (int j = 0; j < 9; ++j) {
            const double mid = (left + right) * .5;
            (distance(mid) <= radius * radius ? right : left) = mid;
        }
        return right;
    }
    return {};
}
double target_yaw(const h3::Space &h, h3::Vec feet, h3::Vec target) {
    const auto f = h.frame(feet);
    const auto direction = h.log(feet, target);
    return std::atan2(h.dot(direction, f.east), h.dot(direction, f.north));
}

void prepare_blade(WeaponAction &action, const UnitDef &unit, const AttackDef &attack, bool alternate, bool sprint) {
    action.left_hand = alternate && !unit.offhand_visual.empty();
    action.reverse = alternate && unit.offhand_visual.empty();
    action.overhead = attack.melee_action == MeleeAction::Overhead;
    action.thrust = attack.melee_action == MeleeAction::Thrust || sprint;
}

bool can_sprint_thrust(const h3::Space &h, const Actor &actor, const AttackDef &attack, double yaw) {
    return attack.melee_action == MeleeAction::Slash && actor.sprinting && !actor.airborne &&
           (actor.god || actor.values.stamina() >= 9.) &&
           h.dot(actor.velocity_tangent, h.frame(actor.position, yaw).north) > .65 * actor.values.velocity;
}

struct BladeTarget {
    const Actor *actor;
    const UnitDef *unit;
    std::optional<NativeShield> shield;
};

struct BladeHit {
    h3::Vec point;
    const Actor *actor = nullptr;
    const WorldObject *object = nullptr;
    BladeContact contact = BladeContact::None;
    AcousticMaterial material = AcousticMaterial::Stone;
};

BladeHit trace_blade(const Terrain &terrain, const NativeBlade &blade, double length,
                     std::span<const BladeTarget> candidates, std::span<const WorldObject *const> solids) {
    const auto &h = terrain.space();
    double fraction = 1.;
    const Actor *hit = nullptr;
    bool guarded = false;
    for (const auto &candidate : candidates) {
        const auto &actor = *candidate.actor;
        const auto &unit = *candidate.unit;
        const auto body = unit.animal ? animal_contact(h, *unit.animal, actor.position, actor.yaw,
                                                       blade.grip, blade.tip, blade_edge_radius)
                                      : body_contact(h, actor, unit.radius, blade.grip, blade.tip);
        const auto shield = candidate.shield ? shield_contact(h, *candidate.shield, blade.grip, blade.tip, blade_edge_radius)
                                             : std::nullopt;
        const bool blocked = shield && (!body || *shield <= *body);
        const auto at = blocked ? shield : body;
        if (at && *at <= fraction) {
            fraction = *at;
            hit = candidate.actor;
            guarded = blocked;
        }
    }
    const auto ray = h.log(blade.grip, blade.tip);
    const auto endpoint = h.exp(blade.grip, ray * fraction);
    const int checks = std::max(1, static_cast<int>(std::ceil(length * fraction / .115)));
    for (int sample = 0; sample <= checks; ++sample) {
        const auto point = sample == checks ? endpoint : h.exp(blade.grip, ray * (fraction * sample / checks));
        if (terrain.solid_at(point, .035))
            return {point, nullptr, nullptr, BladeContact::Solid};
        for (const auto *object : solids) {
            AcousticMaterial material = AcousticMaterial::Stone;
            if (object_overlap(*object, h, point, .07, .14, false, &material))
                return {point, nullptr, object, BladeContact::Solid, material};
        }
    }
    return {endpoint, hit, nullptr, hit ? (guarded ? BladeContact::Shield : BladeContact::Body) : BladeContact::None};
}

bool blade_can_be_blocked(const AttackDef &attack) {
    return attack.damage_type != DamageType::Arcane && attack.damage_type != DamageType::Siege;
}
} // namespace

WeaponAim World::blade_aim(const Actor &a, const AttackDef &attack) const {
    const auto &h = terrain_.space();
    const double reach = attack.reach(a.values);
    const auto &current = a.weapon;
    const bool swinging = current.phase == WeaponPhase::Blade && current.contact == BladeContact::None &&
                          current.elapsed <= blade_follow(current);
    auto action = current;
    if (!swinging) {
        action = {};
        action.phase = WeaponPhase::Blade;
        action.aimed = true;
        action.yaw = a.facing_yaw;
        action.pitch = a.facing_pitch;
        action.sneak_attack = a.sneaking;
        prepare_blade(action, catalog_.units.at(a.base), attack, a.alternate_swing,
                      can_sprint_thrust(h, a, attack, action.yaw));
    }
    auto centered = native_blade(h, a.position, action.yaw, action.pitch, blade_crossing(action),
                                 action, reach, action.left_hand);
    if(action.thrust && action.aimed && a.controller==Controller::Player) {
        // A thrust covers the central segment before the grip reaches its
        // extended pose. The first surface can be behind that final grip.
        const auto eye=h.offset(a.position,0,character_eye_height-double(action.sneak_attack)*sneak_crouch,0);
        centered.grip=h.exp(eye,h.unit(h.log(eye,centered.tip))*.30);
    }
    return trace_blade_sight(a,attack,centered);
}

WeaponAim World::trace_blade_sight(const Actor &a,const AttackDef &attack,const NativeBlade &centered) const {
    const auto &h=terrain_.space();
    const double length=h.dist(centered.grip,centered.tip);
    WeaponAim result;
    std::vector<BladeTarget> candidates;
    for (const auto handle : spatial_.query(a.position, length + 3.2, h)) {
        const auto *target = inspect(handle);
        if (!target || !can_damage_actor(*target, a.faction) || (target->sneaking && !sees_actor(a, *target)))
            continue;
        const auto &def = catalog_.units.at(target->base);
        candidates.push_back({target, &def, blade_can_be_blocked(attack) ? melee_shield(h, *target, def, time())
                                                                        : std::nullopt});
    }
    const auto solids = structures_.query(a.position, length + 3.25);
    const auto hit = trace_blade(terrain_, centered, length, candidates, solids);
    result.point = hit.point;
    if (hit.actor) {
        result.contact = aim_contact(hit.actor->handle, a.faction, hit.contact == BladeContact::Shield);
        result.target = hit.actor->handle;
    }
    return result;
}

double World::player_blade_elevation(const Actor &a,double parallax) const {
    const auto fallback=a.facing_pitch;
    if(!combat || a.mount.traveling() || a.attached_to)return fallback;
    const auto &h=terrain_.space();
    const auto &def=catalog_.units.at(a.base);
    const auto &attack=catalog_.attacks.at(def.attack);
    if(attack.mode!=AttackMode::Melee)return fallback;
    const auto reach=sword_length(attack.reach(a.values))+.68;
    const bool crouched=a.weapon.phase==WeaponPhase::Blade?a.weapon.sneak_attack:a.sneaking;
    const auto eye=h.offset(a.position,0,character_eye_height-double(crouched)*sneak_crouch,0);
    const auto frame=h.frame(eye,h.transport_yaw(a.position,eye,a.facing_yaw));
    const auto forward=frame.north*std::cos(fallback)+frame.up*std::sin(fallback);
    const auto up=frame.up*std::cos(fallback)-frame.north*std::sin(fallback);
    const auto tip=h.exp(eye,forward*reach);
    const auto back=h.transport(eye,tip,up*std::sin(parallax)-forward*std::cos(parallax));
    const NativeBlade sight{h.exp(tip,back*(reach-.30)),tip};
    // Sample exactly the segment under the reticle. No radius expansion,
    // nearest-target search or input steering towards an actor's center.
    const auto hit=trace_blade_sight(a,attack,sight);
    if(!hit.point || h.dist(*hit.point,sight.tip)<1.e-6)return fallback;
    const auto delta=h.log(eye,*hit.point);
    const double distance=h.norm(delta);
    if(distance<.15 || distance>reach+.01)return fallback;
    const auto sine=h.dot(delta,h.up(eye))/distance;
    return std::clamp(std::asin(std::clamp(sine,-1.,1.)),-1.35,1.35);
}

void World::combat_text(h3::Vec point, Handle target, CombatTextKind kind, double amount) {
    if (combat_texts_.size() == limits::combat_texts)
        combat_texts_.erase(combat_texts_.begin());
    combat_texts_.push_back({point, kind, amount, 0, target.ref, ++text_sequence_});
}
bool World::catch_shield(Handle target, h3::Vec point, double damage, DamageType type, int faction, RefId source,
                         h3::Vec from, Actor *attacker) {
    auto *defender = entities_.get(target);
    if (!defender)
        return false;
    if (can_damage_actor(*defender, faction))
        note_combat_contact(*defender, attacker ? attacker : combat_source(faction, source));
    alert_garrison(*defender);
    const double incoming = damage * combat_damage_factor(catalog_, type, defender->armor) *
                            defender->values.effective(Value::DamageTakenMultiplier);
    const double blocked = defender->god ? incoming : damage_after_absorption(*defender, incoming, faction, from, true);
    if (incoming > 0 && blocked <= 0)
        return false;
    ++stats_.shield_blocks;
    const auto &space = terrain_.space();
    const auto shield = shield_pose(space, *defender, defender->position, defender->yaw, time());
    defender->shield_recoil_until = time() + guard_impact_time;
    const auto contact = space.log(shield.center, point);
    const double height = space.dot(contact, shield.frame.up);
    const bool rim = std::abs(space.dot(contact, shield.frame.east)) >= shield_half_width * .82 ||
                     height >= shield.upper * .82 || height <= -shield.lower * .82;
    const auto cue = !attacker ? "arrow-hit-shield" : rim ? "shield-block-rim" :
                     defender->guard_raise < .4 ? "shield-passive-catch" : "shield-block-blade";
    const bool timed = defender->guard_raise >= .92 && defender->guard_window_until > time();
    if (!defender->god && faction >= 0 && relation(defender->faction, faction) == -1)
        combat_reward(combat_credit(*defender), static_cast<float>(blocked * (timed ? .009 : .004)));
    if (timed) {
        ++stats_.timed_blocks;
        defender->guard_window_until = 0;
        if (attacker) {
            attacker->weapon.ready_at += .32;
            attacker->cooldown += .32;
        }
    }
    if (blocked > 0 && !defender->god) {
        const double cost = blocked * (timed ? .225 : .90);
        defender->values.drain(Value::StaminaCurrent, cost);
        defender->stamina_delay = 1;
        if (defender->values.stamina() <= 1e-9) {
            ++stats_.guard_breaks;
            defender->guard_broken_until = time() + .56;
            defender->guard_raise = 0;
            defender->guard_window_until = 0;
        }
    }
    feedback(timed && catalog_.sounds.contains("core:timed_block") ? "core:timed_block" :
                 catalog_.sounds.contains("core:shield_block") ? "core:shield_block" : "core:impact",
             point, Feedback::Block, defender->faction, cue);
    if (timed)
        sound("core:timed_block", point, .48f);
    combat_text(point, target, timed ? CombatTextKind::Parry : CombatTextKind::Block, blocked);
    return true;
}
bool World::attack(Actor &a, Handle requested, bool player_trigger, bool planned_ai, combat_ai::Intent intent,
                   bool policy_aimed) {
    if (interrupt_mount_for_action(a))
        return false;
    using combat_ai::Intent;
    if (!combat || a.cooldown > 1e-9 || a.weapon.phase != WeaponPhase::Idle || a.guard_raise > .40 ||
        a.guard_broken_until > time() || a.action_disabled(time()))
        return false;
    const auto &h = terrain_.space();
    const auto &def = catalog_.units.at(a.base);
    const auto &atk = catalog_.attacks.at(def.attack);
    if (atk.mode == AttackMode::None)
        return false;
    const auto style = weapon_style(def, atk);
    if (intent == Intent::Thrust && (atk.mode != AttackMode::Melee || atk.melee_action != MeleeAction::Slash))
        return false;
    const bool aimed = a.facing_requested &&
                       (policy_aimed || (a.controller == Controller::Player && (player_trigger || !requested)));
    if (aimed && style == WeaponStyle::Blade)
        requested = {};
    if (const auto *target = inspect(requested); target && target->sneaking &&
        relation(a.faction, target->faction) == -1 && !sees_actor(a, *target))
        return false;
    const bool can_cast = atk.mana_cost == 0 || (a.values.has_mana() &&
                          (a.god || a.values.mana() + 1e-9 >= atk.mana_cost));
    if (!can_cast) {
        if (player_trigger && primary_pressed_)
            sound("cast-no-mana", {});
        return false;
    }
    const auto *charging_target = planned_ai && style == WeaponStyle::Focus ? inspect(requested) : nullptr;
    const bool ai_charge = charging_target && intent != Intent::Quick &&
        (intent == Intent::Primary || ((a.god || a.values.mana() >= atk.mana_cost * (1 + magic_charge_cost)) &&
                                     h.dist(a.position, charging_target->position) > atk.reach(a.values) * .63));
    const bool quick_cast = style == WeaponStyle::Focus && !player_trigger && !ai_charge &&
                            (!policy_aimed || intent == Intent::Quick);
    if (style == WeaponStyle::Staff || (quick_cast && atk.minimum_charge == 0)) {
        if (planned_ai && !requested && !aimed)
            return false;
        return fire_attack(a, requested, aimed, planned_ai, 0, false, policy_aimed);
    }
    double yaw = aimed ? a.facing_yaw : a.yaw, pitch = aimed ? a.facing_pitch : 0;
    const double reach = atk.reach(a.values);
    if (!aimed) {
        const auto *target = entities_.get(requested);
        if (intent == Intent::Bombard && !requested)
            return false;
        if (target && atk.minimum_range > 0 &&
            h.dist(h.ground(a.position), h.ground(target->position)) < atk.minimum_range)
            return false;
        if (!target || (planned_ai ? relation(a.faction, target->faction) != -1 :
                                      !can_damage_actor(*target, a.faction)) ||
            h.dist(a.position, target->position) > reach ||
            !sees_actor(a, *target)) {
            if (intent != Intent::Bombard && !(static_object(requested) && static_object(requested)->damageable)) {
                requested = planned_ai ? Handle{} : nearest_target(a, false, reach, atk.minimum_range);
                target = entities_.get(requested);
            }
        }
        std::optional<h3::Vec> aim_point;
        if (const auto *object = static_object(requested); object && object->damageable && object->enabled &&
            object->health > 0 && relation(a.faction, object->faction) == -1) {
            const auto elevated = h.lift(h.ground(a.position), h.height(object->position) + std::min(5., object->height * .5));
            const auto point = closest_body_point(*object, h, elevated);
            if (h.dist(a.position, point) <= reach + .25 &&
                h.dist(h.ground(a.position), h.ground(point)) >= atk.minimum_range) aim_point = point;
        }
        if (target && (style != WeaponStyle::Blade || h.dist(a.position, target->position) <= reach + .01))
            aim_point = target->position;
        if (planned_ai && target && style == WeaponStyle::Blade && melee_lane_busy(a, *target, reach))
            return false;
        if (!aim_point && (style == WeaponStyle::Blade || style == WeaponStyle::Siege))
            for (auto &fort : fortresses_)
                if ((intent != Intent::Bombard || (style == WeaponStyle::Siege && fort.handle == requested)) &&
                    !fort.ruined && relation(a.faction, fort.faction) == -1 &&
                    h.dist(a.position, fort.position) <= reach + fort.body.collision_bound) {
                    const auto contact = closest_body_point(fort.body, h, h.offset(a.position, 0, 1.2, 0));
                    if (h.dist(a.position, contact) <= reach + .25 &&
                        h.dist(h.ground(a.position), h.ground(contact)) >= atk.minimum_range) {
                        aim_point = contact;
                        break;
                    }
                }
        if (!aim_point)
            return false;
        yaw = target_yaw(h, a.position, *aim_point);
        const double eye_height = style == WeaponStyle::Blade ? character_eye_height - (a.sneaking ? sneak_crouch : 0.)
                                                               : 1.20;
        const auto center = h.offset(a.position, 0, eye_height, 0);
        auto at = *aim_point;
        if (target) {
            const auto &animal = catalog_.units.at(target->base).animal;
            at = animal ? animal_body_center(h, *animal, target->position, target->yaw)
                        : h.offset(at, 0, style == WeaponStyle::Blade && target->sneaking ? .90 : 1.10, 0);
            if (style == WeaponStyle::Blade && animal && animal->motion == AnimalMotion::Crawl)
                at = h.offset(at, 0, .6 * animal->body_radii[1], 0);
        }
        const auto d = h.log(center, at);
        pitch = std::asin(std::clamp(h.dot(d, h.frame(center).up) / std::max(.01, h.norm(d)), -.85, .85));
        if (planned_ai && std::abs(std::remainder(yaw - a.yaw, 2 * std::numbers::pi)) > .45)
            return false;
    }
    a.weapon = {style == WeaponStyle::Blade ? WeaponPhase::Blade : style == WeaponStyle::Bow ? WeaponPhase::Draw
                 : style == WeaponStyle::Focus ? WeaponPhase::Charge : WeaponPhase::Load,
                0, yaw, pitch, a.position, requested, aimed, player_trigger && style != WeaponStyle::Blade,
                a.alternate_swing};
    a.weapon.policy_aimed = policy_aimed;
    a.weapon.quick_cast = quick_cast;
    if (policy_aimed && style != WeaponStyle::Blade) {
        const double full = style == WeaponStyle::Bow ? bow_draw_time :
                            style == WeaponStyle::Siege ? siege_load_time : magic_charge_time;
        a.weapon.ready_at = time() + full + 1.25;
    }
    if (style == WeaponStyle::Blade) {
        a.weapon.sneak_attack = a.sneaking;
        const bool running_thrust = (player_trigger || intent == Intent::Thrust) && can_sprint_thrust(h, a, atk, yaw);
        prepare_blade(a.weapon, def, atk, a.alternate_swing, running_thrust);
        note_combat_commitment(a, blade_aim(a, atk).target);
        const double side = a.weapon.left_hand ? 1. : -1.;
        const auto cue = atk.melee_action == MeleeAction::Overhead ? "hammer-windup" :
                         !def.offhand_visual.empty() ? "infiltrator-windup" : "sword-windup";
        if (!a.sneaking || a.handle == possessed_)
            sound(cue, a.sneaking ? h3::Vec{} : h.offset(a.position, side * .45, 1.13, .3, yaw), .66f);
        a.alternate_swing = !a.alternate_swing;
        ++stats_.melee;
        if (a.weapon.thrust)
            ++stats_.thrusts;
        if (running_thrust) {
            if (!a.god)
                a.values.drain(Value::StaminaCurrent, 9.);
            a.stamina_delay = 1;
        }
        a.cooldown = a.weapon.ready_at = std::max(sword_cycle, atk.cooldown * a.values.effective(Value::CooldownMultiplier)) +
                                         (running_thrust ? .25 : 0);
    } else if (style == WeaponStyle::Bow) {
        ++stats_.bows_drawn;
        if (!a.camouflage_until && catalog_.sounds.contains("core:bow_draw"))
            feedback("core:bow_draw", h.offset(a.position, -.25, 1.25, .28, yaw),
                     Feedback::Hoof, a.faction, "bow-draw-limbs");
        const auto grip = h.offset(a.position, -.25, 1.25, .28, yaw);
        if (!a.camouflage_until || a.handle == possessed_) {
            const auto emitter = a.camouflage_until ? h3::Vec{} : grip;
            sound("arrow-nock", emitter, .72f);
            sound("arrow-draw-slide", emitter, .48f, .074f);
        }
        if (player_trigger)
            sound("bow-aim-breath", {}, .52f, 0, 0, .52f);
    } else if (style == WeaponStyle::Siege) {
        ++stats_.siege_loads;
        if (catalog_.sounds.contains("core:siege_winch"))
            feedback("core:siege_winch", h.offset(a.position, 0, 1.2, -.3, yaw),
                     Feedback::Hoof, a.faction, "siege-rope-tension");
        sound("siege-load-seat", h.offset(a.position, 0, 1.45, .18, yaw), .88f);
    } else if (style == WeaponStyle::Focus)
        sound("arcane-charge", h.offset(a.position, -.24, 1.37, .34, yaw), .87f);
    a.weapon.learning_credit = combat_credit(a);
    if (combat_drill_ && style == WeaponStyle::Blade)
        combat_drill_->attempt(*this, a, a.weapon.learning_credit);
    a.weapon.keep_only = intent == Intent::Bombard;
    return true;
}
bool World::advance_weapon(Actor &a) {
    if (a.mount.traveling()) {
        a.weapon = {};
        return false;
    }
    auto &w = a.weapon;
    if (w.phase == WeaponPhase::Idle)
        return false;
    if (!combat) {
        w = {};
        return true;
    }
    const double before = w.elapsed, old_yaw = w.yaw, old_pitch = w.pitch;
    const auto old_position = w.previous;
    const auto &space = terrain_.space();
    if (space.spherical())
        w.yaw = space.transport_yaw(old_position, a.position, old_yaw);
    if (w.aimed && (a.controller == Controller::Player || w.policy_aimed) && a.facing_requested) {
        const double delta = std::remainder(a.facing_yaw - w.yaw, 2 * std::numbers::pi);
        const bool committed = w.phase == WeaponPhase::Blade && w.elapsed >= blade_windup(w) &&
                               w.elapsed <= blade_follow(w);
        const bool preparing_blade = w.phase == WeaponPhase::Blade && w.elapsed < blade_windup(w);
        const double turn = w.thrust && committed ? .075 : actor_turn_speed * limits::step;
        w.yaw += preparing_blade && !w.policy_aimed ? delta : std::clamp(delta, -turn, turn);
        const double pitch_delta = a.facing_pitch - w.pitch;
        w.pitch += committed || w.policy_aimed ? std::clamp(pitch_delta, -turn, turn) : pitch_delta;
    }
    w.elapsed += limits::step;
    w.previous = a.position;
    if (w.phase == WeaponPhase::Blade) {
        const double windup = blade_windup(w), follow = blade_follow(w);
        if (!w.sounded && w.elapsed + 1e-9 >= windup) {
            const auto &atk = catalog_.attacks.at(catalog_.units.at(a.base).attack);
            const auto pose = native_blade(terrain_.space(), a.position, w.yaw, w.pitch, w.elapsed,
                                           w, atk.reach(a.values), w.left_hand);
            const auto &unit = catalog_.units.at(a.base);
            const auto cue = atk.melee_action == MeleeAction::Overhead ? "hammer-swing" :
                             !unit.offhand_visual.empty() ? "infiltrator-swing" :
                             atk.sound == "core:steel" ? (w.reverse ? "sword-backhand" : "sword-forehand") : "";
            if (!a.sneaking)
                feedback(atk.sound, pose.grip, Feedback::Melee, a.faction, cue);
            else if (a.handle == possessed_ && *cue)
                sound(cue, {});
            a.attack_flash = .3;
            w.sounded = true;
        }
        if (w.contact == BladeContact::None && before <= follow && w.elapsed >= windup) {
            sweep_blade(a, before, old_position, old_yaw, old_pitch);
            if (w.contact == BladeContact::None && w.elapsed > follow)
                penalize_combat_miss(w.learning_credit, .003f);
        }
        if (w.sneak_attack && (w.contact == BladeContact::Solid || w.elapsed >= follow))
            reveal_sneak(a, {});
        if (before < follow && w.elapsed >= follow) {
            sound("sword-follow-through", space.offset(a.position, w.left_hand ? .42 : -.42, 1.18, .32, w.yaw), .46f);
        }
        if (w.elapsed + 1e-9 >= w.ready_at) {
            w = {};
            return false;
        }
    } else if (w.phase == WeaponPhase::Recover) {
        const auto &def = catalog_.units.at(a.base);
        const auto &attack = catalog_.attacks.at(def.attack);
        if (weapon_style(def, attack) == WeaponStyle::Bow && w.elapsed + 1e-9 >= bow_recovery_time) {
            w = {};
            return false;
        }
        if (w.elapsed >= weapon_recovery(def, attack))
            w = {};
    } else {
        const auto phase = w.phase;
        const auto &atk = catalog_.attacks.at(catalog_.units.at(a.base).attack);
        const double full = phase == WeaponPhase::Draw ? bow_draw_time :
                            phase == WeaponPhase::Load ? siege_load_time : magic_charge_time;
        const double automatic_release = phase == WeaponPhase::Charge && w.quick_cast ? atk.minimum_charge : full;
        // Retain one interpolation step beyond full charge. The rendered pose
        // then stays at full draw across every accumulator fraction.
        w.elapsed = std::min(w.elapsed, full + limits::step);
        const bool policy_holding = w.policy_aimed && !w.quick_cast;
        const auto *choice = policy_holding ? combat_choice(a) : nullptr;
        const bool new_choice = choice && choice->tick == stats_.ticks;
        const bool autonomous_release = new_choice && choice->autonomous &&
            (choice->autonomous->pressed(combat_ai::AutoRelease) ||
             choice->autonomous->weapon == static_cast<unsigned>(combat_ai::Intent::Release));
        const bool quick = new_choice && phase == WeaponPhase::Draw && (choice->intent == combat_ai::Intent::Quick ||
            (choice->autonomous && (choice->autonomous->pressed(combat_ai::AutoQuick) ||
             choice->autonomous->weapon == static_cast<unsigned>(combat_ai::Intent::Quick))));
        const auto *scripted = actor_controls(a.handle);
        const bool policy_release = (scripted && scripted->release) ||
            (new_choice && (quick || autonomous_release || choice->intent == combat_ai::Intent::Release));
        if (w.policy_aimed && (!a.facing_requested || (policy_holding && !policy_release && time() >= w.ready_at))) {
            w = {};
            return true;
        }
        const bool release = policy_holding ? policy_release :
                             w.manual_release ? primary_released_ : w.elapsed + 1e-9 >= automatic_release;
        const bool ready = phase == WeaponPhase::Charge ? magic_power(a, atk, w.elapsed) >= .999
                                                        : w.elapsed + 1e-9 >= full;
        if (before < full && w.elapsed + 1e-9 >= full && phase == WeaponPhase::Load)
            sound("siege-ratchet", terrain_.space().offset(a.position, 0, 1.2, -.3, w.yaw), .85f);
        if (before < full && w.elapsed + 1e-9 >= full && phase == WeaponPhase::Draw && !w.manual_release &&
            !a.camouflage_until)
            sound("bow-full-draw", terrain_.space().offset(a.position, -.25, 1.25, .28, w.yaw), .73f);
        if (w.manual_release && !w.sounded && ready) {
            w.sounded = true;
            const char *sound = phase == WeaponPhase::Draw ? "core:bow_ready" :
                                phase == WeaponPhase::Charge ? "core:magic_ready" : nullptr;
            if (sound && !a.camouflage_until && catalog_.sounds.contains(sound))
                feedback(sound, terrain_.space().offset(a.position, -.25, 1.25, .28, w.yaw),
                         Feedback::Hoof, a.faction, phase == WeaponPhase::Draw ? "bow-full-draw" : "");
        }
        if (!release)
            return true;
        const double drawn = w.manual_release || policy_holding ? before : automatic_release;
        const double required = phase == WeaponPhase::Load ? full :
                                phase == WeaponPhase::Draw ? bow_min_draw : atk.minimum_charge;
        if (drawn + 1e-9 < required) {
            if (policy_holding)
                return true;
            if (phase == WeaponPhase::Draw)
                sound("bow-draw-cancel", terrain_.space().offset(a.position, -.25, 1.25, .28, w.yaw), .76f);
            w = {};
            return true;
        }
        const double power = phase == WeaponPhase::Charge ? magic_power(a, atk, drawn) : charge_fraction(drawn, full);
        if (policy_release)
            w.learning_credit = combat_credit(a);
        const auto overflows = stats_.projectile_overflow;
        const bool fired = fire_attack(a, w.target, w.aimed, true, power, w.keep_only, w.policy_aimed);
        if (fired && choice && choice->autonomous) {
            a.autonomous_outcome.weapon_accepted |= choice->autonomous->weapon == static_cast<unsigned>(combat_ai::Intent::Release);
            if (choice->autonomous->pressed(combat_ai::AutoRelease))
                a.autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoRelease;
            if (quick && choice->autonomous->pressed(combat_ai::AutoQuick))
                a.autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoQuick;
        }
        if (fired && w.policy_aimed)
            if (auto *learner = combat_ai_controller(a.faction))
                learner->note_aimed_attack();
        if (!fired && w.policy_aimed && stats_.projectile_overflow == overflows)
            combat_reward(w.learning_credit, -.08f);
        if (fired)
            w = {WeaponPhase::Recover, 0, w.yaw, w.pitch, a.position, {}, w.aimed};
        else if (phase != WeaponPhase::Load || !w.manual_release)
            w = {};
    }
    return true;
}
void World::sweep_blade(Actor &a, double before, h3::Vec old_position, double old_yaw, double old_pitch) {
    const auto &h = terrain_.space();
    auto &action = a.weapon;
    const auto &atk = catalog_.attacks.at(catalog_.units.at(a.base).attack);
    const double reach = atk.reach(a.values), distance = sword_length(reach);
    const auto solids = structures_.query(a.position, distance + 3.25);
    const auto scrape = [&](h3::Vec point, AcousticMaterial material) {
        using M = AcousticMaterial;
        const auto cue = material == M::Rail ? "sword-hit-railing" : material == M::Barrel ? "sword-hit-barrel" :
                         material == M::Grave ? "gravestone-contact" :
                         material == M::Wood || material == M::Furniture ? "sword-hit-furniture" : "sword-hit-stone";
        feedback(catalog_.sounds.contains("core:blade_scrape") ? "core:blade_scrape" : atk.impact_sound,
                 point, Feedback::Scrape, a.faction, cue);
    };
    std::vector<BladeTarget> candidates;
    for (const auto handle : spatial_.query(a.position, distance + 4.1, h))
        if (const auto *other = inspect(handle); other && handle != a.handle &&
            (relation(a.faction, other->faction) == -1 ||
             ((a.controller == Controller::Player || handle == action.target) && can_damage_actor(*other, a.faction))) &&
            h.dist(a.position, other->position) < distance + 3.2) {
            const auto &def = catalog_.units.at(other->base);
            candidates.push_back({other, &def, blade_can_be_blocked(atk) ? melee_shield(h, *other, def, time())
                                                                        : std::nullopt});
        }
    const double start = std::max(before, blade_windup(action)), finish = std::min(action.elapsed, blade_follow(action));
    const int slices = std::clamp(static_cast<int>(std::ceil((finish - start) * (distance + 1) * 88)), 2, 14);
    const double previous_yaw_here = h.spherical() ? h.transport_yaw(old_position, a.position, old_yaw) : old_yaw;
    const double yaw_delta = std::remainder(action.yaw - previous_yaw_here, 2 * std::numbers::pi);
    const double damage = atk.damage * a.values.effective(Value::DamageMultiplier) *
        (action.thrust && atk.melee_action == MeleeAction::Slash ? 1.22 : 1.);
    const auto collision_at = [&](double time) {
        const double alpha = std::clamp((time - before) / limits::step, 0., 1.);
        const auto feet = h.interpolate(old_position, a.position, alpha);
        const double start_yaw = h.spherical() ? h.transport_yaw(old_position, feet, old_yaw) : old_yaw;
        const auto blade = native_blade(h, feet, start_yaw + yaw_delta * alpha,
                                        std::lerp(old_pitch, action.pitch, alpha), time, action, reach, action.left_hand);
        return trace_blade(terrain_, blade, distance, candidates, solids);
    };
    const double crossing = blade_crossing(action);
    BladeHit centered{};
    if (action.aimed && !action.thrust && a.controller == Controller::Player && start <= crossing && !candidates.empty())
        centered = collision_at(crossing);
    for (int i = 0; i <= slices; ++i) {
        const double sample = std::lerp(start, finish, static_cast<double>(i) / slices);
        const bool at_center = centered.actor && sample >= crossing;
        const double time = at_center ? crossing : sample;
        const auto collision = at_center ? centered : collision_at(time);
        if (collision.contact == BladeContact::None)
            continue;
        // When the sightline crosses this same target, keep sampling until the
        // centered strike. Other bodies and scenery still intercept the sweep.
        if (!at_center && collision.contact == BladeContact::Body && collision.actor == centered.actor)
            continue;
        action.contact_at = time;
        action.contact = collision.contact;
        if (collision.contact == BladeContact::Solid) {
            if (collision.object)
                strike_fortress(collision.object->handle, damage * atk.building_multiplier, atk.damage_type, a.faction,
                                a.handle.ref, action.learning_credit);
            scrape(collision.point, collision.material);
            return;
        }
        const auto *hit = collision.actor;
        a.target = hit->handle;
        const bool opening = a.sneaking && action.sneak_attack && !sees_actor(*hit, a);
        if (action.sneak_attack)
            reveal_sneak(a, hit->handle);
        const double strike = damage * (opening ? combat_number(catalog_, "stealth.opening_multiplier", 3.) : 1.);
        if (collision.contact == BladeContact::Shield) {
            catch_shield(hit->handle, collision.point, strike, atk.damage_type, a.faction, a.handle.ref, a.position, &a);
            return;
        }
        const auto victim = hit->handle;
        const auto armor = hit->armor;
        const bool hostile = relation(a.faction, hit->faction) == -1;
        const double health_before = hit->values.health();
        if (strike_actor(victim, strike, atk.damage_type, a.faction, a.handle.ref, a.position, 0, action.learning_credit)) {
            if (auto *survivor = entities_.get(victim); survivor && survivor->values.health() < health_before)
                try_daze(*survivor, a);
            const auto *survivor = inspect(victim);
            if (hostile && (!survivor || survivor->values.health() < health_before))
                a.values.restore(Value::RageCurrent, a.values.effective(Value::RagePerMeleeHit));
            if (hostile)
                melee_class_contact(a, victim, health_before);
            record_sneak_strike(a, victim, opening, health_before);
            const double ready = std::max(sword_cycle, action.ready_at - (action.thrust ? .31 : .13));
            a.cooldown = std::max(0., a.cooldown - (action.ready_at - ready));
            action.ready_at = ready;
            ++stats_.blade_contacts;
            const auto cue = atk.melee_action == MeleeAction::Overhead ? "hammer-impact" :
                             !catalog_.units.at(a.base).offhand_visual.empty() ? "infiltrator-impact" :
                             armor == ArmorType::Unarmored ? "sword-hit-body" :
                             armor == ArmorType::Light ? "sword-hit-leather" :
                             armor == ArmorType::Medium ? "sword-hit-mail" : "sword-glances-plate";
            impact_feedback(atk.impact_sound, armor, collision.point, Feedback::Impact, a.faction,
                            atk.id.starts_with("core:") ? cue : "");
        }
        return;
    }
}
void World::update_guard(Actor &a) {
    if (a.mount.traveling()) {
        a.guard_raise = a.guard_until = 0;
        return;
    }
    const auto &unit = catalog_.units.at(a.base);
    if (!unit.has(Capability::Shield))
        return;
    const auto &h = terrain_.space();
    bool wants = false;
    if (a.controller == Controller::Player)
        wants = input_.secondary && !input_.cancelled;
    else if (externally_controlled(a.handle)) {
        const auto *input = actor_controls(a.handle);
        wants = input && input->guard;
    }
    else if (combat_policy_owns(a)) {
        const auto *choice = combat_choice(a);
        wants = choice && (choice->autonomous ? choice->autonomous->pressed(combat_ai::AutoGuardButton)
                                              : choice->intent == combat_ai::Intent::Guard);
    }
    else if (ai && a.ai && combat && a.weapon.phase == WeaponPhase::Idle) {
        if ((stats_.ticks + (a.handle.ref & 0xffffffffU)) % 4 == 0) {
            const double observed_yaw = a.yaw;
            const Actor *opponent = inspect(a.target);
            if (a.aegis && opponent && a.aegis->ready_at <= time() &&
                (a.god || a.values.mana() >= combat_number(catalog_, "aegis.mana", 24.)) && sees_actor(a, *opponent)) {
                const double distance = h.dist(a.position, opponent->position);
                const double reach = catalog_.attacks.at(unit.attack).reach(a.values);
                if (distance > reach + .35 && distance < 16) {
                    const auto nearby = spatial_.query(a.position, combat_number(catalog_, "aegis.reach", 3.5), h);
                    const bool leading = std::any_of(nearby.begin(), nearby.end(), [&](Handle handle) {
                        const auto *ally = inspect(handle);
                        return ally && aegis_eligible(a, *ally);
                    });
                    if (leading)
                        a.guard_until = time() + .23;
                }
            }
            if (opponent && relation(a.faction, opponent->faction) == -1 &&
                opponent->weapon.phase == WeaponPhase::Blade && opponent->weapon.elapsed < blade_follow(opponent->weapon) &&
                h.dist(a.position, opponent->position) <= 3.9) {
                a.guard_until = time() + .24;
            }
            const double near = h.distance_limit(10);
            for (const auto &arrow : projectiles_) {
                if (!arrow.arrow() || relation(a.faction, arrow.faction) != -1 ||
                    h.distance_key(a.position, arrow.position) > near)
                    continue;
                const auto eye = h.offset(a.position, 0, 1.55, 0);
                const auto delta = h.log(eye, arrow.position);
                if (h.dot(h.frame(eye, observed_yaw).north, delta) <= .5 * h.norm(delta))
                    continue;
                const auto toward = h.log(arrow.position, eye);
                const auto velocity = h.log(arrow.position, arrow.previous) * (-1);
                if (h.dot(toward, velocity) > .91 * h.norm(toward) * h.norm(velocity) &&
                    line_of_sight(eye, arrow.position)) {
                    a.guard_until = time() + .34;
                    break;
                }
            }
        }
        wants = a.guard_until > time();
    }
    wants |= a.intervene_until > time();
    const bool holding = wants;
    wants &= a.weapon.phase == WeaponPhase::Idle && a.guard_broken_until <= time() && !a.action_disabled(time()) &&
             (a.god || a.values.stamina() > 1e-9);
    if (wants)
        clear_activity(a);
    const double step = limits::step / (wants ? .13 : .19);
    const double before = a.guard_raise;
    a.guard_raise = std::clamp(a.guard_raise + (wants ? step : -step), 0., 1.);
    if (const auto *choice = combat_choice(a); wants && choice && choice->autonomous &&
        choice->autonomous->pressed(combat_ai::AutoGuardButton))
        a.autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoGuardButton;
    update_aegis(a, holding);
    if ((before <= .2 && a.guard_raise > .2) || (before > .2 && a.guard_raise <= .2))
        sound(wants ? "shield-raise" : "shield-lower", native_shield(h, a.position, a.yaw, a.guard_raise).center,
              .72f);
    if (a.guard_raise <= .05) {
        a.guard_timing_armed = true;
        a.guard_window_until = 0;
    } else if (a.guard_raise >= .92 && a.guard_timing_armed) {
        a.guard_window_until = time() + .12;
        a.guard_timing_armed = false;
    }
}
} // namespace curved
