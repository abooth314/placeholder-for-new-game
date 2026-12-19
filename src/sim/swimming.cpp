#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
constexpr water::Rules rules;
water::Body swim_body(double radius) { return {std::max(1.9, radius * 2), 1.65, radius}; }
}
bool World::prepare_water_lesson(Handle handle,h3::Vec feet,double breath) {
    auto *actor=entities_.get(handle);
    if(stats_.ticks || !actor || !actor->values.alive() || catalog_.units.at(actor->base).mechanical ||
        !std::isfinite(breath) || breath<0 || breath>180) return false;
    const auto &space=terrain_.space();
    const auto column=water_column(feet);
    const double radius=catalog_.units.at(actor->base).radius,height=std::max(1.9,radius*2);
    if(!column.present || space.height(feet)<column.bed+radius || space.height(feet)+height>=column.surface ||
        air_contact(feet,*actor,radius,structures_.query(feet,radius+height+.1),
            spatial_.query(feet,radius+9.2,space))) return false;
    if(!relocate_actor(handle,feet)) return false;
    refresh_water(*actor);actor->water.breath.remaining=breath;
    return actor->water.swimming();
}
water::Column World::water_column(h3::Vec point) const {
    const auto &s = terrain_.space();
    const auto &recipe = terrain_.recipe();
    if (!terrain_.valid_position(point) || !terrain_.within_boundary(point) ||
        (!recipe.rivers && !(recipe.layout && (recipe.layout->water_region || recipe.layout->water_elevation))))
        return {};
    const auto base = s.ground(point);
    if (!recipe.closed_ground) {
        if (recipe.layout && recipe.layout->strip) {
            const auto &strip = *recipe.layout->strip;
            const auto [east, north] = s.fermi_ground(base);
            if (north < strip.north.front() || north > strip.north.back()) return {};
            const double side = east - strip.center(north);
            if (side < strip.east.front() || side > strip.east.back()) return {};
        } else if (s.dist(h3::origin(), base) >= terrain_.playable_radius()) return {};
    }
    const double bed = terrain_.height(base), surface = terrain_.water_level_at(base);
    if (bed >= surface || !terrain_.flooded(base, bed)) return {};
    unsigned region = 1;
    if (recipe.layout && recipe.layout->water_region) {
        const auto [east, north] = s.fermi_ground(base);
        const double id = recipe.layout->water_region(east, north);
        if (id <= 0) return {};
        region = static_cast<unsigned>(id);
    }
    bool fatigue = false;
    if (recipe.layout && recipe.layout->fatigue_region) {
        const auto [east, north] = s.fermi_ground(base);
        fatigue = recipe.layout->fatigue_region(east, north) > 0;
    }
    return {true, region, surface, bed, fatigue};
}
void World::refresh_water(Actor &a) {
    // Most actors are above the waterline. Their native height proves the
    // complete body is dry without evaluating the terrain bed or a swim frame.
    if (terrain_.space().height(a.position) > terrain_.water_level_at(a.position) + .04) {
        a.water.mode = water::Mode::Dry;
        a.water.mouth_wet = false;
        a.water.speed_factor = 1;
        return;
    }
    const auto body = swim_body(catalog_.units.at(a.base).radius);
    auto col = water_column(a.position);
    const double feet = terrain_.space().height(a.position);
    const auto wet = water::measure(col, feet, body, a.water.mouth_wet);
    a.water.mouth_wet = wet.mouth_wet;
    // A submerged platform may support a wader above the terrain bed.
    // Airborne entry continues to require the independent fall sweep.
    if (wet.feet_wet && wet.feet_depth < body.height * rules.swim_enter_fraction &&
        feet > col.bed + .001 && (a.airborne || actor_supported(a)))
        col.bed = feet;
    water::Capabilities caps;
    caps.can_swim = !catalog_.units.at(a.base).mechanical;
    const auto proposed = water::propose_motion(terrain_.space(), a.position, col, body, caps, {}, a.water.mode, {}, limits::step);
    a.water.mode = proposed.mode;
    a.water.speed_factor = proposed.mode == water::Mode::Wade ? proposed.propulsion_speed / caps.run_speed :
                           a.water.swimming() ? rules.swim_ratio : 1.;
}
void World::step_breath(Actor &a) {
    refresh_water(a);
    if (a.handle == possessed_ && player_noclip()) return;
    water::Capabilities caps;
    caps.can_swim = !catalog_.units.at(a.base).mechanical;
    auto exposure_rules = rules;
    const auto &layout = terrain_.recipe().layout;
    exposure_rules.fatigue_enabled = layout && layout->fatigue_region;
    // Only maps with offshore fatigue need a bed and region query for breath.
    const bool fatigue = exposure_rules.fatigue_enabled && water_column(a.position).fatigue_region;
    const auto result = water::advance_breath(a.water.breath, {a.water.mouth_wet, false, fatigue, a.values.alive()},
                                             caps, limits::step, exposure_rules);
    if (result.low_warning && a.handle == possessed_) sound("breathing-depleted", {}, .65f);
    if (result.gasp && a.handle == possessed_) sound("breathing-recovery", {}, .75f);
    if (result.damage_max_health_fraction > 0) {
        a.water.damage_at = time();
        sound("fall-damage", a.position, .65f);
        damage_actor(a.handle, a.values.effective(Value::MaxHealth) * result.damage_max_health_fraction);
    }
}
bool World::advance_swimming(Actor &a) {
    const auto &s = terrain_.space();
    if (a.airborne || (a.water.mode == water::Mode::Dry &&
        (!a.moving || s.height(a.position) > terrain_.water_level_at(a.position) + .12))) return false;
    const auto &definition = catalog_.units.at(a.base);
    const auto body = swim_body(definition.radius);
    if (a.water.mode == water::Mode::Wade && actor_supported(a))
        return false; // Retain stacked floors, stairs and existing shallow-ground routes.
    const auto column = water_column(a.position);
    const double depth = column.surface - s.height(a.position);
    // Gravity retains an unresolved fall until a proven entry or a solid impact.
    if (!column.present || depth <= .001) {
        // Ground navigation deliberately rejects submerged terrain. Bridge a
        // small, clear shore step into the water owner before that admission
        // can stop the character exactly at a zero-depth shoreline.
        if (!a.moving || !s.valid(a.move_goal) || std::abs(s.height(a.position) - terrain_.height(a.position)) > .06)
            return false;
        const auto direction = s.log(a.position, a.move_goal);
        const double length = s.norm(direction);
        if (length < .001) return false;
        const auto probe = s.exp(a.position, direction * (std::min(length, a.movement_speed() * limits::step) / length));
        const auto incoming = water_column(probe);
        if (!incoming.present || s.height(a.position) > incoming.surface + .12) return false;
    } else if (s.height(a.position) < column.bed - .01) return false;
    const auto previous = a.position;
    while (a.waypoint < a.route.size() &&
           s.dist(s.ground(previous), s.ground(nav_point(a, a.route[a.waypoint]))) < .22)
        ++a.waypoint;
    if (!a.route.empty() && a.waypoint == a.route.size()) a.route.clear();
    const auto f = s.frame(previous, a.yaw);
    water::Intent intent;
    intent.yaw = a.yaw;
    if (a.moving && s.valid(a.move_goal)) {
        const auto goal = a.waypoint < a.route.size() ? nav_point(a, a.route[a.waypoint]) : a.move_goal;
        auto direction = s.log(previous, goal);
        direction = direction - f.up * s.dot(direction, f.up);
        const double length = s.norm(direction);
        if (length > .001) {
            intent.forward = s.dot(direction, f.north) / length;
            intent.right = s.dot(direction, f.east) / length;
        }
        intent.pitch = a.controller == Controller::Player || combat_policy_owns(a) ? a.facing_pitch : 0;
    }
    if (a.controller == Controller::Player && !a.manual_intent) {
        const double amount = std::min(1., std::hypot(input_.east, input_.north));
        intent.forward *= amount; intent.right *= amount;
        intent.vertical = input_.swim_vertical;
    } else if (autonomous_policy(a.handle)) {
        intent.forward = a.autonomous_motion[0];
        intent.right = a.autonomous_motion[1];
        intent.pitch = a.facing_pitch;
    } else if (const auto *choice = combat_choice(a); choice && choice->intent == combat_ai::Intent::Jump)
        intent.vertical = 1;
    if (a.water.ascend_until > stats_.ticks) intent.vertical = 1;
    if (a.action_disabled(time()) || a.values.effective(Value::MoveSpeed) <= 0)
        intent.forward = intent.right = intent.vertical = 0;
    water::Capabilities caps;
    caps.can_swim = !definition.mechanical;
    // ActorValues owns movement modifiers. Mount and land sprint bonuses do not apply.
    const bool dazed = std::ranges::any_of(a.debuffs, [](const auto &effect) { return effect.id == dazed_effect; });
    caps.run_speed = std::max(.001, a.values.movement_speed(1., dazed ? limits::dazed_speed_factor : 1.));
    const auto motion = water::propose_motion(s, previous, column, body, caps, intent, a.water.mode, {}, limits::step);
    a.water.mode = motion.mode;
    a.sprinting = false;
    if (a.water.swimming()) {
        a.step_target.reset();
        if (a.mount.traveling()) dismount(a, false);
    }
    double travel = s.norm(motion.velocity) * limits::step;
    const auto objects = structures_.query(previous, travel + body.radius + body.height + .3);
    const auto actors = spatial_.query(previous, travel + body.radius + 9.2, s);
    const int steps = std::max(1, static_cast<int>(std::ceil(travel / .045)));
    auto velocity = motion.velocity;
    for (int step = 0; step < steps; ++step) {
        const auto from = a.position;
        auto next = s.exp(from, velocity * (limits::step / steps));
        const double bed = terrain_.height(next);
        const double height = s.height(next);
        const double horizontal = s.dist(s.ground(from), s.ground(next));
        // Smooth banks transfer into wading using their real native support.
        // Fit the lifted step back into this substep's physical movement budget.
        if (motion.mode == water::Mode::Dry || motion.mode == water::Mode::Wade || height < bed) {
            if (bed - s.height(from) > .08 + .96 * horizontal) break;
            const auto near = s.ground(from), far = s.ground(next);
            next = s.lift(far, bed);
            const double budget = travel / steps;
            if (s.dist(from, next) > budget + 1e-10) {
                // A shortened geodesic to the original support can end below
                // a concave bank. Fit the budget on actual normal-ray supports.
                next = terrain_.surface(near);
                if (s.dist(from, next) > budget + 1e-10)
                    break;
                double low = 0., high = 1.;
                for (int i = 0; i < 12; ++i) {
                    const double middle = (low + high) * .5;
                    const auto support = terrain_.surface(s.interpolate(near, far, middle));
                    if (s.dist(from, support) <= budget) {
                        next = support;
                        low = middle;
                    } else {
                        high = middle;
                    }
                }
            }
        }
        const auto next_column = water_column(next);
        if (!terrain_.valid_position(next) || !terrain_.within_boundary(next) ||
            (!next_column.present && !terrain_.ground_contact(next)) ||
            air_contact(next, a, body.radius, objects, actors, motion.mode == water::Mode::Dry || motion.mode == water::Mode::Wade ? .02 : 0))
            break;
        const auto direction = s.transport(from, next, s.frame(from, a.yaw).north);
        const auto frame = s.frame(next);
        a.yaw = std::atan2(s.dot(direction, frame.east), s.dot(direction, frame.north));
        velocity = s.transport(from, next, velocity);
        a.position = next;
        a.support_known = false;
    }
    const auto displacement = s.log(previous, a.position);
    a.values.velocity = s.norm(displacement) / limits::step;
    a.velocity_tangent = s.transport(previous, a.position, displacement) * (1 / limits::step);
    a.walk += s.norm(displacement) * 2.2;
    a.vertical_speed = 0;
    a.air_velocity = {};
    refresh_water(a);
    return true;
}
bool World::catch_water_entry(Actor &a, h3::Vec from, h3::Vec to, double speed,
                              const std::vector<const WorldObject *> &objects,
                              const std::vector<Handle> &actors) {
    const auto &s = terrain_.space();
    if (s.height(to) > terrain_.water_level_at(to) || s.height(from) < terrain_.water_level_at(from)) return false;
    const auto col = water_column(to);
    if (!col.present || s.height(from) < col.surface || s.height(to) > col.surface || speed <= 0) return false;
    // The airborne owner reaches here before a possible floor crossing in the
    // same <=6 cm substep. Prove all the preceding body path first.
    double lo = 0, hi = 1;
    for (int i = 0; i < 16; ++i) {
        const double mid = (lo + hi) * .5;
        if (s.height(s.interpolate(from, to, mid)) > col.surface) lo = mid; else hi = mid;
    }
    const auto contact = s.interpolate(from, to, hi);
    const auto body = swim_body(catalog_.units.at(a.base).radius);
    const auto assessment = water::resolve_entry({true, true, true, false, false, true, speed,
                                                  col.surface - col.bed, col.surface - col.bed});
    if (!assessment.cancel_fall) return false;
    const double braking_time = speed / rules.entry_braking;
    auto horizontal = s.transport(a.position, contact, a.air_velocity);
    horizontal = horizontal - s.up(contact) * s.dot(horizontal, s.up(contact));
    const auto base = s.ground(s.exp(contact, horizontal * braking_time));
    const double float_depth = std::max(body.mouth_height - rules.freeboard,
                                        body.height * rules.swim_enter_fraction + .01);
    const double plunge_depth = std::max(assessment.plunge_distance, float_depth);
    if (col.surface - col.bed < plunge_depth + rules.bottom_clearance) return false;
    const auto plunge = s.lift(base, col.surface - plunge_depth);
    const double length = s.dist(from, plunge);
    const auto sweep_objects = structures_.query(from, length + body.radius + body.height + .1);
    const auto sweep_actors = spatial_.query(from, length + body.radius + 9.2, s);
    const int samples = std::max(1, static_cast<int>(std::ceil(length / .035)));
    (void)objects; (void)actors;
    for (int i = 1; i <= samples; ++i) {
        const auto point = s.interpolate(from, plunge, double(i) / samples);
        const auto wet = water_column(point);
        if (!wet.present || wet.region != col.region ||
            (s.height(point) < wet.surface && wet.surface - wet.bed < assessment.required_depth) ||
            air_contact(point, a, body.radius, sweep_objects, sweep_actors)) return false;
    }
    a.yaw = s.transport_yaw(a.position, plunge, a.yaw);
    a.position = plunge;
    a.airborne = a.stepping_off = a.contact_support = false;
    a.launched = a.landing_harness = false;
    a.vertical_speed = 0; a.air_velocity = {}; a.step_target.reset(); a.support_known = false;
    refresh_water(a);
    sound("body-water-fall", contact, .9f);
    return true;
}
} // namespace curved
