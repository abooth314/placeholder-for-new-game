#include "sim/world.hpp"
#include "sim/animals.hpp"
#include "sim/weapon.hpp"
#include <cmath>
#include <numbers>

namespace curved {
namespace {
h3::Vec flight_point(const h3::Space &h, const Projectile &p, h3::Vec direction, double t) {
    if (p.trajectory == Trajectory::Geodesic)
        return h.exp(p.launch, direction * t);
    if (h.spherical() && p.ballistic()) {
        const double angle = h.norm(direction) * t / h.radius();
        if (angle > std::numbers::pi)
            direction = direction * (std::remainder(angle, 2 * std::numbers::pi) / angle);
    }
    return h.lift(h.exp(p.from_base, direction * t),
                  std::lerp(p.from_height, p.to_height, t) + 4 * p.arc * t * (1 - t));
}
double lifetime(const h3::Space &h, const Projectile &p) {
    if (p.ballistic())
        return p.duration;
    const double fraction = p.siege || p.trajectory == Trajectory::Geodesic ? 1 : 1.6;
    if (!h.spherical() || p.trajectory == Trajectory::Geodesic)
        return p.duration * fraction;
    // The normal lift stops short of a pole, where its ground position and
    // yaw cease to be defined. Find the first crossing of the height bounds.
    const double limit = std::max(std::abs(p.from_height), 1.54 * h.radius());
    const double drop = 4 * p.arc;
    const double rise = p.to_height - p.from_height + drop;
    const double above = limit - p.from_height, below = limit + p.from_height;
    double end = fraction;
    const double peak = rise * rise - 4 * drop * above;
    if (rise > 0 && peak >= 0)
        end = std::min(end, 2 * above / (rise + std::sqrt(peak)));
    const double descent = std::sqrt(rise * rise + 4 * drop * below) - rise;
    if (descent > 0)
        end = std::min(end, 2 * below / descent);
    else if (below == 0 && drop > 0)
        end = std::min(end, rise / drop);
    return p.duration * end;
}
h3::Vec flight_tangent(const h3::Space &h, const Projectile &p, h3::Vec direction, h3::Vec point, double t) {
    if (p.trajectory == Trajectory::Geodesic)
        return h.transport(p.launch, point, direction);
    const auto base = h.ground(point);
    auto horizontal = direction;
    if (h.spherical()) {
        // Differentiate the ground great circle directly, including at its antipode.
        const double length = h.norm(direction), angle = length * t / h.radius();
        horizontal = direction * std::cos(angle) - p.from_base * (length * std::sin(angle));
    } else
        horizontal = h.transport(p.from_base, base, direction);
    horizontal = horizontal * h.cosine(h.height(point) / h.radius());
    return h.transport(base, point, horizontal) +
           h.up(point) * (p.to_height - p.from_height + 4 * p.arc * (1 - 2 * t));
}

constexpr std::array mesh_limbs{ArrowPart::LegOne, ArrowPart::LegTwo, ArrowPart::MeshArm};
struct ArrowLimbs {
    const VisualRecipe &visual;
    std::array<PartPose, mesh_limbs.size()> mesh;
    std::optional<PartPose> right, left;
    bool has_legs;

    ArrowLimbs(const h3::Space &h, const Catalog &catalog, const Actor &actor, const UnitDef &unit,
               h3::Vec position, double time)
        : visual(catalog.visuals.at(unit.appearance)),
          has_legs(std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto &part) {
              const auto limb = mesh_arrow_part(part.motion);
              return limb == ArrowPart::LegOne || limb == ArrowPart::LegTwo;
          })) {
        const auto &attack = catalog.attacks.at(unit.attack);
        const auto style = weapon_style(unit, attack);
        const auto pose = actor_mesh_pose(h, actor, style, position, actor.yaw, actor.walk, 0, time);
        const auto frame = h.frame(pose.position, pose.yaw);
        for (std::size_t i = 0; i < mesh.size(); ++i)
            mesh[i] = mesh_part_pose(pose, frame, mesh_limbs[i]);
        if (unit.rigged && style != WeaponStyle::Siege) {
            const RigFrame rig{h, pose.position, actor.weapon.phase == WeaponPhase::Blade
                                                     ? h.frame(pose.position, actor.weapon.yaw) : frame};
            const auto arms = world_arms(actor, unit, attack, rig, pose.yaw, std::sin(pose.walk) * pose.moving,
                                        actor.weapon.elapsed, time);
            right = segment_pose(rig, rig.at(-.43, 1.53, -.02), arms.right);
            left = segment_pose(rig, rig.at(.43, 1.53, -.02), arms.left);
        }
    }

    std::optional<ArrowPart> contact(const h3::Space &h, h3::Vec point, double height, double radius) const {
        const auto arm_hit = [&](const std::optional<PartPose> &arm) {
            if (!arm)
                return false;
            const auto [x, y, z] = arm->coordinates(h, point);
            const double pad = radius / arm->scale;
            const double along = z - std::clamp(z, 0., 1.04);
            const double thickness = (z > .68 ? .115 : .14) + pad;
            return x * x + y * y + along * along <= thickness * thickness;
        };
        if (height > .7 && height < 1.85) {
            if (arm_hit(right))
                return ArrowPart::RightArm;
            if (arm_hit(left))
                return ArrowPart::LeftArm;
        }
        const auto p = mesh.front().coordinates(h, point);
        const double pad = radius / mesh.front().scale;
        for (std::size_t i = 0; i < mesh.size(); ++i) {
            const auto rest = mesh[i].unpose(p);
            for (const auto &part : visual.parts) {
                if (mesh_arrow_part(part.motion) != mesh_limbs[i])
                    continue;
                bool inside = true;
                for (std::size_t axis = 0; axis < rest.size(); ++axis) {
                    const double half = (part.primitive == Primitive::Box ? .5 : 1.) * part.size[axis];
                    const double lo = part.primitive == Primitive::Beam ? std::min(part.center[axis], part.end[axis])
                                                                        : part.center[axis];
                    const double hi = part.primitive == Primitive::Beam ? std::max(part.center[axis], part.end[axis])
                                                                        : part.center[axis];
                    inside &= rest[axis] >= lo - half - pad && rest[axis] <= hi + half + pad;
                }
                if (inside)
                    return mesh_limbs[i];
            }
        }
        return {};
    }
};

} // namespace

ProjectilePose projectile_pose(const h3::Space &h, const Projectile &p, double alpha) {
    if (p.stone) {
        const auto point = alpha >= 1 ? p.position : h.interpolate(p.previous, p.position, alpha);
        const auto direction = h.unit(h.transport(p.position, point, p.stone->direction));
        return {point, direction, std::lerp(p.stone->previous_spin, p.stone->spin, alpha)};
    }
    const double t = std::lerp(std::max(0., p.age - limits::step), p.age, alpha) / p.duration;
    const auto flight = p.flight;
    const auto point = alpha >= 1 ? p.position : flight_point(h, p, flight, t);
    const auto tangent = flight_tangent(h, p, flight, point, t);
    return {point, h.norm(tangent) > 1e-8 ? h.unit(tangent) : h.frame(point).north};
}

std::optional<World::CombatProjectile> World::incoming_projectile(const Actor &actor, bool confirm_contact) const {
    if (projectiles_.empty())
        return {};
    const auto &space = terrain_.space();
    const double crouch = actor.sneaking ? sneak_crouch : 0.;
    const auto chest = space.offset(actor.position, 0, .95 - crouch, 0);
    const auto eye = space.offset(actor.position, 0, 1.55 - crouch, 0);
    const double radius = catalog_.units.at(actor.base).radius;
    const double bound = space.distance_limit(24.01);
    std::optional<CombatProjectile> nearest;
    for (const auto &p : projectiles_) {
        if (p.stone || relation(p.faction, actor.faction) != -1 || space.distance_key(p.position, chest) > bound ||
            space.dist(p.position, chest) > 24.)
            continue;
        const auto relative = space.log(chest, p.position);
        const auto velocity = space.transport(p.position, chest,
            flight_tangent(space, p, p.flight, p.position, p.age / p.duration)) * (1 / p.duration);
        const double speed2 = space.dot(velocity, velocity);
        if (speed2 < .1)
            continue;
        const double eta = -space.dot(relative, velocity) / speed2;
        if (eta <= 0 || eta > limits::projectile_threat_seconds || (nearest && eta >= nearest->time))
            continue;
        const double miss = space.norm(relative + velocity * eta);
        if (miss > radius + 1.3 || !line_of_sight(eye, p.position))
            continue;
        if (confirm_contact) {
            if (p.damage <= 0)
                continue;
            const auto contact = trace_projectile(p, p.age + limits::projectile_threat_seconds);
            if (!contact || contact->body != actor.handle)
                continue;
        }
        nearest = CombatProjectile{p.position, eta, miss, p.source, p.faction};
    }
    return nearest;
}

std::optional<World::FlightContact> World::sweep_projectile(const Projectile &p, h3::Vec direction, h3::Vec from,
                                                          h3::Vec destination, double begin, double end,
                                                          bool count, const PredictedBody *predicted,
                                                          const Actor *observer) const {
    const auto &h = terrain_.space();
    const auto midpoint = h.interpolate(from, destination, .5);
    const double distance = h.dist(from, destination);
    auto nearby_bodies = spatial_.query(midpoint, distance * .5 + 4, h);
    if (predicted && std::find(nearby_bodies.begin(), nearby_bodies.end(), predicted->handle) == nearby_bodies.end() &&
        h.dist(midpoint, predicted->position) <= distance * .5 + 4)
        nearby_bodies.push_back(predicted->handle);
    const auto nearby_structures = structures_.query(midpoint, distance * .5 + p.radius * 3 + .08);
    const auto *shooter = inspect(resolve(p.source));
    const int samples = std::max(1, static_cast<int>(std::ceil(distance / .08)));
    struct Body {
        Handle handle;
        h3::Vec position;
        h3::Frame frame{};
        double top, radius_squared;
        const Actor *actor;
        const UnitDef *unit;
        bool prepared = false;
        std::optional<NativeShield> shield;
        std::optional<ArrowLimbs> limbs;
    };
    std::vector<Body> bodies;
    bool bodies_ready = false;
    auto previous = from;
    double previous_t = begin;
    for (int sample = 1; sample <= samples; ++sample) {
        const double t = std::lerp(begin, end, static_cast<double>(sample) / samples);
        const auto point = flight_point(h, p, direction, t);
        if ((p.ballistic() || t > .01) && terrain_.solid_at(point, p.radius))
            return FlightContact{point, {}, false, count ? ground_material(point) : AcousticMaterial::Grass, t};
        for (const auto *object : nearby_structures) {
            queries_.projectile_structure_narrow += count;
            AcousticMaterial material = AcousticMaterial::Stone;
            if (object_overlap(*object, h, point, p.radius, p.radius * 2, false, count ? &material : nullptr))
                return FlightContact{point, object->handle, false, material, t, ArrowPart::Structure};
        }
        if (!bodies_ready) {
            bodies.reserve(nearby_bodies.size());
            for (auto target : nearby_bodies)
                if (const auto *a = inspect(target); a && target.ref != p.source &&
                    // A living pilot overlaps the weapon's native muzzle while
                    // seated. Its reciprocal source-rig seat is part of this
                    // firing body, not an intervening projectile target. Other
                    // passengers and ordinary bodies retain their contacts.
                    !(shooter && shooter->boardable && shooter->driver == target && a->vehicle == shooter->handle) &&
                    (!observer || !a->sneaking || relation(observer->faction, a->faction) == 1 ||
                     (relation(observer->faction, a->faction) == -1 && sees_actor(*observer, *a)))) {
                    const auto &def = catalog_.units.at(a->base);
                    const auto position = predicted && predicted->handle == target ? predicted->position : a->position;
                    const double radius = def.radius * .72 + p.radius;
                    const bool shield = !p.magical && !p.siege && def.has(Capability::Shield) &&
                                        a->guard_broken_until <= time() && relation(p.faction, a->faction) == -1;
                    std::optional<NativeShield> shield_at;
                    if (shield) {
                        const auto &attack = catalog_.attacks.at(def.attack);
                        const auto mesh = actor_mesh_pose(h, *a, weapon_style(def, attack), position, a->yaw, a->walk,
                                                          0, time());
                        shield_at = shield_pose(h, *a, mesh.position, mesh.yaw, time());
                    }
                    bodies.push_back({target, position, {}, def.has(Capability::Siege) ? 1.65 :
                                                             1.45 - (a->sneaking ? sneak_crouch : 0),
                                      radius * radius, a, &def, false, shield_at, {}});
                }
            bodies_ready = true;
        }
        for (auto &body : bodies) {
            queries_.projectile_actor_narrow += count;
            if (const auto &animal = body.unit->animal) {
                if (const auto hit = animal_contact(h, *animal, body.position, body.actor->yaw, previous, point,
                                                    p.radius))
                    return FlightContact{h.interpolate(previous, point, *hit), body.handle, false,
                                         AcousticMaterial::Grass, std::lerp(previous_t, t, *hit)};
                continue;
            }
            if (body.shield)
                if (const auto contact = shield_contact(h, *body.shield, previous, point, p.radius))
                    return FlightContact{h.interpolate(previous, point, *contact), body.handle, true,
                                         AcousticMaterial::Grass, std::lerp(previous_t, t, *contact), ArrowPart::Shield};
            if (!body.prepared) {
                body.frame = h.frame(body.position);
                body.prepared = true;
            }
            const auto v = h.log(body.position, point);
            const double x = h.dot(v, body.frame.east), z = h.dot(v, body.frame.north),
                         y = h.dot(v, body.frame.up);
            const double dy = y - std::clamp(y, .35, body.top);
            const bool core = x * x + z * z + dy * dy < body.radius_squared;
            const double limb_reach = std::max(1.15, body.unit->radius + .25) + p.radius;
            if (p.arrow() && y > -.17 && y < 2.45 && x * x + z * z <= limb_reach * limb_reach &&
                (!core || y < 1.04 || std::abs(x) > .24)) {
                if (!body.limbs)
                    body.limbs.emplace(h, catalog_, *body.actor, *body.unit, body.position, time());
                if (const auto part = body.limbs->contact(h, point, y, p.radius))
                    return FlightContact{point, body.handle, false, AcousticMaterial::Grass, t, *part};
                if (y < .92 && body.limbs->has_legs)
                    continue;
            }
            if (core)
                return FlightContact{point, body.handle, false, AcousticMaterial::Grass, t};
        }
        previous = point;
        previous_t = t;
    }
    return {};
}

std::optional<World::FlightContact> World::trace_projectile(const Projectile &p, double end_time,
                                                          const PredictedBody *predicted, const Actor *observer) const {
    const auto &h = terrain_.space();
    const auto direction = p.flight;
    const double finish = std::min(lifetime(h, p), end_time);
    auto from = p.age > 0. ? p.position : p.launch;
    for (double age = p.age; age < finish;) {
        const double next = std::min(finish, age + limits::step);
        const auto destination = flight_point(h, p, direction, next / p.duration);
        if (auto contact = sweep_projectile(p, direction, from, destination, age / p.duration, next / p.duration,
                                            false, predicted, observer))
            return contact;
        from = destination;
        age = next;
    }
    return {};
}

AimContact World::aim_contact(Handle target, int faction, bool shielded) const {
    if (const auto *actor = inspect(target); actor && can_damage_actor(*actor, faction))
        return catalog_.units.at(actor->base).animal ? AimContact::Neutral :
               shielded ? AimContact::Guarded : AimContact::Hostile;
    for (const auto &fort : fortresses_)
        if (fort.handle == target && !fort.ruined && relation(faction, fort.faction) == -1)
            return AimContact::Hostile;
    return AimContact::None;
}

SiegeAim World::trace_siege(const Projectile &p, double minimum, bool preview, const PredictedBody *predicted) const {
    const auto &h = terrain_.space();
    const auto direction = p.flight;
    const auto ground = h.ground(p.launch);
    const double end_time = lifetime(h, p);
    const auto *observer = preview ? inspect(resolve(p.source)) : nullptr;
    SiegeAim aim;
    aim.end = p.launch;
    if (preview) {
        aim.arc.reserve(static_cast<std::size_t>(std::ceil(end_time / limits::step)) + 1);
        aim.arc.push_back(p.launch);
    }
    for (double age = 0; age < end_time;) {
        const double next = std::min(end_time, age + limits::step);
        const auto destination = flight_point(h, p, direction, next / p.duration);
        const auto contact = sweep_projectile(p, direction, aim.end, destination, age / p.duration, next / p.duration,
                                               false, predicted, observer);
        aim.end = contact ? contact->position : destination;
        aim.range = h.dist(ground, h.ground(aim.end));
        if (preview)
            aim.arc.push_back(aim.end);
        if (contact) {
            aim.contact = true;
            aim.obstacle = contact->body;
            break;
        }
        // An arcing shot's native ground distance is monotone along its
        // support projection, so release validation can stop at the minimum.
        if (!preview && p.trajectory == Trajectory::Arc && aim.range >= minimum)
            break;
        age = next;
    }
    aim.too_close = aim.range + 1e-6 < minimum;
    return aim;
}

void World::update_weapon_aim() {
    siege_aim_.reset();
    rune_aim_.reset();
    weapon_aim_ = {};
    mend_aim_ = ward_aim_ = {};
    judgment_aim_.reset();
    const auto *a = inspect(possessed_);
    if (!a || !combat || input_.cancelled || !a->facing_requested)
        return;
    const auto &def = catalog_.units.at(a->base);
    const auto &attack = catalog_.attacks.at(def.attack);
    if (attack.mode == AttackMode::None)
        return;
    const auto style = weapon_style(def, attack);
    if (def.has(Capability::Rune) && rune_placing_)
        rune_aim_ = preview_rune(*a, false);
    if (style == WeaponStyle::Siege && a->weapon.phase == WeaponPhase::Load && a->weapon.manual_release) {
        const auto shot = player_projectile(*a, attack, true, 1, &weapon_aim_);
        std::optional<PredictedBody> predicted;
        if (weapon_aim_.lead)
            predicted = PredictedBody{weapon_aim_.target,
                                      terrain_.space().offset(*weapon_aim_.lead, 0, -projectile_aim_height, 0)};
        siege_aim_ = trace_siege(shot, attack.minimum_range, true, predicted ? &*predicted : nullptr);
        siege_aim_->held = input_.primary || input_.ability;
        if (siege_aim_->too_close)
            weapon_aim_ = {};
        else if (!predicted)
            weapon_aim_ = {aim_contact(siege_aim_->obstacle, a->faction, false), siege_aim_->obstacle, {}};
    } else if (style == WeaponStyle::Staff) {
        const auto primary = attack.hostile_damage > 0 ? radiance_aim(*a) : WeaponAim{AimContact::Ally, aimed_ally(*a, false), {}};
        mend_aim_ = primary.contact == AimContact::Ally ? primary.target : Handle{};
        if (ward_ready(*a, attack))
            ward_aim_ = aimed_ward(*a);
        if (!input_.secondary && primary.target) {
            weapon_aim_ = primary;
            if (const auto *ally = inspect(primary.target); !attack.hostile_damage && ally && ally != a)
                weapon_aim_.point = terrain_.space().offset(ally->position, 0, .9, 0);
        } else if (input_.secondary && ward_aim_) {
            weapon_aim_ = {AimContact::Ally, ward_aim_, {}};
            if (const auto *ally = inspect(ward_aim_); ally && ally != a)
                weapon_aim_.point = terrain_.space().offset(ally->position, 0, 1.15, 0);
        }
    } else if (style == WeaponStyle::Blade) {
        weapon_aim_ = blade_aim(*a, attack);
        if (def.has(Capability::Judgment) && judgment_ready(*a))
            if (const auto target = trace_judgment(*a, {}, true))
                judgment_aim_ = target->point;
    } else if (style == WeaponStyle::Bow || style == WeaponStyle::Focus) {
        const double power = style == WeaponStyle::Bow
                                 ? (a->weapon.phase == WeaponPhase::Draw
                                        ? charge_fraction(std::max(a->weapon.elapsed, bow_min_draw), bow_draw_time) : 1.)
                                 : (a->weapon.phase == WeaponPhase::Charge ? magic_power(*a, attack, a->weapon.elapsed) : 0.);
        player_projectile(*a, attack, false, power, &weapon_aim_);
    }
}

void World::step_projectiles() {
    const auto &h = terrain_.space();
    for (std::size_t i = 0; i < projectiles_.size();) {
        auto &p = projectiles_[i];
        p.previous = p.position;
        if (p.stone) {
            if (step_siege_stone(p))
                ++i;
            else {
                if (i + 1 != projectiles_.size())
                    p = std::move(projectiles_.back());
                projectiles_.pop_back();
            }
            continue;
        }
        const double begin = p.age / p.duration;
        const double end_time = lifetime(h, p);
        p.age = std::min(end_time, p.age + limits::step);
        const double end = p.age / p.duration;
        const auto direction = p.flight;
        const auto destination = flight_point(h, p, direction, end);
        const auto contact = sweep_projectile(p, direction, p.position, destination, begin, end, true);
        p.position = contact ? contact->position : destination;
        if (contact || p.age >= end_time) {
            auto tangent = flight_tangent(h, p, direction, p.position, contact ? contact->fraction : end);
            if (h.norm(tangent) < 1e-8)
                tangent = h.frame(p.position).north;
            if (contact) {
                p.shielded = contact->shielded;
                p.direct_hit = contact->body;
                p.material = contact->material;
                impact(p, *contact, h.unit(tangent));
            } else {
                penalize_projectile(p, ProjectileOutcome::Expired);
                if (p.magical && combat)
                    feedback(p.impact_sound, p.position, Feedback::Magic, p.faction,
                             p.impact_sound == "core:arcane_pop" ? "arcane-dissipate" : "");
                else if (p.arrow())
                    retain_projectile(p, h.unit(tangent));
            }
            if (p.siege) {
                start_siege_stone(p, tangent * (1 / p.duration), contact ? &*contact : nullptr);
                ++i;
                continue;
            }
            if (i + 1 != projectiles_.size())
                p = std::move(projectiles_.back());
            projectiles_.pop_back();
        } else
            ++i;
    }
}
} // namespace curved
