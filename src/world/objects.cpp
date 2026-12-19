#include "world/objects.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
namespace curved {
namespace {
constexpr double support_tolerance = 1e-7;
GeometryBounds empty_bounds() {
    const double infinity = std::numeric_limits<double>::infinity();
    return {infinity, -infinity, infinity, -infinity, true, infinity, -infinity, infinity, -infinity};
}
void include(GeometryBounds &bounds, double x, double z) {
    bounds.min_x = std::min(bounds.min_x, x);
    bounds.max_x = std::max(bounds.max_x, x);
    bounds.min_z = std::min(bounds.min_z, z);
    bounds.max_z = std::max(bounds.max_z, z);
}
// For exp(P,V), Klein ratios are (P.x+w*V.x)/(P.t+w*V.t),
// w=tanh(|V|/L)/|V|. Relax w over its enclosing interval. Positive
// denominators make each coordinate linear-fractional in every box parameter,
// so interval corners give the same conservative bounds as the uncached owner.
bool project_corner(GeometryBounds &bounds, const WorldObject &o, h3::Vec v, double low_w, double high_w) {
    for (double w : {low_w, high_w}) {
        const double denominator = o.position.t + w * v.t;
        if (denominator <= 1e-10 || !std::isfinite(denominator))
            return false;
        const double x = (o.position.x + w * v.x) / denominator;
        const double y = (o.position.y + w * v.y) / denominator;
        const double z = (o.position.z + w * v.z) / denominator;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return false;
        include(bounds, x, z);
        bounds.min_y = std::min(bounds.min_y, y);
        bounds.max_y = std::max(bounds.max_y, y);
    }
    return true;
}
struct SphericalProjection {
    double cosine, min_weight, max_weight, ground_length;

    SphericalProjection(const h3::Space &h, double extent, double height)
        : cosine(std::cos(extent / h.radius())),
          min_weight(extent > 1e-10 ? std::sin(extent / h.radius()) / extent : 1 / h.radius()),
          max_weight(1 / h.radius()),
          ground_length((std::abs(height) + extent) / h.radius() < std::numbers::pi / 2
                            ? std::cos((std::abs(height) + extent) / h.radius())
                            : 0) {}

    void add(GeometryBounds &bounds, h3::Vec origin, h3::Vec tangent) const {
        if (ground_length <= 1e-8) {
            bounds.bounded = false;
            return;
        }
        // Relax the two radial coefficients and normal projection independently.
        // With positive ground length, each coordinate attains an extremum at an interval corner.
        for (double c : {cosine, 1.})
            for (double w : {min_weight, max_weight})
                for (double denominator : {ground_length, 1.}) {
                    include(bounds, (c * origin.x + w * tangent.x) / denominator,
                            (c * origin.z + w * tangent.z) / denominator);
                    const double t = (c * origin.t + w * tangent.t) / denominator;
                    bounds.min_t = std::min(bounds.min_t, t);
                    bounds.max_t = std::max(bounds.max_t, t);
                }
    }
};
double walk_bound(const WalkSurface &s) {
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(s.center[i]) || !std::isfinite(s.half[i]) || s.half[i] < 0)
            throw std::invalid_argument("Invalid authored walk surface");
    if (s.half[0] <= 0 || s.half[2] <= 0 || !std::isfinite(s.rise_x) || !std::isfinite(s.rise_z))
        throw std::invalid_argument("Invalid authored walk surface");
    const double x = std::abs(s.center[0]) + s.half[0], z = std::abs(s.center[2]) + s.half[2];
    const double y = std::abs(s.center[1]) + std::abs(s.rise_x) * s.half[0] + std::abs(s.rise_z) * s.half[2];
    const double bound = std::hypot(x, y, z);
    if (!std::isfinite(bound))
        throw std::invalid_argument("Walk surface exceeds finite numerical bounds");
    return bound;
}
} // namespace

const h3::Frame &object_frame(const WorldObject &o, const h3::Space &h) {
    auto &g = o.geometry;
    if (!g.valid || g.curvature != h.radius() || g.metric != h.geometry() || g.yaw != o.yaw || g.scale != o.scale ||
        g.position.t != o.position.t || g.position.x != o.position.x || g.position.y != o.position.y ||
        g.position.z != o.position.z) {
        if (!std::isfinite(o.yaw))
            throw std::invalid_argument("Invalid object orientation");
        const auto frame = h.frame(o.position, o.yaw);
        g.position = o.position;
        g.yaw = o.yaw;
        g.scale = o.scale;
        g.curvature = h.radius();
        g.metric = h.geometry();
        g.frame = frame;
        g.normal_height = h.height(o.position);
        g.valid = true;
        g.surfaces.clear();
        g.colliders.clear();
        ++g.frame_builds;
    }
    return g.frame;
}
const SurfaceGeometry &surface_geometry(const WorldObject &o, const h3::Space &h, std::size_t id,
                                        double inset) {
    const auto &frame = object_frame(o, h);
    auto &g = o.geometry;
    if (g.surfaces.size() != o.walk_surfaces.size())
        g.surfaces.resize(o.walk_surfaces.size());
    auto &entry = g.surfaces.at(id);
    const auto &s = o.walk_surfaces.at(id);
    if (entry.valid && entry.source == s && entry.inset == inset)
        return entry;
    if (!std::isfinite(inset) || inset < 0)
        throw std::invalid_argument("Invalid support inset");
    SurfaceGeometry next;
    next.source = s;
    next.inset = inset;
    next.bound = walk_bound(s);
    next.tolerance = support_tolerance * std::hypot(1.0, s.rise_x, s.rise_z);
    next.projected = empty_bounds();
    const double hx = s.half[0] - inset + support_tolerance, hz = s.half[2] - inset + support_tolerance;
    const double expanded = next.bound + support_tolerance * (2 + std::abs(s.rise_x) + std::abs(s.rise_z));
    const double height_extent = expanded + 2 * next.tolerance;
    const auto spherical = h.spherical() ? std::optional<SphericalProjection>{std::in_place, h, height_extent,
                                                                             g.normal_height}
                                         : std::nullopt;
    const double low_w = h.hyperbolic() && expanded > 1e-10
        ? std::tanh(expanded / h.radius()) / expanded : 1 / h.radius();
    double minimum_y = std::numeric_limits<double>::infinity(), maximum_y = -minimum_y;
    for (double xs : {-1.0, 1.0})
        for (double zs : {-1.0, 1.0}) {
            const double x = s.center[0] + xs * hx, z = s.center[2] + zs * hz,
                         y = s.center[1] + s.rise_x * (x - s.center[0]) + s.rise_z * (z - s.center[2]);
            const auto v = frame.east * x + frame.up * y + frame.north * z;
            minimum_y = std::min(minimum_y, v.y);
            maximum_y = std::max(maximum_y, v.y);
            if (spherical)
                spherical->add(next.projected, o.position, v);
            else if (!project_corner(next.projected, o, v, low_w, 1 / h.radius()))
                next.projected.bounded = false;
        }
    const bool bounded_height = h.flat() || (spherical
        ? spherical->ground_length > .5 && std::abs(h.dot(o.position, o.position) - 1) < 2e-13
        : height_extent / h.radius() < 12 && o.position.t < 256 &&
          std::abs(h3::dot(o.position, o.position) + 1) < 2e-13 * (1 + o.position.t * o.position.t));
    if (bounded_height) {
        // Vy is affine over this tolerance-expanded footprint. Relax both
        // positive radial coefficients of exp(O,V) independently, including
        // signed products and the accepted root's residual/termination error.
        const double residual_padding = std::abs(frame.up.y) * next.tolerance * 2;
        minimum_y -= residual_padding;
        maximum_y += residual_padding;
        const double c = h.cosine(height_extent / h.radius());
        const double inv_radius = 1 / h.radius();
        const double low = spherical ? spherical->min_weight : inv_radius;
        const double high = !h.hyperbolic() ? inv_radius
            : height_extent > 1e-10 ? std::sinh(height_extent / h.radius()) / height_extent : inv_radius;
        const double a = o.position.y, b = o.position.y * c;
        const double lo_y =
            std::min(a, b) + std::min({minimum_y * low, minimum_y * high, maximum_y * low, maximum_y * high});
        const double hi_y =
            std::max(a, b) + std::max({minimum_y * low, minimum_y * high, maximum_y * low, maximum_y * high});
        const double padding =
            2e-8 * (1 + h.radius()) * (1 + o.position.t * o.position.t) * (1 + expanded / h.radius());
        next.minimum_height = h.radius() * h.inverse_sine(spherical ? std::clamp(lo_y, -1., 1.) : lo_y) - padding;
        next.maximum_height = h.radius() * h.inverse_sine(spherical ? std::clamp(hi_y, -1., 1.) : hi_y) + padding;
        next.height_stretch = !h.hyperbolic() ? 1 :
            std::cosh(std::max(std::abs(next.minimum_height), std::abs(next.maximum_height)) / h.radius());
        next.height_bounded = std::isfinite(next.minimum_height) && std::isfinite(next.maximum_height) &&
                              std::isfinite(next.height_stretch);
    }
    next.valid = true;
    entry = next;
    ++g.surface_builds;
    return entry;
}
const ColliderGeometry &collider_geometry(const WorldObject &o, const h3::Space &h, std::size_t id) {
    const auto &frame = object_frame(o, h);
    auto &g = o.geometry;
    if (g.colliders.size() != o.colliders.size())
        g.colliders.resize(o.colliders.size());
    auto &entry = g.colliders.at(id);
    const auto &s = o.colliders.at(id);
    if (entry.valid && entry.source == s)
        return entry;
    ColliderGeometry next;
    next.source = s;
    auto half = s.half;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(s.center[i]) || !std::isfinite(half[i]) || half[i] < 0)
            throw std::invalid_argument("Invalid collider for structure index");
    if (s.round)
        half[0] = half[2] = std::max(half[0], half[2]);
    next.bound = std::hypot(std::abs(s.center[0]) + half[0], std::abs(s.center[1]) + half[1],
                            std::abs(s.center[2]) + half[2]);
    if (!std::isfinite(next.bound))
        throw std::invalid_argument("Collider exceeds finite numerical bounds");
    next.projected = empty_bounds();
    const auto spherical = h.spherical() ? std::optional<SphericalProjection>{std::in_place, h, next.bound,
                                                                             g.normal_height}
                                         : std::nullopt;
    const double low_w =
        h.hyperbolic() && next.bound > 1e-10 ? std::tanh(next.bound / h.radius()) / next.bound : 1 / h.radius();
    for (double xs : {-1.0, 1.0})
        for (double ys : {-1.0, 1.0})
            for (double zs : {-1.0, 1.0}) {
                const auto v = frame.east * (s.center[0] + xs * half[0]) +
                               frame.up * (s.center[1] + ys * half[1]) +
                               frame.north * (s.center[2] + zs * half[2]);
                if (spherical)
                    spherical->add(next.projected, o.position, v);
                else if (!project_corner(next.projected, o, v, low_w, 1 / h.radius()))
                    next.projected.bounded = false;
            }
    next.valid = true;
    entry = next;
    ++g.collider_builds;
    return entry;
}
void prepare_object_geometry(const WorldObject &o, const h3::Space &h) {
    object_frame(o, h);
    for (std::size_t i = 0; i < o.walk_surfaces.size(); ++i)
        surface_geometry(o, h, i);
    for (std::size_t i = 0; i < o.colliders.size(); ++i)
        collider_geometry(o, h, i);
}
h3::Vec light_position(const WorldObject &object, const h3::Space &space, const VisualRecipe::Light &light) {
    return space.offset(object.position, light.center[0] * object.scale, light.center[1] * object.scale,
                        light.center[2] * object.scale, object.yaw);
}
static bool stair_tread(const PartRecipe &part, const SurfaceRecipe &ramp) {
    const double x = part.center[0] - ramp.center[0], z = part.center[2] - ramp.center[2];
    const double half_x = part.size[0] * .5, half_z = part.size[2] * .5;
    // Tread boxes fit the ramp apart from small overhangs. Their tops follow
    // the slope across one tread's depth, which excludes rails and slabs.
    if (std::abs(x) + half_x > ramp.size[0] * .5 + .06 ||
        std::abs(z) + half_z > ramp.size[2] * .5 + .06)
        return false;
    const double half_rise = std::abs(ramp.rise_x) * half_x + std::abs(ramp.rise_z) * half_z;
    const double height = ramp.center[1] + ramp.rise_x * x + ramp.rise_z * z;
    const double top = part.center[1] + part.size[1] * .5;
    return half_rise > 0 && half_rise <= .18 && std::abs(top - height) <= half_rise + .025;
}
static bool stair_landing(const PartRecipe &part, const SurfaceRecipe &ramp) {
    auto uphill = [](double center, double half, double rise, double box_center) {
        return rise == 0 ? std::clamp(box_center, center - half, center + half)
                         : center + std::copysign(half, rise);
    };
    const double x = uphill(ramp.center[0], ramp.size[0] * .5, ramp.rise_x, part.center[0]);
    const double z = uphill(ramp.center[2], ramp.size[2] * .5, ramp.rise_z, part.center[2]);
    const double y = ramp.center[1] + ramp.rise_x * (x - ramp.center[0]) + ramp.rise_z * (z - ramp.center[2]);
    return std::abs(part.center[1] + part.size[1] * .5 - y) <= .075 &&
           std::abs(part.center[0] - x) <= part.size[0] * .5 + .06 &&
           std::abs(part.center[2] - z) <= part.size[2] * .5 + .06;
}
std::vector<Collider> recipe_colliders(const VisualRecipe &recipe, double scale) {
    std::vector<Collider> result;
    for (const auto &p : recipe.parts) {
        if (!p.solid)
            continue;
        Collider c{};
        c.material = p.material;
        for (int i = 0; i < 3; ++i) {
            c.center[i] = p.center[i] * scale;
            c.half[i] = p.size[i] * scale * .5;
        }
        if (p.primitive == Primitive::Cone) {
            c.round = true;
            c.half[0] = c.half[2] = std::max(p.size[0], p.size[2]) * scale;
            c.center[1] += c.half[1];
        } else if (p.primitive == Primitive::Roof) {
            c.pitched = true;
            c.walkable_roof = p.walkable;
            c.center[1] += c.half[1];
        } else if (p.primitive == Primitive::Ellipsoid) {
            for (int i = 0; i < 3; ++i)
                c.half[i] *= 2;
        } else if (p.primitive == Primitive::Box && p.material != AcousticMaterial::Rail) {
            for (std::size_t i = 0; i < recipe.surfaces.size(); ++i) {
                const auto &ramp = recipe.surfaces[i];
                // Match the solid treads to their authored slope regardless
                // of the footstep sound chosen for the walking surface.
                if (ramp.rise_x == 0 && ramp.rise_z == 0)
                    continue;
                if (!p.walkable && stair_tread(p, ramp)) {
                    c.stair_ramp = static_cast<int>(i);
                    break;
                }
                c.stair_landing |= stair_landing(p, ramp);
            }
        }
        result.push_back(c);
    }
    return result;
}
std::vector<WalkSurface> recipe_walk_surfaces(const VisualRecipe &recipe, double scale) {
    std::vector<WalkSurface> result;
    for (const auto &surface : recipe.surfaces) {
        WalkSurface authored;
        for (int i = 0; i < 3; ++i) {
            authored.center[i] = surface.center[i] * scale;
            authored.half[i] = surface.size[i] * scale * .5;
        }
        authored.rise_x = surface.rise_x;
        authored.rise_z = surface.rise_z;
        authored.material = surface.material;
        result.push_back(authored);
    }
    for (const auto &part : recipe.parts) {
        if (!part.walkable)
            continue;
        WalkSurface top;
        for (int i = 0; i < 3; ++i) {
            top.center[i] = part.center[i] * scale;
            top.half[i] = part.size[i] * scale * .5;
        }
        top.center[1] += top.half[1];
        top.half[1] = 0;
        top.material = part.material;
        if (part.primitive == Primitive::Roof) {
            // Each slope is an exact plane in the same log frame as the roof
            // mesh and collider. Both footprints include the ridge.
            top.half[0] *= .5;
            const double ridge_slope = part.size[1] / (part.size[0] * .5);
            for (const double side : {-1., 1.}) {
                auto slope = top;
                slope.center[0] += side * top.half[0];
                slope.rise_x = -side * ridge_slope;
                result.push_back(slope);
            }
        } else
            result.push_back(top);
    }
    return result;
}
h3::Vec closest_body_point(const WorldObject &o, const h3::Space &h, h3::Vec from) {
    const auto &frame = object_frame(o, h);
    const auto v = h.log(o.position, from);
    const double x = h.dot(v, frame.east), y = h.dot(v, frame.up), z = h.dot(v, frame.north);
    h3::Vec local{};
    double best = 1e9;
    for (const auto &shape : o.colliders) {
        double sx = std::clamp(x, shape.center[0] - shape.half[0], shape.center[0] + shape.half[0]);
        double sz = std::clamp(z, shape.center[2] - shape.half[2], shape.center[2] + shape.half[2]);
        double sy = std::clamp(y, shape.center[1] - shape.half[1], shape.center[1] + shape.half[1]);
        if (shape.pitched)
            sy = std::min(sy, shape.center[1] - shape.half[1] +
                                  2 * shape.half[1] * (1 - std::abs(sx - shape.center[0]) / shape.half[0]));
        if (shape.round) {
            const double dx = x - shape.center[0], dz = z - shape.center[2];
            const double factor = std::min(1.0, shape.half[0] / std::max(.001, std::hypot(dx, dz)));
            sx = shape.center[0] + dx * factor;
            sz = shape.center[2] + dz * factor;
        }
        const double distance = (sx - x) * (sx - x) + (sy - y) * (sy - y) + (sz - z) * (sz - z);
        if (distance < best) {
            best = distance;
            local = frame.east * sx + frame.up * sy + frame.north * sz;
        }
    }
    return h.exp(o.position, local);
}
std::optional<double> collider_extent(const std::vector<Collider> &shapes) {
    double squared_extent = 0;
    for (const auto &c : shapes) {
        const double horizontal = c.round ? std::max(c.half[0], c.half[2]) : 0;
        const double x = std::abs(c.center[0]) + (c.round ? horizontal : c.half[0]),
                     y = std::abs(c.center[1]) + c.half[1],
                     z = std::abs(c.center[2]) + (c.round ? horizontal : c.half[2]);
        const double squared = x * x + y * y + z * z;
        if (!std::isfinite(squared) || !(c.half[0] >= 0 && c.half[1] >= 0 && c.half[2] >= 0))
            return {};
        squared_extent = std::max(squared_extent, squared);
    }
    return std::sqrt(squared_extent);
}
static bool query_overlap(const WorldObject &o, const h3::Space &h, h3::Vec feet, double radius, double height,
                          bool picking, AcousticMaterial *material, bool body, bool airborne = false,
                          bool retained_extent = false) {
    const auto &shapes = picking ? o.pick_shapes : o.colliders;
    if (shapes.empty())
        return false;
    if (h.spherical() && h.dot(o.position, feet) < .4) {
        const double separation = h.dist(o.position, feet);
        const bool reachable = std::any_of(shapes.begin(), shapes.end(), [&](const Collider &shape) {
            const double x = std::abs(shape.center[0]) + shape.half[0];
            const double y = std::abs(shape.center[1]) + shape.half[1];
            const double z = std::abs(shape.center[2]) +
                             (shape.round ? std::max(shape.half[0], shape.half[2]) : shape.half[2]);
            return std::hypot(x, y, z) + radius + height + 1e-5 >= separation;
        });
        if (!reachable)
            return false;
    }
    // H2 projection is 1-Lipschitz and its Klein metric is >=L² Euclidean.
    // This cheap conservative rejection avoids logarithms for distant props.
    if (!h.spherical()) {
        const double bound = ((picking ? o.radius : o.collision_bound) + radius + height) / h.radius();
        const double dx = feet.x / feet.t - o.position.x / o.position.t;
        const double dz = feet.z / feet.t - o.position.z / o.position.t;
        if (dx * dx + dz * dz > bound * bound)
            return false;
    }
    const auto &f = object_frame(o, h);
    auto overlap = [&](double x, double y, double z, double tolerance) -> std::optional<bool> {
        constexpr double foot_skin = 2e-6;
        const auto inside_ramp = [&](const WalkSurface &s) {
            return std::abs(x - s.center[0]) <= s.half[0] + foot_skin &&
                   std::abs(z - s.center[2]) <= s.half[2] + foot_skin;
        };
        const auto ramp_height = [&](const WalkSurface &s) {
            return s.center[1] + s.rise_x * (x - s.center[0]) + s.rise_z * (z - s.center[2]);
        };
        for (const auto &c : shapes) {
            const double low = c.center[1] - c.half[1] + .03, high = c.center[1] + c.half[1] - .03;
            if (tolerance > 0 && (std::abs(y + height - low) <= tolerance || std::abs(y - high) <= tolerance))
                return {};
            if (y + height < low || y > high)
                continue;
            const double dx = std::abs(x - c.center[0]), dz = std::abs(z - c.center[2]);
            if (airborne && (c.stair_ramp >= 0 || c.stair_landing) &&
                dx <= c.half[0] + radius + tolerance && dz <= c.half[2] + radius + tolerance) {
                // Use the exact log frame for stair contacts near the feet.
                if (tolerance > 0)
                    return {};
                const double top = c.center[1] + c.half[1];
                const double step = body_step_clearance(radius);
                const bool low_edge = (dx > c.half[0] || dz > c.half[2]) && y + step >= top;
                if (c.stair_ramp >= 0 && static_cast<std::size_t>(c.stair_ramp) < o.walk_surfaces.size()) {
                    // Above a tread the ramp owns foot contact. At its edge,
                    // a nearby low riser may overlap the side of the foot.
                    const auto &ramp = o.walk_surfaces[c.stair_ramp];
                    if (inside_ramp(ramp) ? y + foot_skin >= ramp_height(ramp) : low_edge)
                        continue;
                }
                if (c.stair_landing && low_edge &&
                    std::any_of(o.walk_surfaces.begin(), o.walk_surfaces.end(), [&](const WalkSurface &s) {
                        if ((s.rise_x == 0 && s.rise_z == 0) || !inside_ramp(s))
                            return false;
                        const double slope = ramp_height(s);
                        return y + foot_skin >= slope && slope + step >= top;
                    }))
                    continue;
            }
            if (c.pitched) {
                if (body && c.walkable_roof && c.half[0] > 0) {
                    // A standing body is anchored by its feet at the support
                    // point. Using its full shoulder radius at foot level
                    // would collide with the uphill side at every slope.
                    constexpr double edge = 1e-6, foot_skin = .02;
                    const double width = c.half[0] + edge, depth = c.half[2] + edge;
                    if (tolerance > 0 && (std::abs(dx - width) <= tolerance ||
                                          std::abs(dz - depth) <= tolerance))
                        return {};
                    if (dx <= width && dz <= depth) {
                        const double foot_top = c.center[1] + c.half[1] -
                                                2 * c.half[1] * std::min(dx / c.half[0], 1.0);
                        if (tolerance > 0 && std::abs(y - foot_top + foot_skin) <= tolerance *
                                (1 + 2 * std::abs(c.half[1] / c.half[0])))
                            return {};
                        if (y >= foot_top - foot_skin)
                            continue;
                    }
                }
                const double top = c.center[1] - c.half[1] +
                                   2 * c.half[1] * (1 - std::clamp((dx - radius) / c.half[0], 0.0, 1.0));
                if (tolerance > 0 &&
                    (c.half[0] <= 0 ||
                     std::abs(y - top - radius) <= tolerance * (1 + 2 * std::abs(c.half[1] / c.half[0]))))
                    return {};
                if (y > top + radius)
                    continue;
            }
            if (c.round) {
                const double distance = std::hypot(dx, dz), reach = c.half[0] + radius;
                if (tolerance > 0 && std::abs(distance - reach) <= 2 * tolerance)
                    return {};
                if (distance < reach) {
                    if (material)
                        *material = c.material;
                    return true;
                }
            } else {
                const double ox = std::max(0.0, dx - c.half[0]), oz = std::max(0.0, dz - c.half[2]);
                const double distance_squared = ox * ox + oz * oz, reach_squared = radius * radius;
                if (tolerance > 0 &&
                    std::abs(distance_squared - reach_squared) <= (2 * (ox + oz) + 4 * tolerance) * tolerance)
                    return {};
                if (distance_squared < reach_squared) {
                    if (material)
                        *material = c.material;
                    return true;
                }
            }
        }
        return false;
    };
    const double boost =
        std::max({o.position.t, feet.t, std::abs(f.east.t), std::abs(f.up.t), std::abs(f.north.t)});
    auto roundoff_point = [](h3::Vec p) {
        return h3::finite(p) && p.t > 0 && std::abs(h3::dot(p, p) + 1) <= 2e-13 * (1 + p.t * p.t);
    };
    // Public validation also admits deliberately approximate hyperboloid
    // points. Preserve the generic owner's arithmetic for those wider residuals.
    if (h.hyperbolic() && boost < 256 && roundoff_point(o.position) && roundoff_point(feet) && std::isfinite(radius) &&
        radius >= 0 && std::isfinite(height) && height >= 0) {
        const auto extent = retained_extent ? std::optional{o.collision_bound} : collider_extent(shapes);
        if (extent) {
            const double margin = 2e-7 * h.radius() * (1 + o.position.t + feet.t);
            const double r = (*extent + radius + height + margin) / (2 * h.radius());
            // If the local body equation can overlap, |log_O(feet)| is no
            // greater than shape extent + radius + height. For 0<=r<1,
            // sinh(r)<=r/(1-r^2), so this rational half-chord bound rejects
            // intrinsically distant candidates without another transcendental.
            if (r < 1) {
                const double limit = 2 * r / (1 - r * r);
                const auto chord = feet - o.position;
                if (h3::dot(chord, chord) > limit * limit)
                    return false;
            }
            // In an orthonormal frame, the tangent components of Q-P are
            // sinh(d/L) times its unit log direction. This is the native H3
            // logarithm expressed directly in the collision owner's frame.
            const auto delta = feet - o.position;
            const double x = h3::dot(delta, f.east), y = h3::dot(delta, f.up), z = h3::dot(delta, f.north);
            const double n = std::sqrt(x * x + y * y + z * z);
            const double scale = h.radius() * (n > 1e-8 ? std::asinh(n) / n : 1 - n * n / 6);
            // A strict boundary keeps the original generic arithmetic. The
            // guard grows with boost to cover subtraction and frame residuals;
            // large boosts take that original path for the entire query.
            const double tolerance =
                4e-11 * h.radius() * (1 + boost * boost) + 2e-14 * (1 + *extent + radius + height);
            if (const auto verdict = overlap(scale * x, scale * y, scale * z, tolerance))
                return *verdict;
        }
    }
    const auto v = h.log(o.position, feet);
    return *overlap(h.dot(v, f.east), h.dot(v, f.up), h.dot(v, f.north), 0);
}
bool object_overlap(const WorldObject &o, const h3::Space &h, h3::Vec feet, double radius, double height,
                    bool picking, AcousticMaterial *material) {
    return query_overlap(o, h, feet, radius, height, picking, material, false);
}
bool object_body_overlap(const WorldObject &o, const h3::Space &h, h3::Vec feet, double radius,
                         double height, bool airborne) {
    return query_overlap(o, h, feet, radius, height, false, nullptr, true, airborne);
}
bool placed_object_overlap(const WorldObject &o, const h3::Space &h, h3::Vec feet, double radius,
                           double height, bool body, bool airborne) {
    return query_overlap(o, h, feet, radius, height, false, nullptr, body, airborne, true);
}
} // namespace curved
