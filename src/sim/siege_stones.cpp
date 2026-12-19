#include "sim/world.hpp"
#include "sim/animals.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
constexpr double gravity = 14;
constexpr double contact_speed = 3.5;
constexpr double lethal_speed = 8;

h3::Vec horizontal(const h3::Space &space, h3::Vec point, h3::Vec velocity) {
    const auto up = space.up(point);
    return velocity - up * space.dot(velocity, up);
}
} // namespace

void World::start_siege_stone(Projectile &p, h3::Vec velocity, const FlightContact *contact) {
    const auto &space = terrain_.space();
    auto &stone = p.stone.emplace();
    stone.grounded = contact && !contact->body && !terrain_.ground_hole(p.position);
    if (contact && contact->body) {
        if (inspect(contact->body))
            stone.struck.push_back(contact->body);
        // Back out of the sampled impact before starting the slower physical body.
        const auto point = space.exp(p.position, space.unit(velocity) * -.10);
        velocity = space.transport(p.position, point, velocity) * -.19 + space.up(point) * 1.8;
        p.position = point;
    }
    if (stone.grounded) {
        const auto ground = space.ground(p.position);
        const auto point = space.lift(ground, terrain_.height(ground) + p.radius + .015);
        velocity = horizontal(space, point, space.transport(p.position, point, velocity)) * .52;
        p.position = point;
    }
    const auto flat = horizontal(space, p.position, velocity);
    stone.direction = space.norm(flat) > .01 ? space.unit(flat) : space.frame(p.position).north;
    const double speed = space.norm(velocity);
    stone.velocity = speed > 16 ? velocity * (16 / speed) : velocity;
    ++stats_.rolling_stones;
}

bool World::step_siege_stone(Projectile &p) {
    auto &stone = *p.stone;
    const auto &space = terrain_.space();
    stone.age += limits::step;
    stone.previous_spin = stone.spin;
    if (stone.age >= 14 || stone.still >= 5)
        return false;

    const auto start = p.position;
    auto velocity = stone.velocity;
    if (stone.grounded) {
        const auto frame = space.frame(start);
        const auto base = space.ground(start);
        const auto axes = space.frame(base);
        constexpr double probe = .28;
        auto slope = [&](h3::Vec direction) {
            return (terrain_.height(space.exp(base, direction * probe)) -
                    terrain_.height(space.exp(base, direction * -probe))) / (2 * probe);
        };
        const double east = slope(axes.east), north = slope(axes.north);
        const auto grade = frame.east * east + frame.north * north;
        const double slope_size = std::hypot(east, north);
        const double friction = terrain_.height(base) < .35 ? 8 : 1.9;
        velocity = horizontal(space, start, velocity) -
                   grade * (gravity * limits::step / (1 + slope_size * slope_size));
        const double speed = space.norm(velocity);
        velocity = speed > friction * limits::step ? velocity * (1 - friction * limits::step / speed) : h3::Vec{};
    } else
        velocity = velocity - space.up(start) * (gravity * limits::step);

    const double speed = space.norm(velocity);
    if (speed < .07) {
        stone.velocity = {};
        stone.still += limits::step;
        return true;
    }
    stone.still = 0;
    if (speed > 16)
        velocity = velocity * (16 / speed);
    const auto travel = velocity * limits::step;
    const auto nearby = spatial_.query(start, p.radius + 4, space);
    const auto obstacles = structures_.query(start, p.radius * 2 + space.norm(travel) + .15);
    const int steps = std::max(1, static_cast<int>(std::ceil(space.norm(travel) / .08)));
    for (int step = 1; step <= steps; ++step) {
        auto point = space.exp(start, travel * (static_cast<double>(step) / steps));
        if (stone.grounded && terrain_.ground_hole(point))
            stone.grounded = false;
        const bool hits_ground = !stone.grounded && terrain_.solid_at(point, p.radius);
        if (hits_ground && (terrain_.ground_hole(point) || terrain_.underground(p.position))) {
            velocity = horizontal(space, start, velocity) * .55 - space.up(start) * (space.dot(velocity, space.up(start)) * .21);
            break;
        }
        if (stone.grounded || hits_ground) {
            const auto ground = space.ground(point);
            point = space.lift(ground, terrain_.height(ground) + p.radius + .015);
            stone.grounded = true;
        }
        const auto feet = space.exp(point, space.up(point) * (-p.radius));
        if (std::any_of(obstacles.begin(), obstacles.end(), [&](const WorldObject *object) {
                return object_overlap(*object, space, feet, p.radius, p.radius * 2);
            })) {
            velocity = velocity * -.24;
            if (speed > contact_speed)
                sound("siege-stone-wall", p.position, .42f);
            break;
        }
        p.position = point;
        for (const auto handle : nearby) {
            auto *actor = entities_.get(handle);
            if (!actor || !actor->values.alive() || handle.ref == p.source)
                continue;
            const auto &unit = catalog_.units.at(actor->base);
            const double radius = unit.radius;
            const auto chest = space.exp(actor->position, space.up(actor->position) * .57);
            const bool hit = unit.animal ? animal_contact(space, *unit.animal, actor->position, actor->yaw,
                                                           point, point, p.radius).has_value() :
                                           space.dist(chest, point) <= radius + p.radius;
            if (!hit)
                continue;
            const double contact_velocity = space.norm(velocity);
            if (combat && contact_velocity >= contact_speed && can_damage_actor(*actor, p.faction) &&
                std::find(stone.struck.begin(), stone.struck.end(), handle) == stone.struck.end()) {
                stone.struck.push_back(handle);
                const double damage = std::min(42., .65 * (contact_velocity - 2) * (contact_velocity - 2));
                if (strike_actor(handle, damage, p.damage_type, p.faction, p.source, point,
                                 contact_velocity < lethal_speed ? 1 : 0, p.learning_credit))
                    ++stats_.stone_contacts;
            }
            if (!actor->values.alive() || !actor->solid_body || actor->airborne || contact_velocity < .65 ||
                (handle == possessed_ && player_noclip()))
                continue;
            // log(point, actor) lives at the stone. Carry it before using the
            // actor's local horizontal plane, with travel as the coincident fallback.
            auto push = horizontal(space, actor->position,
                                   space.transport(point, actor->position, space.log(point, actor->position)));
            if (space.norm(push) < .01)
                push = horizontal(space, actor->position, space.transport(start, actor->position, velocity));
            if (space.norm(push) < .01)
                continue;
            const auto goal = space.exp(actor->position, space.unit(push) * std::min(.12, contact_velocity * .013));
            const auto support = walking_surface(goal, actor->position, radius);
            if (support && position_clear(*support, radius, handle)) {
                const auto before = actor->position;
                const auto facing = space.transport(before, *support, space.frame(before, actor->yaw).north);
                const auto frame = space.frame(*support);
                actor->yaw = std::atan2(space.dot(facing, frame.east), space.dot(facing, frame.north));
                actor->velocity_tangent = space.transport(before, *support, actor->velocity_tangent);
                actor->position = *support;
                if (handle == possessed_)
                    carry_player_intent(*actor, before);
                remember_support(*actor, true);
                ++stats_.stone_pushes;
            }
            velocity = velocity * .88;
        }
    }
    const double moved = space.dist(start, p.position);
    if (stone.grounded)
        stone.spin += moved / p.radius;
    const auto carried = space.transport(start, p.position, velocity);
    stone.velocity = stone.grounded ? horizontal(space, p.position, carried) : carried;
    const auto direction = horizontal(space, p.position, stone.velocity);
    stone.direction = space.norm(direction) > .10 ? space.unit(direction)
                       : space.unit(space.transport(start, p.position, stone.direction));
    return true;
}
} // namespace curved
