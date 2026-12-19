#include "view/picking.hpp"
#include "sim/animals.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace curved {
Handle pick_object(const World &world, const Camera &camera, double x, double y, double width, double height,
                   Handle hidden) {
    if (width <= 0 || height <= 0)
        return {};
    const auto &h = world.terrain().space();
    const auto ray = CameraRig::screen_ray(camera, x, y, width, height);
    Handle selected;
    double depth = 220, near_distance = .2;
    if (h.flat()) {
        const double forward = h.dot(ray, camera.forward);
        near_distance /= forward;
        depth = camera.far_distance / forward;
    } else if (h.spherical()) {
        const auto [near, far] = camera.inverse_depth_bounds();
        const double forward = h.dot(ray, camera.forward);
        near_distance = h.radius() * std::atan2(1., near * forward);
        depth = h.radius() * std::atan2(1., far * forward);
    }
    auto scan = [&](Handle handle, h3::Vec center, double bound, auto contains) {
        if (handle == hidden)
            return;
        double nearest = h.closest_along(camera.position, ray, center);
        if (h.spherical() && nearest < -std::numbers::pi * h.radius() * .5)
            nearest += 2 * std::numbers::pi * h.radius();
        if (nearest + bound < near_distance || nearest - bound > depth)
            return;
        const auto point = h.exp(camera.position, ray * std::clamp(nearest, near_distance, depth));
        if (h.dist(point, center) > bound)
            return;
        const double end = std::min(depth, nearest + bound);
        for (double distance = std::max(near_distance, nearest - bound); distance <= end; distance += .12) {
            const auto p = h.exp(camera.position, ray * distance);
            if (contains(p)) {
                depth = distance;
                selected = handle;
                break;
            }
        }
    };
    for (const auto handle : world.actors())
        if (const auto *a = world.inspect(handle); a && world.visible_to_player(*a, -1, camera.spectator)) {
            const auto &def = world.catalog().units.at(a->base);
            if (const auto &animal = def.animal) {
                const auto center = animal_body_center(h, *animal, a->position, a->yaw);
                const double radius = std::ranges::max(animal->body_radii) + .09;
                scan(handle, center, radius, [&](h3::Vec p) {
                    return animal_contact(h, *animal, a->position, a->yaw, p, p, .075).has_value();
                });
                continue;
            }
            scan(handle, h.offset(a->position, 0, 1, 0), std::max(1.4, def.radius + 1), [&](h3::Vec p) {
                const auto f = h.frame(a->position);
                const auto v = h.log(a->position, p);
                const double vx = h.dot(v, f.east), vz = h.dot(v, f.north), vy = h.dot(v, f.up);
                const double top = def.has(Capability::Siege) ? 1.8 : 1.5 - (a->sneaking ? sneak_crouch : 0);
                const double dy = vy - std::clamp(vy, .35, top);
                return vx * vx + vz * vz + dy * dy < (def.radius + .12) * (def.radius + .12);
            });
        }
    auto prop = [&](const WorldObject &o) {
        if (!o.enabled)
            return;
        scan(o.handle, o.position, o.radius + o.height,
             [&](h3::Vec p) { return object_overlap(o, h, p, .08, .12, true); });
    };
    for (const auto &o : world.objects())
        prop(o);
    for (const auto &f : world.fortresses())
        if (f.body.handle)
            prop(f.body);
    // Terrain occlusion is sampled along the same physical camera ray.
    if (selected)
        for (double distance = .3; distance < depth - .2; distance += .4) {
            const auto p = h.exp(camera.position, ray * distance);
            if (world.terrain().solid_at(p, -.08))
                return {};
        }
    if (selected)
        for (const auto &f : world.fortresses())
            if (f.ruin_prop && world.objects()[*f.ruin_prop].handle == selected)
                return f.handle;
    return selected;
}
} // namespace curved
