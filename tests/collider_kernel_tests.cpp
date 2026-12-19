#include "world/objects.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace curved;
namespace {
unsigned assertions = 0, comparisons = 0, collisions = 0, clearances = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}

// Retain the original generic logarithm and collider equations as an
// independent oracle. No optimized component kernel or intrinsic sphere
// rejection participates in this reference verdict.
bool reference(const WorldObject &object, const h3::Space &space, h3::Vec feet, double radius,
               double height, bool picking) {
    const auto &shapes = picking ? object.pick_shapes : object.colliders;
    if (shapes.empty())
        return false;
    const double bound =
        ((picking ? object.radius : object.collision_bound) + radius + height) / space.radius();
    const double dx = feet.x / feet.t - object.position.x / object.position.t,
                 dz = feet.z / feet.t - object.position.z / object.position.t;
    if (dx * dx + dz * dz > bound * bound)
        return false;
    const auto frame = space.frame(object.position, object.yaw);
    const auto delta = space.log(object.position, feet);
    const double x = h3::dot(delta, frame.east), y = h3::dot(delta, frame.up),
                 z = h3::dot(delta, frame.north);
    for (const auto &shape : shapes) {
        if (y + height < shape.center[1] - shape.half[1] + .03 ||
            y > shape.center[1] + shape.half[1] - .03)
            continue;
        const double dx = std::abs(x - shape.center[0]), dz = std::abs(z - shape.center[2]);
        if (shape.pitched) {
            const double top = shape.center[1] - shape.half[1] +
                               2 * shape.half[1] *
                                   (1 - std::clamp((dx - radius) / shape.half[0], 0.0, 1.0));
            if (y > top + radius)
                continue;
        }
        if (shape.round) {
            if (std::hypot(dx, dz) < shape.half[0] + radius)
                return true;
        } else {
            const double ox = std::max(0.0, dx - shape.half[0]),
                         oz = std::max(0.0, dz - shape.half[2]);
            if (ox * ox + oz * oz < radius * radius)
                return true;
        }
    }
    return false;
}

void compare(WorldObject &object, const h3::Space &space, double x, double y, double z, double radius,
             double height, bool picking = false) {
    const auto feet = space.offset(object.position, x, y, z, object.yaw);
    require(h3::valid(feet), "collider fixture reconstructs authoritative native feet");
    const bool expected = reference(object, space, feet, radius, height, picking);
    const bool actual = object_overlap(object, space, feet, radius, height, picking);
    ++comparisons;
    expected ? ++collisions : ++clearances;
    if (actual != expected) {
        std::ostringstream message;
        message.precision(17);
        message << "Collider kernel disagrees with generic owner: L=" << space.radius()
                << " origin.t=" << object.position.t << " local=(" << x << ',' << y << ',' << z
                << ") radius=" << radius << " height=" << height << " picking=" << picking
                << " expected=" << expected << " actual=" << actual;
        throw std::runtime_error(message.str());
    }
}

Collider scaled(Collider shape, double scale) {
    for (int i = 0; i < 3; ++i) {
        shape.center[i] *= scale;
        shape.half[i] *= scale;
    }
    return shape;
}
WorldObject fixture(const h3::Space &space, double radial, double normal, double scale,
                    const std::vector<Collider> &shapes) {
    WorldObject object{};
    object.position = space.point(radial * space.radius(), .37, normal * space.radius());
    object.yaw = -.79;
    object.radius = object.height = object.collision_bound = 64 * scale;
    object.colliders = shapes;
    object.pick_shapes = shapes;
    return object;
}

void strict_boundaries(WorldObject &object, const h3::Space &space, double scale) {
    for (const auto &shape : object.colliders)
        for (double radius : {.035 * scale, .45 * scale, 1.1 * scale}) {
            const double height = 1.9 * scale;
            for (double epsilon : {-1e-5 * scale, -1e-9 * scale, 0.0, 1e-9 * scale, 1e-5 * scale}) {
                for (double sign : {-1.0, 1.0}) {
                    compare(object, space, shape.center[0] + sign * (shape.half[0] + radius + epsilon),
                            shape.center[1], shape.center[2], radius, height);
                    const double corner = radius / std::sqrt(2.0);
                    compare(object, space, shape.center[0] + sign * (shape.half[0] + corner + epsilon),
                            shape.center[1], shape.center[2] + shape.half[2] + corner, radius, height);
                }
                compare(object, space, shape.center[0],
                        shape.center[1] - shape.half[1] + .03 - height + epsilon, shape.center[2],
                        radius, height);
                compare(object, space, shape.center[0], shape.center[1] + shape.half[1] - .03 + epsilon,
                        shape.center[2], radius, height);
                if (shape.round) {
                    constexpr double angle = .63;
                    const double reach = shape.half[0] + radius + epsilon;
                    compare(object, space, shape.center[0] + std::cos(angle) * reach, shape.center[1],
                            shape.center[2] + std::sin(angle) * reach, radius, height);
                }
                if (shape.pitched) {
                    const double dx = shape.half[0] * .68;
                    const double top = shape.center[1] - shape.half[1] +
                                       2 * shape.half[1] *
                                           (1 - std::clamp((dx - radius) / shape.half[0], 0.0, 1.0));
                    compare(object, space, shape.center[0] + dx, top + radius + epsilon,
                            shape.center[2], radius, height);
                }
            }
        }
}

void differential(double curvature) {
    h3::Space space(curvature);
    const double scale = std::min(1.0, curvature / 16);
    const Collider box = scaled({{-1.1, 1.6, .3}, {1.25, 1.6, .85}}, scale);
    // Unequal horizontal half extents exercise the cylinder's actual radius
    // equation rather than treating its authored half[2] as the round bound.
    const Collider cylinder = scaled({{2.4, 1.6, -.7}, {1.1, 1.4, .5}, true}, scale);
    const Collider roof = scaled({{.4, 4.3, -1.2}, {2.1, 1.2, 1.7}, false, true}, scale);
    const std::array<std::vector<Collider>, 4> shape_sets = {
        std::vector{box}, std::vector{cylinder}, std::vector{roof}, std::vector{box, cylinder, roof}};
    // The two poses around 6.2L straddle the coefficient limit. A high normal
    // lift separately exercises boosted normal frames inside that limit.
    const std::array<std::array<double, 2>, 8> poses = {
        {{0, 0}, {.65, .25}, {3.5, -.3}, {6.15, .25}, {6.25, .25}, {9, .25}, {.7, 4.2}, {2.1, -2.2}}};
    std::uint32_t state = 0x729bf013U;
    auto random = [&]() {
        state = state * 1664525U + 1013904223U;
        return static_cast<double>(state) / 4294967296.0;
    };
    for (const auto &pose : poses)
        for (const auto &shapes : shape_sets) {
            auto object = fixture(space, pose[0], pose[1], scale, shapes);
            prepare_object_geometry(object, space);
            strict_boundaries(object, space, scale);
            for (int i = 0; i < 96; ++i) {
                const double x = (random() * 30 - 15) * scale,
                             y = (random() * 15 - 5) * scale, z = (random() * 30 - 15) * scale;
                for (double radius : {0.0, .45 * scale, 1.1 * scale})
                    for (double height : {.07 * scale, 1.9 * scale, 3.4 * scale})
                        compare(object, space, x, y, z, radius, height, i % 3 == 0);
            }
            // Distant samples share the same chart direction at large boosts;
            // their current native shape extent must still bound rejection.
            for (double x : {-24.0, 24.0})
                compare(object, space, x * scale, 2 * scale, .2 * scale, .45 * scale, 1.9 * scale);
        }
}

void mutations() {
    h3::Space space(48);
    auto object = fixture(space, 1.1, .15, 1, {{{0, 1, 0}, {1, 1, 1}}});
    prepare_object_geometry(object, space);
    compare(object, space, 0, .8, 0, .45, 1.9);
    object.colliders[0].center[0] = 9;
    object.colliders[0].half[0] = 2;
    // Keep an aggregate that is deliberately smaller than the changed shape.
    // Its original chart rejection is still wide enough at this boosted pose,
    // but it cannot prove the additional intrinsic sphere rejection.
    object.collision_bound = 1;
    require(reference(object, space, space.offset(object.position, 9, .8, 0, object.yaw), .45, 1.9, false),
            "stale aggregate fixture actually overlaps its mutated distant box");
    compare(object, space, 9, .8, 0, .45, 1.9);
    object.colliders[0].round = true;
    object.colliders[0].half[2] = .3;
    compare(object, space, 9, .8, 1.9, .45, 1.9);
    object.colliders[0].pitched = true;
    compare(object, space, 9.7, 1.1, 0, .45, 1.9);
    object.colliders.push_back({{-4, 1.8, 2}, {2, 1.8, 1}});
    object.position = space.point(1.6 * space.radius(), -.52, -.6);
    object.yaw = 1.2;
    object.scale = 1.7;
    object.collision_bound = 64;
    strict_boundaries(object, space, 1);
    object.colliders.erase(object.colliders.begin());
    object.pick_shapes[0].center[2] = 7;
    compare(object, space, -4, .5, 2, .45, 1.9);
    compare(object, space, 0, .5, 7, .035, .07, true);
    h3::Space other(8);
    strict_boundaries(object, other, 1);
    strict_boundaries(object, space, 1);
    object.colliders.clear();
    require(!object_overlap(object, space, object.position, .45, 1.9),
            "empty current collider vector remains clear after a populated geometry cache");
}

void placed_geometry() {
    const h3::Space space(48);
    Collider roof{{0, 3.2, 0}, {3, 1.2, 2}, false, true};
    roof.walkable_roof = true;
    auto object = fixture(space, .9, .2, 1,
                          {roof, {{-1.2, 1.5, .5}, {.45, 1.5, 1.8}},
                           {{2.9, 1.4, .2}, {1, 1.4, .5}, true}});
    object.collision_bound = collider_extent(object.colliders).value();
    prepare_object_geometry(object, space);
    constexpr double radius = .45;
    unsigned hits = 0, misses = 0;
    for (double x : {-11., -1.2, 0., 1.2, 1.64999999, 1.65, 1.65000001, 2.9, 5., 11.})
        for (double y : {-.02, 0., .8, 2.7, 3.18, 4.37, 6.})
            for (double z : {-.5, .2, 2.5}) {
                const auto feet = space.offset(object.position, x, y, z, object.yaw);
                require(placed_object_overlap(object, space, feet, radius, .3, false, false) ==
                            object_overlap(object, space, feet, radius, .3),
                        "placed point probe agrees with current shape bounds");
                for (bool airborne : {false, true}) {
                    const bool contact = placed_object_overlap(object, space, feet, radius, 1.9, true, airborne);
                    require(contact == object_body_overlap(object, space, feet, radius, 1.9, airborne),
                            "placed body agrees with current shape bounds");
                    contact ? ++hits : ++misses;
                }
            }
    require(hits && misses, "placed fixture includes both contacts and clearance");
}

void admissible_residuals() {
    for (double curvature : {8.0, 48.0, 160.0}) {
        h3::Space space(curvature);
        for (double radial : {.65, 3.5, 6.15, 9.0}) {
            auto object = fixture(space, radial, .25, 1, {{{0, 1.2, 0}, {1.3, 1.2, .8}}});
            auto feet = space.offset(object.position, 1.65, .2, .5, object.yaw);
            feet.t *= 1 + 2e-10;
            require(h3::valid(feet), "deliberately imperfect query remains inside public geometry domain");
            require(object_overlap(object, space, feet, .45, 1.9) ==
                        reference(object, space, feet, .45, 1.9, false),
                    "admissible query residual retains the original generic collision verdict");
            ++comparisons;
            object.position.t *= 1 + 2e-10;
            require(h3::valid(object.position),
                    "deliberately imperfect object pose remains inside public geometry domain");
            strict_boundaries(object, space, 1);
        }
    }
}
} // namespace

int main() {
    try {
        for (double curvature : {4.0, 8.0, 30.0, 48.0, 100.0, 160.0, 256.0})
            differential(curvature);
        mutations();
        placed_geometry();
        admissible_residuals();
        require(collisions > 1000 && clearances > 1000,
                "differential fixture exercises both native overlap and clear verdicts");
        std::cout << "PASS collider kernel (" << assertions << " assertions, " << comparisons
                  << " generic comparisons, " << collisions << " collisions, " << clearances << " clearances)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL collider kernel: " << error.what() << '\n';
        return 1;
    }
}
