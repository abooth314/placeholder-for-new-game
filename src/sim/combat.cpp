#include "sim/world.hpp"
#include "sim/animals.hpp"
#include "sim/combat_drill.hpp"
#include "ai/combat_learner.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
double ballistic_gravity(const AttackDef &attack) {
    // Convert the authored bow arc at its reference reach into acceleration.
    const double reference_time = attack.range / attack.flight_speed;
    return 8 * std::max(.04, attack.range * attack.arc) / (reference_time * reference_time);
}
double World::damage_absorb(Handle handle) const {
    const auto *actor = inspect(handle);
    return actor && actor->ward_active(time()) && relation(actor->ward_faction, actor->faction) == 1
        ? actor->ward_health : 0.;
}
double World::damage_after_absorption(Actor &actor, double damage, int faction, std::optional<h3::Vec> from,
                                      bool shield_contact) {
    if (faction < 0 || damage <= 0)
        return damage;
    if (from)
        damage -= absorb_aegis(actor, damage, faction, *from, shield_contact);
    if (damage > 0 && actor.ward_active(time()) && relation(actor.ward_faction, actor.faction) == 1) {
        const double absorbed = std::min(damage, actor.ward_health);
        actor.ward_health -= absorbed;
        note_combat_support(actor, actor.ward_source);
        combat_reward(actor.ward_credit, static_cast<float>(absorbed * .009));
        damage -= absorbed;
        const auto at = terrain_.space().offset(actor.position, 0, 1.35, 0);
        combat_text(at, actor.handle, CombatTextKind::Ward, absorbed);
        const auto effect = actor.ward_health > 0 ? Feedback::Ward : Feedback::WardBreak;
        feedback(catalog_.sounds.contains("core:ward") ? "core:ward" : "core:heal", at, effect, actor.faction,
                 effect == Feedback::WardBreak ? "ward-break" : "ward-absorb",
                 actor.handle, {}, effect == Feedback::WardBreak ? "core:ward_break" : "core:ward");
    }
    return damage;
}

bool World::can_damage_actor(const Actor &target, int faction) const {
    return valid_faction(faction) &&
           (relation(faction, target.faction) == -1 || catalog_.units.at(target.base).animal.has_value());
}

Actor *World::combat_source(int faction, RefId source) {
    auto *actor = source ? entities_.get(resolve(source)) : nullptr;
    return actor && actor->faction == faction ? actor : nullptr;
}

void World::note_combat_contact(Actor &recipient, Actor *attacker, unsigned duration) {
    const auto deadline = stats_.ticks + duration;
    recipient.combat_state.engage(stats_.ticks, deadline);
    if (attacker && attacker != &recipient)
        attacker->combat_state.engage(stats_.ticks, deadline);
}

void World::note_combat_commitment(Actor &attacker, Handle target) {
    if (auto *opponent = entities_.get(target); opponent && relation(attacker.faction, opponent->faction) == -1)
        note_combat_contact(*opponent, &attacker, limits::combat_commitment_ticks);
}

void World::note_hostile_effect(Actor &recipient, RefId source) {
    if (auto *attacker = source ? entities_.get(resolve(source)) : nullptr;
        attacker && relation(attacker->faction, recipient.faction) == -1)
        note_combat_contact(recipient, attacker);
}

void World::note_combat_support(const Actor &recipient, RefId source) {
    if (!source || source == recipient.handle.ref || !recipient.combat_state.active(stats_.ticks))
        return;
    // Pass on an existing deadline so allies cannot keep each other in combat indefinitely.
    if (auto *helper = entities_.get(resolve(source)); helper && relation(helper->faction, recipient.faction) == 1)
        helper->combat_state.engage(stats_.ticks, recipient.combat_state.until);
}

bool World::damage_actor(Handle target, double damage, int source, std::optional<h3::Vec> impact) {
    return damage_actor_internal(target, damage, source, impact, true);
}

bool World::damage_actor_internal(Handle target, double damage, int source, std::optional<h3::Vec> impact, bool redirect,
                                  RefId attacker) {
    auto *a = entities_.get(target);
    if (!a || !std::isfinite(damage) || damage < 0 || damage > ActorValues::max_pool_change ||
        (source >= 0 && !can_damage_actor(*a, source)))
        return false;
    // A hit can alert a garrison and clear its rest pose before damage resolves.
    const auto posture = a->activity && a->activity->phase != ActivityPhase::Approach
                             ? a->activity->pose.activity : PostActivity::Stand;
    const auto &animal = catalog_.units.at(a->base).animal;
    const auto &space = terrain_.space();
    const bool autonomous = autonomous_policy(target);
    const auto controlled = combat_control_body(target);
    const auto decision_ref = autonomous && controlled ? controlled.pilot.ref : target.ref;
    if (source >= 0 && (damage > 0 || attacker))
        note_combat_contact(*a, combat_source(source, attacker));
    if (damage > 0 && source >= 0 && !animal)
        alert_garrison(*a);
    if (a->god)
        return true;
    if (a->immortal)
        damage = std::min(damage, std::max(0.0, a->values.health() - 1));
    const double unabsorbed = damage_after_absorption(*a, damage, source, impact);
    const double applied = a->values.damage(redirect ? sacrifice_damage(*a, unabsorbed, source, attacker, impact) : unabsorbed);
    const bool died = !a->values.alive();
    if (died && applied > 0 && match_death_handler_)
        match_death_handler_(*a, source);
    if (actor_damage_observer_ && applied > 0)
        actor_damage_observer_({target, attacker, source, applied, died, a->faction, a->role});
    const bool seated_death =
        died && (posture == PostActivity::Sit || posture == PostActivity::Eat || posture == PostActivity::Drink);
    if (!seated_death && applied > 0 && a->controller == Controller::SquadAI && !a->immortal)
        if (auto *learner = combat_ai_controller(a->faction))
            if (const auto *choice = learner->last_choice(decision_ref))
                combat_reward(choice->credit, static_cast<float>(-.75 * applied / a->values.effective(Value::MaxHealth)));
    if (applied > 0 && source >= 0)
        combat_text(animal ? animal_body_center(space, *animal, a->position, a->yaw)
                           : space.offset(a->position, 0, 1.95, 0),
                    target, CombatTextKind::Damage, applied);
    if (applied > 0) {
        clear_activity(*a);
        a->camouflage_quiet_until = time() + combat_number(catalog_, "stealth.quiet_time", 3.);
        break_content_statuses(*a);
        a->health_regen_after = stats_.ticks + limits::health_regen_delay_ticks;
        a->flash = .2;
        if (a->sneaking)
            reveal_sneak(*a, {});
        if (!died)
            trigger_mending(*a);
    }
    if (applied > 0 && source >= 0 && !died && !animal)
        sound(applied >= 20 ? "injury-heavy" : "injury-light",
              terrain_.space().offset(a->position, 0, 1.35, 0), applied >= 20 ? .85f : .55f);
    if (died) {
        // get()/inspect() deliberately hide dead bodies. Publish the witnessed
        // death here while this validated lifetime's physical actor is available.
        for (const auto observer_handle : entities_.live()) {
            auto *observer = entities_.get(observer_handle);
            if (!observer || observer->combat_contacts.empty())
                continue;
            const auto found = std::ranges::find(observer->combat_contacts, target.ref, &CombatContactMemory::ref);
            if (found == observer->combat_contacts.end() || found->confirmed_dead)
                continue;
            const auto &contact_space = terrain_.space();
            const bool within_range =
                std::abs(contact_space.height(observer->position) - contact_space.height(a->position)) <= combat_ai::max_search_height &&
                contact_space.dist(contact_space.ground(observer->position), contact_space.ground(a->position)) <= combat_ai::max_search_radius;
            if (!within_range)
                continue;
            if (relation(observer->faction, a->faction) != 1 && !combat_contact_visible(*observer, *a, false)) {
                if (!tracks_hostile(*observer, *a) || sight_refreshes_this_tick_ >= combat_ai::sight_refresh_budget)
                    continue;
                ScopedNativeTiming sight_timing(stats_.cpu.combat_contact_sight);
                ++sight_refreshes_this_tick_;
                ++sight_stats_.refreshes;
                ++sight_stats_.cpu_rays;
                sight_stats_.peak_refreshes_per_tick = std::max(sight_stats_.peak_refreshes_per_tick, sight_refreshes_this_tick_);
                if (!sees_actor(*observer, *a))
                    continue;
            }
            found->confirmed_dead = true;
            found->last_seen = stats_.ticks;
            found->point = found->seen_point = a->position;
            found->velocity = {};
            found->values[combat_ai::KnownDead] = 1;
            found->values[combat_ai::HealthFraction] = found->values[combat_ai::CurrentHealth] = 0;
        }
        a->combat_state = {};
        if (arena_match_)
            arena_match_->note_death(*this, target, source);
        if (auto *learner = combat_ai_controller(a->faction)) {
            if (seated_death)
                learner->truncate(decision_ref);
            else if (autonomous && controlled.pilot != target) {
                // Losing a controlled rig is the pilot's outcome, while its
                // surviving on-foot lifetime keeps the same recurrent episode.
                if (const auto *choice = learner->last_choice(decision_ref))
                    combat_reward(choice->credit, -combat_ai::death_penalty);
            }
            else
                learner->interrupt(decision_ref, true);
        }
        cancel_route(*a);
        if (valid_faction(a->faction)) {
            --faction_stats_[a->faction].alive;
            ++faction_stats_[a->faction].losses;
        }
        if (valid_faction(source) && !animal)
            ++faction_stats_[source].kills;
        if (animal) {
            sound(animal->death_sound, animal_body_center(space, *animal, a->position, a->yaw), .88f);
            schedule_animal_respawn(*a);
        } else {
            sound("fatal-exhale", space.offset(a->position, 0, 1.35, 0), .76f);
            feedback("core:impact", a->position, Feedback::Impact, a->faction, "body-fall");
        }
        if (target == possessed_)
            sound("player-death", {});
        deaths_.push_back(target);
        add_corpse(*a, impact);
        if (auto *company = squad(a->squad))
            company->plan_due = true;
    }
    return true;
}
bool World::damage_fortress(Handle target, double damage, int source) {
    auto *fortress = find_fortress(target);
    if (!fortress || fortress->ruined || !std::isfinite(damage) || damage < 0 ||
        damage > ActorValues::max_pool_change || (source != -1 && relation(source, fortress->faction) != -1))
        return false;
    auto &f = *fortress;
    if (f.god)
        return true;
    const double before = f.health();
    if (f.immortal)
        damage = std::min(damage, std::max(0., before - 1));
    const double applied = f.values.damage(damage);
    if (applied > 0) {
        f.health_regen_after = stats_.ticks + limits::health_regen_delay_ticks;
        if (source >= 0) {
            f.attacked_until = time() + 8;
            combat_text(terrain_.space().offset(f.position, 0, 6, 0), target, CombatTextKind::Damage, applied);
        }
    }
    if (!f.values.alive()) {
        f.rebuild_at = time() + 32;
        set_fortress_ruined(f, true);
        ++stats_.ruins;
        feedback("core:collapse", f.position, Feedback::Collapse, f.faction, "keep-collapse-debris");
        plans_invalid_ = true;
    } else if (const double critical = .22 * f.max_health(); before > critical && f.health() <= critical)
        sound("keep-critical", f.position);
    return true;
}
bool World::strike_actor(Handle target, double damage, DamageType type, int faction, RefId source, h3::Vec from,
                         double health_floor, combat_ai::Credit credit, bool projectile) {
    const auto *actor = inspect(target);
    if (!actor)
        return false;
    const double health = actor->values.health();
    double applied = damage * combat_damage_factor(catalog_, type, actor->armor) *
                     actor->values.effective(Value::DamageTakenMultiplier);
    if (health_floor > 0)
        applied = std::min(applied, std::max(0., health - health_floor));
    if (health_floor > 0 && applied <= 0)
        return false;
    const bool hit = damage_actor_internal(target, applied, faction, from, true, source);
    const bool animal = catalog_.units.at(actor->base).animal.has_value();
    if (combat_drill_ && hit && !animal && actor->values.health() < health)
        combat_drill_->hit(*this, credit, target, projectile);
    if (hit && credit && !animal && !actor->god && !actor->immortal) {
        const double dealt = health - actor->values.health();
        if (dealt > 0)
            record_combat_damage(target, faction, actor->values.effective(Value::MaxHealth), dealt,
                                 !actor->values.alive(), credit);
    }
    if (auto *survivor = entities_.get(target); hit && survivor && survivor->values.health() < health) {
        react_to_hit(*survivor, from);
        if (target == possessed_ && health - survivor->values.health() >= 20 && terrain_.valid_position(from)) {
            const auto &space = terrain_.space();
            const auto direction = space.log(survivor->position, from);
            const auto frame = space.frame(survivor->position, survivor->facing_yaw);
            if (space.norm(direction) > .03 && space.dot(direction, frame.north) < .25 * space.norm(direction)) {
                const auto ear = space.offset(survivor->position, 0, 1.65, 0);
                const auto side = space.transport(survivor->position, ear, space.unit(direction) * .9);
                sound("player-offscreen-hit", space.exp(ear, side), .8f);
            }
        }
    }
    return hit;
}
void World::react_to_hit(Actor &actor, h3::Vec from) {
    actor.hurt_from = from;
    actor.hurt_until = time() + hurt_recoil_time;
}
bool World::strike_fortress(Handle target, double damage, DamageType type, int faction, RefId source,
                            combat_ai::Credit credit) {
    const auto *fortress = find_fortress(target);
    if (!fortress)
        return damage_prop(target, damage * combat_damage_factor(catalog_, type, ArmorType::Fortified), faction,
                           credit, source);
    const double scaled = damage * combat_damage_factor(catalog_, type, fortress->armor) *
                          fortress->values.effective(Value::DamageTakenMultiplier);
    const double health = fortress->health();
    const bool hit = damage_fortress(target, scaled, faction);
    if (hit)
        if (auto *attacker = combat_source(faction, source))
            attacker->combat_state.engage(stats_.ticks, stats_.ticks + limits::combat_grace_ticks);
    if (hit && credit && !fortress->god && !fortress->immortal)
        combat_reward(credit, static_cast<float>((health - fortress->health()) * .003 + (fortress->ruined ? .4 : 0)));
    return hit;
}
void World::impact_feedback(const std::string &fallback, std::optional<ArmorType> armor, h3::Vec point,
                            Feedback kind, int faction, std::string_view cue) {
    if (armor) {
        const auto impact_sound = combat_armor_sound(catalog_, *armor);
        if (catalog_.sounds.contains(std::string(impact_sound))) {
            feedback(std::string(impact_sound), point, kind, faction, cue);
            return;
        }
    }
    feedback(fallback, point, kind, faction, cue);
}
namespace {
double flight_speed(const AttackDef &attack, bool siege, double power) {
    if (attack.magical)
        return attack.flight_speed * std::lerp(1., 1.26, power);
    return attack.flight_speed * (siege ? 1. : std::lerp(.48, 1., power));
}

Projectile make_projectile(const h3::Space &h, const Actor &source, const AttackDef &attack,
                           h3::Vec from, h3::Vec to, double duration, double arc, bool siege, double power,
                           std::optional<double> arc_end_height = {}) {
    const double force = attack.magical ? 1 + magic_charge_damage * power : siege ? 1. : std::lerp(.45, 1., power);
    const auto base = h.ground(from);
    return {from, from, base, h.height(from),
            arc_end_height.value_or(h.height(to)), duration, 0, arc,
            attack.damage * source.values.effective(Value::DamageMultiplier) * force,
            attack.splash, attack.building_multiplier, source.faction, source.handle.ref, siege, {},
            attack.projectile_visual, attack.projectile_radius * (attack.magical ? 1 + .28 * power : 1.),
            attack.magical, attack.damage_type, attack.impact_sound, attack.trajectory, from,
            attack.trajectory == Trajectory::Geodesic ? h.log(from, to) : h.log(base, h.ground(to))};
}



Projectile make_arrow(const h3::Space &h, const Actor &source, const AttackDef &attack,
                      h3::Vec from, h3::Vec velocity, double power) {
    const auto base = h.ground(from), up = h.up(from);
    const double height = h.height(from), rise = h.dot(velocity, up);
    const auto ground_velocity = h.transport(from, base, velocity - up * rise) * (1 / h.normal_scale(from));
    const double gravity = ballistic_gravity(attack);
    // Leave headroom inside H3's finite coordinates. At either spherical
    // normal pole the ground projection of an arc becomes undefined.
    const double limit = std::max(std::abs(height), (h.spherical() ? 1.54 : 5.) * h.radius());
    const double below = limit + height, above = limit - height;
    const double descent = std::sqrt(rise * rise + 2 * gravity * below);
    double duration = rise >= 0 ? (rise + descent) / gravity : 2 * below / (descent - rise);
    const double ascent = rise * rise - 2 * gravity * above;
    if (rise > 0 && ascent >= 0)
        duration = std::min(duration, 2 * above / (rise + std::sqrt(ascent)));
    const double ground_speed = h.norm(ground_velocity);
    if (h.hyperbolic() && ground_speed > 1e-8) {
        // Intersect the ground geodesic with the safe native domain around
        // the map. This is well beyond every supported playable disk.
        const double edge = std::max(base.t, std::cosh(6.));
        const double outward = ground_velocity.t / ground_speed;
        const double along = std::log((edge + std::sqrt(std::max(0., edge * edge - base.t * base.t + outward * outward))) /
                                      (base.t + outward));
        duration = std::min(duration, std::min(11.99, along) * h.radius() / ground_speed);
    }
    duration = std::max(.0001, duration);
    const double arc = gravity * duration * duration / 8;
    auto shot = make_projectile(h, source, attack, from, from, duration, arc, false, power,
                                height + rise * duration - 4 * arc);
    shot.flight = ground_velocity * duration;
    return shot;
}

h3::Vec look_direction(const h3::Space &h, const Actor &actor, h3::Vec origin, double yaw, double pitch) {
    const auto frame = h.frame(actor.position, yaw);
    return h.unit(h.transport(actor.position, origin, frame.north * std::cos(pitch) + frame.up * std::sin(pitch)));
}

h3::Vec projectile_look(const h3::Space &h, const Actor &a, h3::Vec origin, bool staff = false) {
    const bool preparing = a.weapon.phase == WeaponPhase::Draw || a.weapon.phase == WeaponPhase::Load ||
                           a.weapon.phase == WeaponPhase::Charge;
    const double yaw = preparing ? a.weapon.yaw : a.facing_yaw;
    const double pitch = preparing ? a.weapon.pitch : a.facing_pitch;
    if (!staff)
        return look_direction(h, a, origin, yaw, pitch);
    const auto sight = h.offset(a.position, 0, 1.45, 0);
    const auto direction = look_direction(h, a, sight, yaw, pitch);
    return h.unit(h.log(origin, h.exp(sight, direction * 14)));
}

h3::Vec launch_carry(const h3::Space &h, const Actor &actor, h3::Vec origin, double speed) {
    const double motion = h.norm(actor.velocity_tangent);
    return motion > 1e-6
               ? h.transport(actor.position, origin, actor.velocity_tangent) * std::min(1., .35 * speed / motion)
               : h3::Vec{};
}

struct ProjectileIntercept {
    h3::Vec direction, feet, point;
    double flight_time;
};

struct ProjectileLeadSolver {
    const h3::Space &space;
    const Projectile &shot;
    h3::Vec carry;
    double speed;

    h3::Vec required_velocity(h3::Vec point, double time) const {
        if (shot.trajectory == Trajectory::Geodesic)
            return space.log(shot.launch, point) * (1 / time) - carry;
        const auto ground = space.log(shot.from_base, space.ground(point));
        const double fraction = time / shot.duration;
        const double lift = space.height(point) - shot.from_height + 4 * shot.arc * fraction * fraction;
        return (space.transport(shot.from_base, shot.launch, ground) * space.normal_scale(shot.launch) +
                space.up(shot.launch) * lift) * (1 / time) - carry;
    }

    std::optional<ProjectileIntercept> intercept(const Actor &target, double height, double distance,
                                                 double limit, double delay = 0.) const {
        double time = std::clamp(distance / speed, .0001, limit);
        h3::Vec feet, point, required;
        for (int iteration = 0; iteration < 8; ++iteration) {
            feet = space.exp(target.position, target.velocity_tangent * (time + delay));
            point = space.offset(feet, 0, height, 0);
            required = required_velocity(point, time);
            const double correction = time * (space.norm(required) / speed - 1);
            if (std::abs(correction) < .0005 || iteration == 7)
                break;
            time = std::clamp(time + correction, .0001, limit);
        }
        const double norm = space.norm(required);
        if (!std::isfinite(norm) || norm < 1e-6 || std::abs(norm - speed) * time > .16)
            return {};
        return ProjectileIntercept{required * (1 / norm), feet, point, time};
    }
};

std::pair<double, double> radiance_angles(const h3::Space &h, const Actor &source, const Actor &target) {
    if (source.controller == Controller::Player && source.facing_requested)
        return {source.facing_yaw, source.facing_pitch};
    const auto axes = h.frame(source.position);
    const auto ray = h.log(source.position, target.position);
    const double east = h.dot(ray, axes.east), north = h.dot(ray, axes.north);
    return {std::atan2(east, north), std::atan2(h.dot(ray, axes.up), std::hypot(east, north))};
}
} // namespace

Projectile World::aimed_projectile(const Actor &a, const AttackDef &atk, bool siege, double power,
                                   std::optional<h3::Vec> direction) const {
    const auto &h = terrain_.space();
    const bool staff = !siege && atk.magical && catalog_.units.at(a.base).staff_cast;
    const double yaw = has_staff_action(a.weapon) ? a.weapon.yaw : a.facing_requested ? a.facing_yaw : a.yaw;
    const auto from = staff ? staff_cast_pose(h, a.position, yaw, staff_pitch(a, a.weapon), false).tip
                            : h.offset(a.position, 0, siege ? 2.4 : 1.45, 0);
    const auto aim = direction ? *direction : projectile_look(h, a, from, staff);
    const double speed = flight_speed(atk, siege, power);
    const auto velocity = aim * speed + (siege ? h3::Vec{} : launch_carry(h, a, from, speed));
    if (!siege && !atk.magical && atk.trajectory == Trajectory::Arc)
        return make_arrow(h, a, atk, from, velocity, power);
    const double reach = atk.reach(a.values) * (siege || atk.magical ? 1. : std::lerp(.55, 1., power));
    const double range = std::min({reach, h.radius() * (h.spherical() ? 2. : 3.), speed * 5});
    const double duration = std::max(.0001, range / speed);
    if (atk.trajectory == Trajectory::Geodesic)
        return make_projectile(h, a, atk, from, h.exp(from, velocity * duration), duration, 0, siege, power);
    const auto base = h.ground(from), up = h.frame(from).up;
    const double vertical = h.dot(velocity, up);
    const auto ground_direction = h.transport(from, base, velocity - up * vertical);
    const double gravity = atk.arc * (siege || atk.magical ? 1. : std::pow(atk.flight_speed / speed, 2));
    const double arc = std::max(siege ? .6 : .04, range * gravity);
    const auto to = h.exp(base, ground_direction * (duration / h.cosine(h.height(from) / h.radius())));
    // Match the physical look derivative at launch and apply the authored drop.
    return make_projectile(h, a, atk, from, to, duration, arc, siege, power,
                           h.height(from) + vertical * duration - 4 * arc);
}

std::optional<std::pair<double, double>> World::projectile_aim_angles(const Actor &actor, const AttackDef &attack,
                                                                      const Actor &target, double delay) const {
    const auto &space = terrain_.space();
    if (space.dist(actor.position, target.position) > attack.reach(actor.values) + .5)
        return {};
    const auto &weapon = actor.weapon;
    const double power = attack.magical
        ? (weapon.phase == WeaponPhase::Charge ? magic_power(actor, attack, weapon.elapsed + delay) : 0.)
        : (weapon.phase == WeaponPhase::Draw
            ? charge_fraction(std::max(bow_min_draw, weapon.elapsed + delay), bow_draw_time) : 1.);
    const auto shot = aimed_projectile(actor, attack, false, power);
    const double speed = flight_speed(attack, false, power);
    const double height = projectile_aim_height - (target.sneaking ? sneak_crouch : 0.);
    const double distance = space.dist(shot.launch, space.offset(target.position, 0, height, 0));
    const ProjectileLeadSolver solver{space, shot, launch_carry(space, actor, shot.launch, speed), speed};
    const auto lead = solver.intercept(target, height, distance, std::min(1.3, shot.duration), delay);
    if (!lead)
        return {};
    auto direction = space.transport(shot.launch, actor.position, lead->direction);
    if (attack.magical && catalog_.units.at(actor.base).staff_cast) {
        const auto sight = space.offset(actor.position, 0, 1.45, 0);
        const auto aim_point = space.exp(shot.launch, lead->direction * 14.);
        direction = space.transport(sight, actor.position, space.log(sight, aim_point));
    }
    const auto frame = space.frame(actor.position);
    const double east = space.dot(direction, frame.east), north = space.dot(direction, frame.north);
    return std::pair{std::atan2(east, north), std::atan2(space.dot(direction, frame.up), std::hypot(east, north))};
}

Projectile World::player_projectile(const Actor &a, const AttackDef &atk, bool siege, double power,
                                    WeaponAim *aim) const {
    const auto raw = aimed_projectile(a, atk, siege, power);
    const auto &h = terrain_.space();
    const bool staff = !siege && atk.magical && catalog_.units.at(a.base).staff_cast;
    if (aim && staff && !line_of_sight(h.offset(a.position, 0, 1.4, 0), raw.launch)) {
        *aim = {};
        return raw;
    }
    if (a.handle == possessed_ && input_.controller_aim && !input_.cancelled) {
        const auto look = projectile_look(h, a, raw.launch, staff);
        const double speed = flight_speed(atk, siege, power);
        const auto carry = siege ? h3::Vec{} : launch_carry(h, a, raw.launch, speed);
        const double lead_limit = std::min(siege ? 1.3 : .85, raw.duration);
        const ProjectileLeadSolver solver{h, raw, carry, speed};
        struct Candidate {
            const Actor *actor;
            h3::Vec chest;
            double distance, score;
        };
        std::vector<Candidate> candidates;
        for (auto handle : spatial_.query(raw.launch, lead_limit * (speed + h.norm(carry) + 8) + 1, h)) {
            const auto *target = inspect(handle);
            if (!target || relation(a.faction, target->faction) != -1 || !tracks_hostile(a, *target))
                continue;
            const auto chest = h.offset(target->position, 0, projectile_aim_height, 0);
            const auto delta = h.log(raw.launch, chest);
            const double distance = h.norm(delta);
            if (distance <= .5 || h.dot(look, delta) < .7 * distance)
                continue;
            const auto estimated = solver.required_velocity(chest, std::clamp(distance / speed, .0001, lead_limit));
            const double alignment = h.dot(look, estimated) / std::max(.0001, h.norm(estimated));
            if (alignment >= .965)
                candidates.push_back({target, chest, distance, 1 - alignment + distance * .00015});
        }
        const auto count = std::min<std::size_t>(candidates.size(), 4);
        std::partial_sort(candidates.begin(), candidates.begin() + count, candidates.end(),
                          [](const auto &left, const auto &right) {
                              if (left.score != right.score)
                                  return left.score < right.score;
                              return left.actor->handle.ref < right.actor->handle.ref;
                          });
        for (std::size_t i = 0; i < count; ++i) {
            const auto &candidate = candidates[i];
            if ((atk.minimum_range > 0 &&
                 h.dist(raw.from_base, h.ground(candidate.chest)) < atk.minimum_range + raw.radius) ||
                !line_of_sight(raw.launch, candidate.chest))
                continue;
            const auto &target = *candidate.actor;
            const auto lead = solver.intercept(target, projectile_aim_height, candidate.distance, lead_limit);
            if (!lead)
                continue;
            const double t = lead->flight_time;
            const PredictedBody body{target.handle, lead->feet};
            const auto direction = lead->direction;
            // Only catch a near miss. Keep a shot that already reaches the
            // predicted body and never move the camera or extend the shot.
            const double alignment = h.dot(look, direction);
            if (alignment < .9969 || alignment > .99998)
                continue;
            const auto existing = trace_projectile(raw, t + .08, &body, &a);
            const auto current = existing ? aim_contact(existing->body, a.faction, existing->shielded)
                                          : AimContact::None;
            if (current != AimContact::None) {
                if (aim && !siege)
                    *aim = {current, existing->body, {}, existing->position};
                return raw;
            }
            const auto corrected = aimed_projectile(a, atk, siege, power, direction);
            const auto contact = trace_projectile(corrected, t + .08, &body, &a);
            if (contact && contact->body == target.handle && !contact->shielded &&
                (atk.minimum_range == 0 ||
                 h.dist(raw.from_base, h.ground(contact->position)) + 1e-6 >= atk.minimum_range)) {
                if (aim)
                    *aim = {AimContact::Hostile, target.handle, lead->point, contact->position};
                return corrected;
            }
        }
    }
    if (aim && !siege)
        if (const auto contact = trace_projectile(raw, raw.duration * 1.6, nullptr, &a)) {
            const auto kind = aim_contact(contact->body, a.faction, contact->shielded);
            *aim = {kind, kind == AimContact::None ? Handle{} : contact->body, {}, contact->position};
        }
    return raw;
}

bool World::can_receive_healing(const Actor &actor) const {
    return !catalog_.units.at(actor.base).mechanical;
}

Handle World::aimed_ally(const Actor &a, bool ward) const {
    const auto &atk = catalog_.attacks.at(catalog_.units.at(a.base).attack);
    const auto &h = terrain_.space();
    const double reach = std::min(atk.reach(a.values), h.radius() * 3);
    const auto grip = h.offset(a.position, 0, 1.4, 0);
    const auto direction = look_direction(h, a, grip, a.facing_yaw, a.facing_pitch);
    Handle patient;
    double best = reach + 1;
    const double minimum_alignment = ward ? .94 : .7;
    double best_alignment = minimum_alignment;
    const bool precise = ward || atk.hostile_damage > 0;
    for (auto handle : spatial_.query(a.position, reach + 3.05, h)) {
        const auto *candidate = inspect(handle);
        if (!candidate || handle == a.handle || relation(a.faction, candidate->faction) != 1)
            continue;
        if (!ward && (!can_receive_healing(*candidate) ||
                      (candidate->values.health() >= candidate->values.effective(Value::MaxHealth) - .0001 &&
                       healing_absorb(*candidate) <= 0)))
            continue;
        const auto point = h.offset(candidate->position, 0, .9, 0);
        const auto delta = h.log(grip, point);
        const double distance = h.norm(delta);
        const double angle = h.dot(delta, direction) / std::max(.001, distance);
        const bool better = precise ? angle > best_alignment || (angle == best_alignment && distance < best)
                                    : distance < best;
        if (distance <= reach && better && angle >= minimum_alignment &&
            line_of_sight(grip, point)) {
            patient = handle;
            best = distance;
            best_alignment = angle;
        }
    }
    if (!patient && !ward && can_receive_healing(a) &&
        (a.values.health() < a.values.effective(Value::MaxHealth) - .0001 || healing_absorb(a) > 0))
        return a.handle;
    return patient;
}

std::optional<Projectile> World::hostile_radiance(const Actor &caster, const Actor &target, h3::Vec *impact) const {
    const auto &unit = catalog_.units.at(caster.base);
    const auto &attack = catalog_.attacks.at(unit.attack);
    const auto &h = terrain_.space();
    const double range = attack.reach(caster.values);
    if (attack.hostile_damage <= 0 || !can_damage_actor(target, caster.faction) ||
        h.dist(caster.position, target.position) > range ||
        !sees_actor(caster, target))
        return {};
    const auto grip = h.offset(caster.position, 0, 1.4, 0);
    const auto [yaw, pitch] = radiance_angles(h, caster, target);
    const auto from = unit.staff_cast ? staff_cast_pose(h, caster.position, yaw, pitch, true).tip : grip;
    const auto &animal = catalog_.units.at(target.base).animal;
    const auto chest = animal ? animal_body_center(h, *animal, target.position, target.yaw)
                              : h.offset(target.position, 0, target.sneaking ? .82 : 1.05, 0);
    const auto ray = h.log(from, chest);
    const double distance = h.norm(ray);
    if (distance < .02 || distance > range + .35 || !line_of_sight(grip, from))
        return {};
    auto hostile = attack;
    hostile.damage = attack.hostile_damage;
    hostile.building_multiplier = hostile.splash = 0;
    const double travel = std::max(distance, range);
    const auto to = h.exp(from, ray * (travel / distance));
    auto shot = make_projectile(h, caster, hostile, from, to, travel / attack.flight_speed, 0, false, 0);
    const auto contact = trace_projectile(shot, std::min(shot.duration, (distance + .12) / attack.flight_speed),
                                          nullptr, &caster);
    if (!contact || contact->body != target.handle)
        return {};
    if (impact)
        *impact = contact->position;
    return shot;
}

WeaponAim World::radiance_aim(const Actor &actor, std::optional<Projectile> *shot) const {
    const auto &h = terrain_.space();
    const auto &attack = catalog_.attacks.at(catalog_.units.at(actor.base).attack);
    const auto patient = aimed_ally(actor, false);
    const auto grip = h.offset(actor.position, 0, 1.4, 0);
    const auto direction = look_direction(h, actor, grip, actor.facing_yaw, actor.facing_pitch);
    const auto alignment = [&](const Actor &candidate) {
        const auto &animal = catalog_.units.at(candidate.base).animal;
        const auto center = animal ? animal_body_center(h, *animal, candidate.position, candidate.yaw)
                                   : h.offset(candidate.position, 0, 1.05, 0);
        const auto delta = h.log(grip, center);
        return h.dot(delta, direction) / std::max(.001, h.norm(delta));
    };
    double threshold = .965;
    if (const auto *ally = inspect(patient); ally && patient != actor.handle)
        threshold = std::max(threshold, alignment(*ally));
    std::array<std::pair<double, const Actor *>, 4> candidates{};
    const double range = attack.reach(actor.values);
    for (auto handle : spatial_.query(actor.position, range, h)) {
        const auto *enemy = inspect(handle);
        if (!enemy || !can_damage_actor(*enemy, actor.faction) || !tracks_hostile(actor, *enemy) ||
            h.dist(actor.position, enemy->position) > range)
            continue;
        auto candidate = std::pair{alignment(*enemy), enemy};
        if (candidate.first <= threshold)
            continue;
        for (auto &slot : candidates)
            if (candidate.first > slot.first)
                std::swap(slot, candidate);
    }
    for (const auto &[score, enemy] : candidates) {
        if (score <= threshold || !enemy)
            break;
        h3::Vec impact;
        if (auto bolt = hostile_radiance(actor, *enemy, &impact)) {
            if (shot)
                *shot = std::move(bolt);
            return {aim_contact(enemy->handle, actor.faction, false), enemy->handle, {}, impact};
        }
    }
    if (const auto *ally = inspect(patient)) {
        auto aim = WeaponAim{AimContact::Ally, patient, {}};
        if (ally != &actor)
            aim.point = h.offset(ally->position, 0, .9, 0);
        return aim;
    }
    return {};
}

void World::spend_cast(Actor &a, double cost) {
    if (cost > 0) {
        if (!a.god)
            a.values.spend_mana(cost);
        a.mana_delay = 2.5;
        combat_reward(a.weapon.learning_credit ? a.weapon.learning_credit : combat_credit(a),
                      static_cast<float>(-.0015 * cost));
    }
    a.attack_flash = .3;
}

const AttackDef *World::extra_ability(const UnitDef &unit, unsigned slot) const {
    if (slot >= unit.extra_abilities.size() || unit.extra_abilities[slot].empty())
        return nullptr;
    const auto it = catalog_.attacks.find(unit.extra_abilities[slot]);
    return it != catalog_.attacks.end() && it->second.mode == AttackMode::Projectile ? &it->second : nullptr;
}

bool World::extra_ability_ready(const Actor &actor, unsigned slot, const AttackDef &attack) const {
    return combat && actor.values.alive() && actor.weapon.phase == WeaponPhase::Idle && !actor.airborne &&
           actor.guard_raise <= .4 && !actor.action_disabled(time()) && actor.guard_broken_until <= time() &&
           actor.ability_ready_at[slot] <= time() &&
           (attack.mana_cost == 0 || (actor.values.has_mana() &&
               (actor.god || actor.values.mana() + 1e-9 >= attack.mana_cost)));
}

bool World::cast_extra_ability(Actor &actor, unsigned slot, Handle target, bool planned) {
    if (slot >= extra_ability_slots)
        return false;
    if (interrupt_mount_for_action(actor))
        return false;
    if (const auto *ability = class_ability(catalog_.units.at(actor.base), slot))
        return cast_class_ability(actor, slot, *ability, target, planned);
    const auto *attack = extra_ability(catalog_.units.at(actor.base), slot);
    if (!attack || !extra_ability_ready(actor, slot, *attack))
        return false;
    const auto &space = terrain_.space();
    const double yaw = actor.facing_requested ? actor.facing_yaw : actor.yaw;
    const double pitch = actor.facing_requested ? actor.facing_pitch : 0.;
    const bool staff = attack->magical && catalog_.units.at(actor.base).staff_cast;
    const auto sight = space.offset(actor.position, 0, 1.45, 0);
    const auto from = staff ? staff_cast_pose(space, actor.position, yaw, pitch, false).tip : sight;
    const auto aim = look_direction(space, actor, sight, yaw, pitch);
    const auto direction = staff ? space.unit(space.log(from, space.exp(sight, aim * 14))) : aim;
    auto shot = aimed_projectile(actor, *attack, false, 0, direction);
    if (!launch_combat_projectile(actor, *attack, std::move(shot), false, false, 0, combat_credit(actor)))
        return false;
    actor.ability_ready_at[slot] = time() + attack->cooldown * actor.values.effective(Value::CooldownMultiplier);
    spend_cast(actor, attack->mana_cost);
    if (actor.sneaking)
        reveal_sneak(actor, {});
    return true;
}

bool World::use_ability(Handle source, AbilitySlot slot, Handle target) {
    auto *actor = entities_.get(source);
    return actor && cast_extra_ability(*actor, static_cast<unsigned>(slot), target);
}

bool World::launch_combat_projectile(Actor &actor, const AttackDef &attack, Projectile shot, bool support, bool siege,
                                     double power, combat_ai::Credit credit) {
    const auto &space = terrain_.space();
    if (!siege && attack.magical && catalog_.units.at(actor.base).staff_cast &&
        !line_of_sight(space.offset(actor.position, 0, 1.4, 0), shot.launch))
        return false;
    if (projectiles_.size() >= limits::projectiles) {
        ++stats_.projectile_overflow;
        return false;
    }
    if (attack.minimum_range > 0 && trace_siege(shot, attack.minimum_range, false).too_close)
        return false;
    const auto from = shot.launch;
    // Preserve the actual release strength. By the time a launch observer
    // runs, the actuator clock has already advanced one simulation step.
    shot.charge_fraction = !support && (attack.magical || shot.ballistic()) ? power : 0.;
    if (shot.arrow() && attack.id == catalog_.units.at(actor.base).attack &&
        actor.primed_arrow && actor.primed_arrow_until > time()) {
        shot.class_ability = actor.primed_arrow;
        shot.damage = std::min(shot.damage, actor.primed_arrow->amount * actor.values.effective(Value::DamageMultiplier));
        actor.primed_arrow_until = 0;
        actor.primed_arrow = nullptr;
    }
    actor.camouflage_quiet_until = time() + combat_number(catalog_, "stealth.quiet_time", 3.);
    if (actor.camouflage_until)
        reveal_sneak(actor, {});
    shot.learning_credit = credit;
    if (siege)
        combat_reward(credit, -.035f);
    shot.audio_id = ++audio_sequence_;
    // A released shot with a clear path to a hostile is a commitment even
    // while it is in flight. Use native collision and a short forecast.
    if (shot.damage > 0)
        if (const auto contact = trace_projectile(shot, limits::projectile_threat_seconds, nullptr, &actor))
            note_combat_commitment(actor, contact->body);
    projectiles_.push_back(std::move(shot));
    ++stats_.shots;
    if (flight_observer_ && combat && !siege)
        flight_observer_(projectiles_.back(), ProjectileOutcome::Launch);
    if (combat_drill_)
        combat_drill_->attempt(*this, actor, credit);
    if (attack.magical && power > .001)
        ++stats_.charged_shots;
    stats_.peak_projectiles = std::max(stats_.peak_projectiles, projectiles_.size());
    const auto cue = support && attack.sound == "core:heal" ? "radiance-launch" :
                     attack.sound == "core:siege" ? "siege-arm-stop" :
                     attack.sound == "core:bow" ? "bowstring-tail" :
                     attack.sound == "core:magic" ? "arcane-release" : "";
    if (support)
        begin_ability_gesture(actor, AbilityKind::Radiance);
    feedback(support ? "core:magic" : attack.sound, from, support ? Feedback::Radiance :
             attack.magical ? Feedback::Magic : siege ? Feedback::Siege : Feedback::Arrow,
             actor.faction, cue);
    return true;
}

bool World::fire_attack(Actor &a, Handle requested, bool aimed, bool planned_ai, double power, bool keep_only,
                        bool policy_aimed) {
    if (!combat || a.cooldown > 1e-9)
        return false;
    const auto &def = catalog_.units.at(a.base);
    const auto &atk = catalog_.attacks.at(def.attack);
    const auto &h = terrain_.space();
    if (atk.mode == AttackMode::Melee)
        return false;
    const bool support = atk.mode == AttackMode::Heal, siege = def.has(Capability::Siege);
    const double attack_range = atk.reach(a.values);
    const double cost = atk.mana_cost * (atk.magical && !support ? 1 + magic_charge_cost * power : 1.);
    if (cost > 0 && (!a.values.has_mana() || (!a.god && a.values.mana() + 1e-9 < cost))) {
        if (a.controller == Controller::Player && (primary_pressed_ || primary_released_))
            sound("cast-no-mana", {});
        return false;
    }
    auto launch = [&](Projectile shot) {
        const auto credit = a.weapon.learning_credit ? a.weapon.learning_credit : combat_credit(a);
        return launch_combat_projectile(a, atk, std::move(shot), support, siege, power, credit);
    };
    auto finish = [&]() {
        a.cooldown = atk.cooldown * a.values.effective(Value::CooldownMultiplier);
        spend_cast(a, cost);
        return true;
    };
    if (aimed && !support) {
        if (!launch(a.controller == Controller::Player ? player_projectile(a, atk, siege, power)
                                                       : aimed_projectile(a, atk, siege, power)))
            return false;
        a.target = {};
        return finish();
    }
    if (policy_aimed && aimed && atk.hostile_damage > 0) {
        auto hostile = atk;
        hostile.damage = atk.hostile_damage;
        hostile.building_multiplier = hostile.splash = 0;
        const auto from = def.staff_cast ? staff_cast_pose(h, a.position, a.facing_yaw, a.facing_pitch, true).tip
                                         : h.offset(a.position, 0, 1.4, 0);
        const double travel = std::min(attack_range, h.radius() * (h.spherical() ? 2. : 3.));
        const auto direction = projectile_look(h, a, from, def.staff_cast);
        auto bolt = make_projectile(h, a, hostile, from, h.exp(from, direction * travel),
                                    travel / atk.flight_speed, 0, false, 0);
        const auto *ally = inspect(aimed_ally(a, false));
        if (ally) {
            const auto contact = trace_projectile(bolt, bolt.duration, nullptr, &a);
            const auto *hit = contact ? inspect(contact->body) : nullptr;
            const auto ally_point = h.offset(ally->position, 0, .9, 0);
            if (!hit || relation(a.faction, hit->faction) != -1 ||
                (ally != &a && h.dist(from, ally_point) <= h.dist(from, contact->position)))
                requested = ally->handle;
        }
        if (!requested) {
            if (!launch(std::move(bolt)))
                return false;
            a.weapon = {WeaponPhase::Recover, 0, a.facing_yaw, a.facing_pitch, a.position, {}};
            ++stats_.radiance_shots;
            return finish();
        }
    }
    std::optional<Projectile> radiant_bolt;
    Handle target = aimed ? (policy_aimed && atk.hostile_damage > 0 ? requested :
                             atk.hostile_damage > 0 ? radiance_aim(a, &radiant_bolt).target : aimed_ally(a, false))
                          : requested ? requested : a.target;
    auto *other = entities_.get(target);
    const auto *prop_target = static_object(target);
    if (prop_target && (!prop_target->damageable || !prop_target->enabled || prop_target->health <= 0 ||
                        relation(a.faction, prop_target->faction) != -1)) prop_target = nullptr;
    if (support && !aimed && requested && other && relation(a.faction, other->faction) == 1 &&
        !can_receive_healing(*other))
        return false;
    if (atk.hostile_damage > 0 && other && can_damage_actor(*other, a.faction)) {
        if (!aimed)
            radiant_bolt = hostile_radiance(a, *other);
        if (!radiant_bolt || !launch(std::move(*radiant_bolt)))
            return false;
        const auto [yaw, pitch] = radiance_angles(h, a, *other);
        a.weapon = {WeaponPhase::Recover, 0, yaw, pitch, a.position, target};
        a.target = target;
        ++stats_.radiance_shots;
        return finish();
    }
    const auto too_close = [&](h3::Vec point) {
        return atk.minimum_range > 0 && h.dist(h.ground(a.position), h.ground(point)) < atk.minimum_range;
    };
    if (!aimed && !prop_target && (!other || (support ? relation(a.faction, other->faction) != 1 :
                                        !can_damage_actor(*other, a.faction)) ||
                   h.dist(a.position, other->position) > attack_range || !sees_actor(a, *other) ||
                   too_close(other->position))) {
        if (requested && !keep_only && (planned_ai || (other && too_close(other->position))))
            return false;
        target = planned_ai ? Handle{} : nearest_target(a, support, attack_range, atk.minimum_range);
        other = entities_.get(target);
    }
    if (support) {
        const auto grip = h.offset(a.position, 0, 1.4, 0);
        if (!other || !can_receive_healing(*other) ||
            (!aimed && !line_of_sight(grip, h.offset(other->position, 0, .9, 0)))) {
            if (a.controller == Controller::Player && primary_pressed_)
                sound("heal-no-target", {});
            return false;
        }
        double absorbed;
        const double healed = heal_actor(*other, atk.damage * a.values.effective(Value::HealMultiplier), &absorbed, a.handle.ref);
        if (healed <= 0 && absorbed <= 0) {
            if (a.controller == Controller::Player && primary_pressed_)
                sound("heal-no-target", {});
            return false;
        }
        faction_stats_[a.faction].healing += healed;
        if(combat_drill_) {
            auto receipt=combat_credit(a);receipt.source=a.handle.ref;
            combat_drill_->healed(*this,receipt,target,healed);
        }
        if (const auto credit = combat_credit(a); credit)
            record_combat_heal(target, other->values.effective(Value::MaxHealth), healed, absorbed, credit);
        ++stats_.heals;
        if (healed > 0)
            combat_text(h.offset(other->position, 0, 1.95, 0), target, CombatTextKind::Healing, healed);
        a.target = target;
        const auto patient = h.offset(other->position, 0, .9, 0);
        const bool self = other == &a;
        begin_ability_gesture(a, AbilityKind::Radiance, .64);
        feedback(atk.sound, other->position, Feedback::Heal, a.faction,
                 atk.sound == "core:heal" ? (self ? "heal-self" : "heal-arrival") : "", target);
        const auto emitter = def.staff_cast ? staff_cast_pose(h, a.position, a.yaw, staff_pitch(a, a.weapon), true).tip
                                            : grip;
        if (!self && atk.sound == "core:heal") {
            sound("heal-start", emitter, .82f);
            sound("heal-fade", patient, .46f, .62f);
        }
        if (healing_links_.size() >= 64)
            healing_links_.erase(healing_links_.begin());
        healing_links_.push_back({emitter, patient, 0, .65, self || atk.sound != "core:heal" ? 0 : ++audio_sequence_,
                                  a.handle, target});
        return finish();
    }

    const WorldObject *fort = nullptr;
    h3::Vec fort_aim{};
    if (prop_target && !support) {
        const auto elevated = h.lift(h.ground(a.position), h.height(prop_target->position) + std::min(5., prop_target->height * .5));
        const auto point = closest_body_point(*prop_target, h, elevated);
        if (h.dist(a.position, point) > attack_range + .3 || too_close(point)) return false;
        fort = prop_target; fort_aim = point;
    }
    if (!fort && (!other || (siege && !requested)))
        for (auto &f : fortresses_)
            if ((!keep_only || f.handle == requested) && !f.ruined && relation(a.faction, f.faction) == -1 &&
                h.dist(a.position, f.position) <= attack_range + f.body.collision_bound) {
                const auto point = closest_body_point(f.body, h, h.offset(a.position, 0, 1.1, 0));
                if (h.dist(a.position, point) <= attack_range + .3 && !too_close(point)) {
                    fort = &f.body;
                    fort_aim = point;
                    break;
                }
            }
    if (!other && !fort)
        return false;
    const auto aim = fort ? fort_aim : other->position;
    const auto *animal = other && !fort && catalog_.units.at(other->base).animal ?
                             &*catalog_.units.at(other->base).animal : nullptr;
    const auto center = animal ? animal_body_center(h, *animal, aim, other->yaw)
                               : fort ? aim : h.offset(aim, 0, 1, 0);
    if (!siege && !line_of_sight(h.offset(a.position, 0, 1.6, 0), center,
                               fort ? fort->handle : Handle{}))
        return false;
    const auto v = h.log(a.position, aim);
    const auto f = h.frame(a.position);
    const bool turn_to_target = h.norm(v) > .01 && (a.controller != Controller::Player || !a.facing_requested);
    const double target_yaw = turn_to_target ? std::atan2(h.dot(v, f.east), h.dot(v, f.north)) : a.yaw;
    const double staff_yaw = has_staff_action(a.weapon) ? a.weapon.yaw : target_yaw;
    const auto from = !siege && atk.magical && def.staff_cast
                          ? staff_cast_pose(h, a.position, staff_yaw, staff_pitch(a, a.weapon), false).tip
                          : h.offset(a.position, 0, siege ? 2.4 : 1.45, 0);
    const double speed = flight_speed(atk, siege, power);
    auto predicted = aim;
    if (other && !fort) {
        const double lead = std::min(siege ? .7 : .6, h.dist(from, aim) / speed);
        const auto point = h.exp(aim, other->velocity_tangent * lead);
        predicted = animal ? point : walking_surface(point, aim, catalog_.units.at(other->base).radius).value_or(point);
    }
    auto to = animal ? animal_body_center(h, *animal, predicted, other->yaw)
                     : fort ? predicted : h.offset(predicted, 0, siege ? .15 : 1.0, 0);
    const double d = h.dist(from, to);
    if (atk.trajectory == Trajectory::Geodesic) {
        const double distance = std::max(d, std::min(attack_range, speed * 5));
        if (d > 1e-6 && distance > d)
            to = h.exp(from, h.log(from, to) * (distance / d));
        if (!launch(make_projectile(h, a, atk, from, to, std::clamp(distance / speed, .01, 5.), 0, siege, power)))
            return false;
    } else if (!siege && !atk.magical) {
        const auto ground = h.ground(from);
        const auto horizontal = h.transport(ground, from, h.log(ground, h.ground(to))) * h.normal_scale(from);
        const double height = h.height(to) - h.height(from), gravity = ballistic_gravity(atk);
        const double distance_squared = h.dot(horizontal, horizontal) + height * height;
        const double b = speed * speed - gravity * height;
        const double discriminant = b * b - gravity * gravity * distance_squared;
        if (distance_squared < 1e-8 || b <= 0 || discriminant < 0)
            return false;
        // The shorter positive time gives the low arc at the authored speed.
        const double t = std::sqrt(2 * distance_squared / (b + std::sqrt(discriminant)));
        const auto velocity = horizontal * (1 / t) + h.up(from) * (height / t + gravity * t * .5);
        if (!launch(make_arrow(h, a, atk, from, velocity, power)))
            return false;
    } else {
        const double arc = std::max(siege ? .6 : .04, d * atk.arc);
        if (!launch(make_projectile(h, a, atk, from, to, std::clamp((d + arc * 1.1) / speed, .09, 5.), arc, siege, power)))
            return false;
    }
    a.target = fort ? Handle{} : target;
    return finish();
}

void World::penalize_projectile(const Projectile &p, ProjectileOutcome outcome) {
    if (!combat || p.siege)
        return;
    if (flight_observer_) flight_observer_(p, outcome);
    if (combat_drill_)
        combat_drill_->projectile_resolved(p.source, false);
    const float scale = combat_drill_ ? combat_drill_->miss_scale(p.source) : 1.f;
    if (outcome == ProjectileOutcome::Shield) {
        ++stats_.projectile_arrows_shielded;
        // An arrow on a shield can wear down guard or spend absorption.
        combat_reward(p.learning_credit, -.004f);
    } else if (p.magical) {
        if (outcome == ProjectileOutcome::Expired)
            ++stats_.projectile_magic_expired;
        else
            ++stats_.projectile_magic_missed;
        penalize_combat_miss(p.learning_credit, .04f * scale);
    } else {
        ++stats_.projectile_arrows_missed;
        penalize_combat_miss(p.learning_credit, .035f * scale);
    }
}

void World::impact(const Projectile &p, const FlightContact &contact, h3::Vec velocity) {
    const auto &h = terrain_.space();
    if (combat && p.shielded) {
        if (p.arrow())
            if (auto *defender = entities_.get(p.direct_hit))
                defender->arrow_shield_hit_tick = stats_.ticks;
        if (catch_shield(p.direct_hit, p.position, p.damage, p.damage_type, p.faction, p.source, p.previous))
            retain_projectile(p, velocity, &contact);
        penalize_projectile(p, ProjectileOutcome::Shield);
        return;
    }
    if (!p.siege)
        retain_projectile(p, velocity, &contact);
    if (!combat)
        return;
    const auto *direct = inspect(p.direct_hit);
    const bool direct_siege = direct && catalog_.units.at(direct->base).has(Capability::Siege);
    const auto struck_armor = direct ? direct->armor : ArmorType::Unarmored;
    std::optional<ArmorType> material;
    bool reached_hostile = false;
    bool hit_drill_target = false;
    const auto record_target = [&](Handle target) {
        hit_drill_target |= combat_drill_ && !p.siege && combat_drill_->scores_projectile_target(p.source, target);
    };
    // Stones need physical body contact. Their impact footprint still damages
    // structures, and the subsequent roll owns its own swept contacts.
    if (!p.siege && p.splash > .1) {
        for (auto target : spatial_.query(p.position, p.splash + 2, h))
            if (auto *a = entities_.get(target); a && can_damage_actor(*a, p.faction)) {
                const auto &animal = catalog_.units.at(a->base).animal;
                const auto center = animal ? animal_body_center(h, *animal, a->position, a->yaw)
                                           : h.offset(a->position, 0, .9, 0);
                const double d = h.dist(center, p.position);
                if (d < p.splash && line_of_sight(p.position, center)) {
                    const auto armor = a->armor;
                    if (strike_actor(target, p.damage * (.4 + .6 * (1 - d / p.splash)), p.damage_type,
                                     p.faction, p.source, p.position, 0, p.learning_credit, true)) {
                        record_target(target);
                        reached_hostile |= !animal;
                        if (!material || target == p.direct_hit)
                            material = armor;
                        ++stats_.hits;
                    }
                }
            }
    } else if (auto *a = entities_.get(p.direct_hit); a && can_damage_actor(*a, p.faction)) {
        const auto armor = a->armor;
        if (strike_actor(p.direct_hit, p.damage, p.damage_type, p.faction, p.source, p.previous, 0, p.learning_credit, true)) {
            record_target(p.direct_hit);
            projectile_class_contact(p);
            reached_hostile = !catalog_.units.at(a->base).animal;
            material = armor;
            ++stats_.hits;
        }
    }
    const auto nearby = structures_.query(p.position, p.splash > 0 ? p.splash * 2 + .1 : .1);
    for (const auto *object : nearby)
        if (p.direct_hit == object->handle ||
            (p.splash > .1 && object_overlap(*object, h, p.position, p.splash, p.splash))) {
            const double damage = p.damage * p.building_multiplier;
            if (strike_fortress(object->handle, damage, p.damage_type, p.faction, p.source, p.learning_credit)) {
                reached_hostile |= damage > 0;
                if (!material || p.direct_hit == object->handle)
                    material = armor(object->handle);
            }
        }
    if (!reached_hostile)
        penalize_projectile(p, ProjectileOutcome::Miss);
    else if (!p.siege) {
        if (flight_observer_) flight_observer_(p, ProjectileOutcome::Hit);
        if (combat_drill_) combat_drill_->projectile_resolved(p.source, hit_drill_target);
    }
    using M = AcousticMaterial;
    const auto surface = p.material;
    const bool wood = surface == M::Wood || surface == M::Barrel || surface == M::Furniture;
    const bool stone = surface == M::Stone || surface == M::Crypt || surface == M::Paving ||
                       surface == M::Stairs || surface == M::Grave;
    std::string_view cue;
    if (p.siege && p.impact_sound == "core:stone_crack") {
        cue = direct_siege ? "siege-stone-catapult" : direct ? "siege-stone-soldier" :
              surface == M::Bridge || surface == M::Rail ? "siege-stone-bridge" :
              surface == M::Water ? "siege-stone-water" : surface == M::Mud ? "siege-stone-mud" :
              wood ? "siege-stone-timber" : surface == M::Stone ? "siege-stone-wall" :
              stone ? "siege-stone-paving" : surface == M::Road ? "siege-stone-dirt" : "siege-stone-turf";
    } else if (p.magical && p.visual == "core:radiance_bolt") {
        cue = "radiance-impact";
    } else if (p.magical && p.impact_sound == "core:arcane_pop") {
        cue = direct ? "arcane-hit-body" : wood ? "arcane-hit-wood" : "arcane-hit-stone";
    } else if (p.impact_sound == "core:arrow_stop") {
        cue = direct ? (struck_armor >= ArmorType::Heavy ? "arrow-hit-plate" : "arrow-hit-body") :
              wood ? "arrow-hit-timber" : stone || surface == M::Rail || surface == M::Bridge ?
              "arrow-hit-stone" : "arrow-hit-earth";
    }
    impact_feedback(p.impact_sound, p.siege ? std::nullopt : material, p.position,
                    p.magical ? Feedback::Magic : p.siege ? Feedback::Stone : Feedback::Impact, p.faction, cue);
}
} // namespace curved
