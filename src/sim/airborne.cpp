#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
constexpr double air_acceleration = 8;
constexpr double air_sweep_step = .06;
constexpr double contact_slide_speed = 2.4;
constexpr double contact_probe = .006;
constexpr double safe_landing_speed_squared = 2 * limits::body_gravity * limits::safe_fall_height;

struct VerticalFlight {
    double initial_speed;
    double terminal = limits::terminal_fall_speed;
    double speed_at(double seconds) const {
        return std::max(-terminal, initial_speed - limits::body_gravity * seconds);
    }
    double rise_at(double seconds) const {
        const double accelerating =
            std::clamp((initial_speed + terminal) / limits::body_gravity, 0., seconds);
        return (initial_speed - .5 * limits::body_gravity * accelerating) * accelerating -
               terminal * (seconds - accelerating);
    }
};
double body_height(double radius) {
    return std::max(1.9, radius * 2);
}
} // namespace

void World::remember_support(Actor &actor, bool verdict) {
    actor.support_position = actor.position;
    actor.support_revision = geometry_revision_;
    actor.support_verdict = verdict;
    actor.support_known = true;
}
bool World::actor_supported(Actor &actor) {
    const auto a = actor.support_position, b = actor.position;
    if (actor.support_known && actor.support_revision == geometry_revision_ && a.t == b.t && a.x == b.x &&
        a.y == b.y && a.z == b.z) {
        ++stats_.cpu.actor_support_hits;
        return actor.support_verdict;
    }
    ++stats_.cpu.actor_support_misses;
    const auto &space = terrain_.space();
    const bool verdict = supported(actor.position, catalog_.units.at(actor.base).radius) ||
                         (space.dist(terrain_.surface(actor.position), actor.position) < 1e-5 &&
                          (terrain_.ground_contact(actor.position) ||
                           (actor.god && !terrain_.ground_hole(actor.position))));
    remember_support(actor, verdict);
    return verdict;
}
bool World::air_solid(h3::Vec point, double radius, double height,
                     const std::vector<const WorldObject *> &objects, double foot_clearance) const {
    if (!terrain_.body_clear(point, height))
        return true;
    const auto &space = terrain_.space();
    const auto feet = foot_clearance > 0 ? space.exp(point, space.up(point) * foot_clearance) : point;
    for (const auto *object : objects)
        if (object->enabled && !object->colliders.empty()) {
            ++queries_.structure_narrow;
            if (object_body_overlap(*object, space, feet, radius, height - foot_clearance, foot_clearance == 0))
                return true;
        }
    return false;
}
World::AirContact World::air_contact(h3::Vec point, const Actor &actor, double radius,
                                    const std::vector<const WorldObject *> &objects,
                                    const std::vector<Handle> &actors, double foot_clearance) const {
    const double height = body_height(radius);
    if (air_solid(point, radius, height, objects, foot_clearance))
        return {.solid = true};
    const auto &space = terrain_.space();
    for (auto handle : actors)
        if (handle != actor.handle)
            if (const auto *other = inspect(handle); other && other->solid_body && other->attached_to!=actor.handle && actor.attached_to!=other->handle) {
                const double other_radius = catalog_.units.at(other->base).radius;
                if (bodies_overlap(space, point, radius + .005, height, other->position, other_radius,
                                   body_height(other_radius)))
                    return {.actor = other};
            }
    return {};
}
bool World::contact_supported(const Actor &actor, double radius) const {
    const auto &space = terrain_.space();
    const auto p = actor.position;
    const auto objects = structures_.query(p, radius + body_height(radius) + contact_probe);
    const auto actors = spatial_.query(p, radius + 9.2, space);
    return !air_contact(p, actor, radius, objects, actors) &&
           air_contact(space.exp(p, space.up(p) * -contact_probe), actor, radius, objects, actors).solid;
}
bool World::jump(Handle handle) {
    return jump(handle, nullptr);
}
bool World::jump(Handle handle, const combat_ai::Choice *choice) {
    auto *actor = entities_.get(handle);
    if (!actor || (handle == possessed_ && player_noclip()))
        return false;
    refresh_water(*actor);
    if (actor->water.swimming()) {
        actor->water.ascend_until = stats_.ticks + 2;
        return true;
    }
    if (actor->mount.casting())
        dismount(*actor, false, choice);
    if (actor->mount.riding() && !actor->moving && actor->values.velocity < .1 &&
        !actor->airborne && actor_supported(*actor) && !actor->action_disabled(time())) {
        auto &mount = actor->mount;
        if (mount.special_at < 0 || time() - mount.special_at >= mount.motion->special_seconds) {
            mount.special_at = time();
            sound(mount.design->voice_sound, terrain_.space().offset(actor->position, 0, mount.design->head[1],
                                                                    mount.design->head[0], actor->yaw), .72f);
            return true;
        }
        return false;
    }
    const auto &definition = catalog_.units.at(actor->base);
    const double impulse = actor->values.effective(Value::JumpSpeed);
    if (!definition.has(Capability::Move) || !definition.has(Capability::Jump) ||
        impulse <= 0 || actor->sap_until > time() || actor->values.effective(Value::MoveSpeed) <= 0 ||
        actor->airborne || actor->step_target ||
        !(actor_supported(*actor) ||
          (actor->contact_support && contact_supported(*actor, definition.radius))))
        return false;
    const auto &space = terrain_.space();
    const auto up = space.frame(actor->position).up;
    actor->air_velocity = actor->velocity_tangent - up * space.dot(actor->velocity_tangent, up);
    const double speed = space.norm(actor->air_velocity), maximum = actor->movement_speed();
    if (speed > maximum && speed > 0)
        actor->air_velocity = actor->air_velocity * (maximum / speed);
    clear_activity(*actor);
    actor->airborne = true;
    actor->stepping_off = actor->contact_support = false;
    actor->support_known = false;
    actor->vertical_speed = impulse;
    if (actor->sneaking)
        reveal_sneak(*actor, {});
    sound("jump-takeoff", actor->position);
    return true;
}

bool World::advance_airborne(Actor &a) {
    const auto &space = terrain_.space();
    const auto &definition = catalog_.units.at(a.base);
    const double radius = definition.radius, height = body_height(radius);
    if (!a.airborne) {
        const bool resting_contact = a.contact_support && contact_supported(a, radius);
        if (resting_contact && (!a.moving || a.values.effective(Value::MoveSpeed) == 0)) {
            a.air_velocity = {};
            return true;
        }
        if (actor_supported(a)) {
            a.contact_support = false;
            a.vertical_speed = 0;
            a.air_velocity = {};
            return false;
        }
        a.airborne = true;
        a.stepping_off = false;
        a.vertical_speed = 0;
        a.contact_support = resting_contact;
        if (!resting_contact)
            a.air_velocity = {};
        if (a.moving && !a.contact_support)
            sound("ledge-slip", a.position, .72f);
    }
    const auto beginning = a.position;
    auto frame = space.frame(beginning);
    const bool had_contact = a.contact_support;
    a.air_velocity = space.project(beginning, a.air_velocity);
    a.air_velocity = a.air_velocity - frame.up * space.dot(a.air_velocity, frame.up);
    // A short step off a solid lip retains the velocity that carried the
    // body over it, even if the directional input is released before contact.
    h3::Vec requested = a.stepping_off || a.launched ? a.air_velocity : h3::Vec{};
    if (a.moving && space.valid(a.move_goal)) {
        const auto goal = a.waypoint < a.route.size() ? nav_point(a, a.route[a.waypoint]) : a.move_goal;
        requested = space.log(beginning, goal);
        requested = requested - frame.up * space.dot(requested, frame.up);
        const double length = space.norm(requested);
        double amount = a.movement_speed();
        if (a.controller == Controller::Player && !a.manual_intent)
            amount *= std::min(1.0, std::hypot(input_.east, input_.north));
        else if (autonomous_policy(a.handle))
            amount *= std::min(1., std::hypot(a.autonomous_motion[0], a.autonomous_motion[1]));
        requested = length > 1e-8 ? requested * (amount / length) : h3::Vec{};
    }
    const auto correction = requested - a.air_velocity;
    const double difference = space.norm(correction), acceleration = air_acceleration * limits::step;
    if (difference > 1e-8)
        a.air_velocity = a.air_velocity + correction * std::min(1.0, acceleration / difference);
    const double horizontal_speed = space.norm(a.air_velocity), maximum = a.landing_harness && a.vertical_speed<0 ? 6. : a.launched ? 50. : a.movement_speed();
    if (horizontal_speed > maximum && horizontal_speed > 0)
        a.air_velocity = a.air_velocity * (maximum / horizontal_speed);

    // Extended jump settings can approach the normal-coordinate limit on S3.
    // Stop ascent with headroom for body, camera and weapon queries.
    const double beginning_height = space.height(beginning);
    const double ceiling = space.flat() ? 10 * space.radius() - height : space.spherical()
                               ? std::asin(.99) * space.radius() - height
                               : std::min(10 * space.radius(),
                                          space.radius() * std::acosh(std::cosh(11.) / space.ground(beginning).t));
    auto flight_height = [&](double value) { return std::min(value, std::max(ceiling, beginning_height)); };
    const double vertical_move = VerticalFlight{a.vertical_speed, a.landing_harness ? 6. : limits::terminal_fall_speed}.rise_at(limits::step);
    const auto horizontal = space.ground(space.exp(beginning, a.air_velocity * limits::step));
    const auto predicted = space.lift(horizontal, flight_height(space.height(beginning) + vertical_move));
    const double distance = space.dist(beginning, predicted);
    const double travel = space.norm(a.air_velocity) * limits::step + std::abs(vertical_move);
    // Collect candidates once for the complete body sweep, including any ceiling
    // slide. Every substep below reuses these bounded local sets.
    const auto objects = structures_.query(beginning, travel + radius + height + .12);
    const auto actors = spatial_.query(beginning, travel + radius + 9.2, space);
    queries_.structure_candidates += objects.size();
    auto contact_at = [&](h3::Vec point) { return air_contact(point, a, radius, objects, actors); };
    auto clear = [&](h3::Vec point) { return !contact_at(point); };
    struct Support {
        h3::Vec point;
        bool terrain;
    };
    auto floor_at = [&](h3::Vec desired, double ceiling,
                        const std::vector<const WorldObject *> &candidates) -> std::optional<Support> {
        std::optional<Support> result;
        auto consider = [&](h3::Vec point, bool ground) {
            const double h = space.height(point);
            if (h <= ceiling && (!result || h > space.height(result->point)))
                result = Support{point, ground};
        };
        // Terrain is a physical landing surface even where water/map-boundary
        // policy forbids a surviving actor. That policy applies upon contact.
        if (!terrain_.ground_hole(desired))
            consider(terrain_.surface(desired), true);
        for (const auto *object : candidates)
            if (object->enabled && !object->walk_surfaces.empty())
                for (const auto point : structure_supports(*object, space, desired))
                    consider(point, false);
        return result;
    };
    struct Landing {
        Support support;
        double speed;
    };
    const int count = std::max(1, static_cast<int>(std::ceil((distance + .02) / air_sweep_step)));
    const double dt = limits::step / count;
    auto crossing = [&](h3::Vec from, h3::Vec to, VerticalFlight flight) -> std::optional<Landing> {
        const double first = space.height(from), last = space.height(to);
        if (last > first + 1e-9)
            return {};
        const double ceiling = first + .12;
        const auto end = floor_at(to, ceiling, objects);
        if (!end || space.height(end->point) < last - 1e-7)
            return {};
        const double above = space.height(end->point) - first;
        // Turning back during a walk-off can reach the same lip after falling
        // into the collider's small contact gap. Admit that near-top contact.
        if (a.stepping_off && !end->terrain && above > 0 && above <= .04 && clear(end->point))
            return Landing{*end, std::max(0., -flight.initial_speed)};
        const auto start = floor_at(from, ceiling, objects);
        if (start && space.height(start->point) > first + .002)
            return {};
        double low = 0, high = 1;
        Support contact = *end;
        h3::Vec trajectory = to;
        for (int iteration = 0; iteration < 15; ++iteration) {
            const double t = (low + high) * .5;
            const auto base = space.interpolate(space.ground(from), space.ground(to), t);
            const auto point = space.lift(base, first + flight.rise_at(t * dt));
            const auto support = floor_at(point, ceiling, objects);
            if (support && space.height(support->point) >= space.height(point)) {
                high = t;
                contact = *support;
                trajectory = point;
            } else
                low = t;
        }
        // A vertical face entering the footprint is a wall, not a license to
        // snap the feet upward onto its top. Only an actual top crossing lands.
        if (std::abs(space.height(contact.point) - space.height(trajectory)) > .002 || !clear(contact.point))
            return {};
        return Landing{contact, std::max(0., -flight.speed_at(high * dt))};
    };
    auto commit = [&](h3::Vec point) {
        const auto previous = a.position;
        a.air_velocity = space.transport(previous, point, a.air_velocity);
        const auto facing = space.transport(previous, point, space.frame(previous, a.yaw).north);
        const auto next_frame = space.frame(point);
        a.yaw = std::atan2(space.dot(facing, next_frame.east), space.dot(facing, next_frame.north));
        a.position = point;
        a.support_known = false;
    };
    const double slide_stride = std::min(air_sweep_step, contact_slide_speed * dt);
    auto slide_off_actor = [&](const Actor &other) {
        a.stepping_off = a.contact_support = false;
        a.air_velocity = {};
        const auto f = space.frame(a.position);
        const auto delta = space.log(a.position, other.position);
        const double east = space.dot(delta, f.east), north = space.dot(delta, f.north);
        // An exactly centered contact uses facing as a deterministic escape direction.
        const double away = std::hypot(east, north) > .001 ? std::atan2(-east, -north) : a.yaw;
        const double elevation = space.height(a.position);
        for (const double turn : {0., .25, -.25, .5, -.5}) {
            const double yaw = away + std::numbers::pi * turn;
            const auto direction = f.east * std::sin(yaw) + f.north * std::cos(yaw);
            const auto base = space.ground(space.exp(a.position, direction * slide_stride));
            const auto candidate = space.lift(base, elevation);
            if (clear(candidate)) {
                a.air_velocity = direction * std::min(maximum, slide_stride / dt);
                commit(candidate);
                break;
            }
        }
    };
    auto slide_off_solid = [&](h3::Vec contact) -> std::optional<h3::Vec> {
        const double elevation = space.height(contact), below = elevation - contact_probe;
        const auto base = space.ground(contact);
        // A wall or a lip can catch the body's radius while leaving its feet
        // over open air. Only probe for a slide when there is no solid directly underfoot.
        if (air_solid(space.lift(base, below), contact_probe, 0, objects))
            return {};
        const double reach = radius + air_sweep_step;
        const auto nearby_solids = structures_.query(contact, reach + radius + height + contact_probe);
        const auto nearby_bodies = spatial_.query(contact, reach + radius + 9.2, space);
        queries_.structure_candidates += nearby_solids.size();
        const auto free = [&](h3::Vec point) {
            return !air_contact(point, a, radius, nearby_solids, nearby_bodies);
        };
        // A flat slab in its own frame can rise slightly across a constant
        // normal-height sweep. Give a grazing contact a small clearance lift
        // when there is headroom, so moving along the lip does not re-enter it.
        const auto raised = space.lift(base, elevation + contact_probe);
        const auto start = free(raised) ? raised : contact;
        const double slide_height = space.height(start);
        const auto f = space.frame(start);
        const auto intent = space.transport(beginning, start, requested);
        const double east = space.dot(intent, f.east), north = space.dot(intent, f.north);
        const double bearing = std::hypot(east, north) > 1e-6 ? std::atan2(east, north) : a.yaw;
        const int samples = static_cast<int>(std::ceil((reach - slide_stride) / air_sweep_step)) + 1;
        int shortest = samples + 1;
        std::optional<h3::Vec> result;
        for (const double turn : {0., .25, -.25, .5, -.5, .75, -.75, 1.}) {
            const double yaw = bearing + turn * std::numbers::pi;
            const auto direction = f.east * std::sin(yaw) + f.north * std::cos(yaw);
            std::optional<h3::Vec> first;
            for (int sample = 1; sample <= samples && sample < shortest; ++sample) {
                const double distance = std::min(reach, slide_stride + (sample - 1) * air_sweep_step);
                const auto point = space.lift(space.ground(space.exp(start, direction * distance)), slide_height);
                if (!free(point))
                    break;
                if (sample == 1)
                    first = point;
                if (!free(space.lift(space.ground(point), below))) {
                    const auto floor = floor_at(point, elevation, nearby_solids);
                    if (!floor || space.height(floor->point) < below || !free(floor->point))
                        continue;
                }
                result = first;
                shortest = sample;
                break;
            }
            if (shortest == 1)
                break;
        }
        return result;
    };
    std::optional<h3::Vec> landing_velocity;
    auto land = [&](h3::Vec point, double speed, bool terrain, bool physical_contact = false) {
        commit(point);
        a.velocity_tangent = a.air_velocity - space.up(a.position) * speed;
        landing_velocity = a.velocity_tangent;
        const double impact = terrain ? std::max(0., -space.dot(a.velocity_tangent, terrain_.surface_normal(point)))
                                      : speed;
        const bool continuing_contact = a.contact_support && physical_contact;
        a.airborne = false;
        a.stepping_off = false;
        a.contact_support = physical_contact;
        a.vertical_speed = 0;
        a.air_velocity = {};
        a.step_target.reset();
        const auto wet = terrain && ground_material(point) == AcousticMaterial::Water;
        if (!continuing_contact)
            sound(wet ? "body-water-fall" : impact >= 5.5 ? "landing-hard" : "landing-soft",
                  point, static_cast<float>(std::clamp(impact / 5., .45, 1.1)));
        if (!a.landing_harness && impact * impact > safe_landing_speed_squared) {
            sound("fall-damage", space.offset(a.position, 0, .8, 0), .8f);
            damage_actor(a.handle, limits::fall_damage_scale * (impact * impact - safe_landing_speed_squared));
        }
        a.launched = a.landing_harness = false;
        const auto water = water_column(point);
        bool valid_support = !terrain || terrain_.ground_contact(point) ||
                             (water.present && space.height(point) >= water.bed - .01);
        if (!valid_support && a.values.alive())
            valid_support = a.god || supported(point, radius);
        remember_support(a, valid_support && !physical_contact);
        if (!valid_support && a.values.alive())
            damage_actor(a.handle, a.values.health());
    };

    for (int step = 0; step < count && a.airborne && a.values.alive(); ++step) {
        const auto previous = a.position;
        const double h = space.height(previous);
        const VerticalFlight flight{a.vertical_speed, a.landing_harness ? 6. : limits::terminal_fall_speed};
        const double rise = flight.rise_at(dt);
        a.vertical_speed = flight.speed_at(dt);
        const auto base = space.ground(space.exp(previous, a.air_velocity * dt));
        const double next_height = flight_height(h + rise);
        if (rise > 0 && next_height < h + rise)
            a.vertical_speed = 0;
        const auto desired = space.lift(base, next_height);
        if (rise < 0 && catch_water_entry(a, previous, desired, std::max(0., -a.vertical_speed), objects, actors))
            break;
        if (auto floor = crossing(previous, desired, flight)) {
            land(floor->support.point, floor->speed, floor->support.terrain);
            break;
        }
        if (clear(desired)) {
            commit(desired);
            a.contact_support = false;
            continue;
        }
        const auto vertical = space.lift(space.ground(previous), next_height);
        auto lateral = space.lift(base, h);
        if (auto floor = crossing(previous, vertical, flight)) {
            land(floor->support.point, floor->speed, floor->support.terrain);
            break;
        }
        const auto vertical_contact = contact_at(vertical);
        if (vertical_contact.solid && contact_at(previous).solid) {
            // Walking can place the feet beside a shallow riser using its
            // lower-body clearance. Anchor that clearance to the floor,
            // sweep the full head height and recover on the same normal ray.
            const double step_clearance = body_step_clearance(radius);
            if (const auto support = floor_at(previous, h + 1e-6, objects)) {
                const double floor_height = space.height(support->point);
                const double clear_above = floor_height + step_clearance;
                const bool reaches_floor = rise < 0 && next_height <= floor_height;
                const auto point = reaches_floor ? support->point : vertical;
                const double foot_clearance = std::max(0., clear_above - space.height(point));
                if (h < clear_above &&
                    !air_contact(previous, a, radius, objects, actors, clear_above - h) &&
                    !air_contact(point, a, radius, objects, actors, foot_clearance)) {
                    if (reaches_floor) {
                        const double drop = std::max(0., h - floor_height);
                        const double speed = std::sqrt(flight.initial_speed * flight.initial_speed +
                                                       2 * limits::body_gravity * drop);
                        land(support->point, std::min(speed, limits::terminal_fall_speed), support->terrain);
                        break;
                    }
                    commit(point);
                    a.contact_support = false;
                    continue;
                }
            }
        }
        if (!vertical_contact) {
            auto slide = vertical;
            if (a.controller == Controller::Player && space.norm(a.air_velocity) > 1e-8 &&
                space.norm(requested) > 1e-8 &&
                space.dot(space.unit(requested), space.unit(a.air_velocity)) < .92 &&
                terrain_.body_clear(desired, height)) {
                const auto f = space.frame(previous);
                const double vx = space.dot(a.air_velocity, f.east), vz = space.dot(a.air_velocity, f.north);
                // Try a forward-biased wall slide within the original substep budget.
                for (const double turn : {.6, -.6, 1.15, -1.15}) {
                    const double c = std::cos(turn), s = std::sin(turn);
                    const auto offset = (f.east * (vx * c + vz * s) + f.north * (vz * c - vx * s)) *
                                        (dt * c);
                    const auto candidate = space.lift(space.ground(space.exp(previous, offset)), next_height);
                    if (clear(candidate)) {
                        slide = candidate;
                        break;
                    }
                }
            }
            commit(slide);
            if (space.dist(slide, vertical) > 1e-8) {
                const auto up = space.up(a.position);
                const auto actual = space.transport(previous, a.position, space.log(previous, a.position)) * (1 / dt);
                a.air_velocity = actual - up * space.dot(actual, up);
            } else if (!clear(lateral))
                a.air_velocity = {};
            a.contact_support = false;
            continue;
        }
        // Give descending body contact priority over steering back over the blocker.
        const bool actor_below = rise < 0 && vertical_contact.actor && clear(previous);
        bool lateral_clear = !actor_below && clear(lateral);
        if (!lateral_clear && had_contact && a.contact_support && rise < 0 &&
            vertical_contact.solid && space.norm(a.air_velocity) > 1e-6 && clear(previous)) {
            // An unmarked solid can carry the feet. Its local tangent top
            // need not follow constant native height. Even a submillimetre
            // rise across a step can otherwise block every direction.
            // Spend a small part of this step on following the top. Never
            // use another actor, an airborne wall hit or an unsupported gap.
            const double budget = space.dist(previous, lateral);
            const double lift = std::min(contact_probe, budget * .125);
            const auto near = space.ground(space.interpolate(previous, lateral, .98));
            const auto raised = space.lift(near, h + lift);
            if (lift > 0 && space.dist(previous, raised) <= budget && clear(raised) &&
                contact_at(space.lift(near, h)).solid && clear(space.lift(space.ground(previous), h + lift)) &&
                clear(space.interpolate(previous, raised, .5))) {
                lateral = raised;
                lateral_clear = true;
            }
        }
        if (rise < 0 && lateral_clear && space.norm(a.air_velocity) > 1e-6 && clear(previous)) {
            // The feet can leave an authored ledge before the body's radius
            // clears it. Preserve the walk-off velocity through that overlap
            // so a released stick still carries the body off the lip.
            if (a.stepping_off) {
                commit(lateral);
                a.vertical_speed = 0;
                continue;
            }
            if (a.contact_support) {
                commit(lateral);
                if (!contact_at(space.exp(lateral, space.up(lateral) * -contact_probe)).solid) {
                    a.contact_support = false;
                    continue;
                }
                a.airborne = false;
                a.launched = a.landing_harness = false;
                a.vertical_speed = 0;
                break;
            }
        }
        if (lateral_clear)
            commit(lateral);
        else
            a.air_velocity = {};
        const auto base_at_contact = space.ground(a.position);
        auto obstruction = lateral_clear ? contact_at(space.lift(base_at_contact, next_height)) : vertical_contact;
        if (obstruction && clear(a.position)) {
            double low = 0, high = 1;
            for (int i = 0; i < 12; ++i) {
                const double middle = (low + high) * .5;
                const auto candidate = space.lift(base_at_contact, flight_height(h + flight.rise_at(middle * dt)));
                if (const auto hit = contact_at(candidate)) {
                    obstruction = hit;
                    high = middle;
                } else
                    low = middle;
            }
            const auto contact = space.lift(base_at_contact, flight_height(h + flight.rise_at(low * dt)));
            if (rise < 0 && obstruction.solid) {
                const auto escape = had_contact || a.stepping_off ? std::nullopt : slide_off_solid(contact);
                if (escape) {
                    commit(contact);
                    const auto delta = space.log(contact, *escape);
                    const auto up = space.up(contact);
                    const auto direction = delta - up * space.dot(delta, up);
                    a.air_velocity = space.unit(direction) * std::min(maximum, slide_stride / dt);
                    commit(*escape);
                    a.contact_support = false;
                    // Keep the incoming fall speed once the capsule clears
                    // the rim. While it bears on the lip, cancel blocked descent.
                    if (air_solid(space.lift(space.ground(*escape), space.height(contact) - contact_probe),
                                  radius, height, objects))
                        a.vertical_speed = 0;
                    continue;
                }
                land(contact, std::max(0., -flight.speed_at(high * dt)), false, true);
                break;
            }
            commit(contact);
            if (rise < 0 && obstruction.actor)
                slide_off_actor(*obstruction.actor);
        }
        if (rise > 0)
            sound("ceiling-bump", space.offset(a.position, 0, height, 0), .75f);
        if (rise != 0)
            a.vertical_speed = 0;
    }
    const auto displacement = space.log(beginning, a.position);
    if (had_contact && a.airborne)
        a.stepping_off = true;
    a.values.velocity =
        std::min(maximum, std::hypot(space.dot(displacement, frame.east), space.dot(displacement, frame.north)) /
                              limits::step);
    a.velocity_tangent = landing_velocity ? *landing_velocity
                                          : space.transport(beginning, a.position, displacement) * (1 / limits::step);
    return true;
}
} // namespace curved
