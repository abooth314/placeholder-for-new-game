#include "world/structure.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <unordered_set>

namespace curved {
namespace {
constexpr double chart_padding = 2e-9;
constexpr double support_tolerance = 1e-7;

std::uint64_t bucket_key(int x, int z) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(z);
}
int cell_at(double chart, double cell, double limit) {
    return static_cast<int>(std::floor(std::clamp(chart, -limit, limit) / cell));
}
double object_bound(const WorldObject &o, const h3::Space &space) {
    if (!space.valid(o.position) || !std::isfinite(o.yaw) || !std::isfinite(o.radius) || o.radius < 0 ||
        !std::isfinite(o.height) || o.height < 0 || !std::isfinite(o.collision_bound) ||
        o.collision_bound < 0)
        throw std::invalid_argument("Invalid object for structure index");
    double result = std::max({o.radius, o.height, o.collision_bound});
    auto shapes = [&](const std::vector<Collider> &list) {
        for (const auto &s : list) {
            std::array<double, 3> bound{};
            for (int i = 0; i < 3; ++i) {
                if (!std::isfinite(s.center[i]) || !std::isfinite(s.half[i]) || s.half[i] < 0)
                    throw std::invalid_argument("Invalid collider for structure index");
                bound[i] = std::abs(s.center[i]) + s.half[i];
            }
            if (s.round)
                bound[2] = std::abs(s.center[2]) + std::max(s.half[0], s.half[2]);
            result = std::max(result, std::hypot(bound[0], bound[1], bound[2]));
        }
    };
    shapes(o.colliders);
    shapes(o.pick_shapes);
    for (std::size_t id = 0; id < o.walk_surfaces.size(); ++id)
        result = std::max(result, surface_geometry(o, space, id).bound);
    if (!std::isfinite(result))
        throw std::invalid_argument("Object exceeds finite structure index bounds");
    return result;
}

struct ChartBounds {
    double min_x = std::numeric_limits<double>::infinity(), max_x = -min_x;
    double min_z = min_x, max_z = max_x;
    double min_t = min_x, max_t = max_x;
};
bool physical_bounds(ChartBounds &bounds, const WorldObject &o, const h3::Space &space, double &max_extent) {
    bool safe = true;
    auto include = [&](double extent, const GeometryBounds &p) {
        max_extent = std::max(max_extent, extent);
        safe &= p.bounded;
        if (p.bounded) {
            bounds.min_x = std::min(bounds.min_x, p.min_x);
            bounds.max_x = std::max(bounds.max_x, p.max_x);
            bounds.min_z = std::min(bounds.min_z, p.min_z);
            bounds.max_z = std::max(bounds.max_z, p.max_z);
            if (space.spherical()) {
                bounds.min_t = std::min(bounds.min_t, p.min_t);
                bounds.max_t = std::max(bounds.max_t, p.max_t);
            }
        }
    };
    for (std::size_t id = 0; id < o.colliders.size(); ++id) {
        const auto &geometry = collider_geometry(o, space, id);
        include(geometry.bound, geometry.projected);
    }
    for (std::size_t id = 0; id < o.walk_surfaces.size(); ++id) {
        const auto &geometry = surface_geometry(o, space, id);
        include(geometry.bound, geometry.projected);
    }
    return safe;
}
bool clip_axis(double start, double end, double low, double high, double &enter, double &exit) {
    const double delta = end - start;
    if (std::abs(delta) < 1e-12)
        return std::min(start, end) <= high && std::max(start, end) >= low;
    const double a = (low - start) / delta, b = (high - start) / delta;
    enter = std::max(enter, std::min(a, b));
    exit = std::min(exit, std::max(a, b));
    return enter <= exit;
}
struct LocalPoint {
    h3::Vec point, tangent;
    double x, y, z;
};
LocalPoint local_point(const h3::Space &space, const WorldObject &o, const h3::Frame &frame, h3::Vec base,
                       double height) {
    const auto point = space.lift(base, height);
    const auto v = space.log(o.position, point);
    return {point, v, space.dot(v, frame.east), space.dot(v, frame.up), space.dot(v, frame.north)};
}

struct NormalRay {
    const h3::Space &space;
    const WorldObject &object;
    const h3::Frame &frame;
    h3::Vec base;
    std::array<double, 3> ground, vertical;
    double radial_ground;
    bool bounded;

    NormalRay(const h3::Space &s, const WorldObject &o, const h3::Frame &f, h3::Vec b)
        : space(s), object(o), frame(f), base(b),
          ground{s.dot(b, f.east), s.dot(b, f.up), s.dot(b, f.north)},
          vertical{f.east.y, f.up.y, f.north.y},
          radial_ground(s.spherical() ? s.dot(o.position, b) : 0),
          bounded(!s.hyperbolic() || (std::max({o.position.t, b.t, std::abs(f.east.t), std::abs(f.up.t), std::abs(f.north.t)}) <
                      256 &&
                  std::abs(h3::dot(o.position, o.position) + 1) < 2e-13 * (1 + o.position.t * o.position.t) &&
                  std::abs(h3::dot(b, b) + 1) < 2e-13 * (1 + b.t * b.t))) {
        if (s.flat()) {
            const auto v = s.log(o.position, b);
            ground = {s.dot(v, f.east), s.dot(v, f.up), s.dot(v, f.north)};
        }
    }

    LocalPoint at(double height) const {
        if (space.flat())
            return {{}, {}, ground[0] + height * vertical[0], ground[1] + height * vertical[1],
                    ground[2] + height * vertical[2]};
        if (!bounded || std::abs(height) > 4 * space.radius())
            return local_point(space, object, frame, base, height);
        const double c = space.cosine(height / space.radius()), s = space.sine(height / space.radius());
        const double x = c * ground[0] + s * vertical[0];
        const double y = c * ground[1] + s * vertical[1];
        const double z = c * ground[2] + s * vertical[2];
        // For an orthonormal tangent frame, these three components of Q are
        // sine(d/L) times its unit log direction. The entire normal ray shares
        // its inner products with B and U, so no exp/log or new dot products
        // are needed in the scalar root iterations. Keep the generic owner at
        // large boosts, where subtraction of frame coefficients loses precision.
        const double n = space.spherical() ? std::sqrt(x * x + y * y + z * z) : std::hypot(x, y, z);
        const double radial = c * radial_ground + s * object.position.y;
        if (space.spherical() && n < 1e-8 && radial < 0)
            return local_point(space, object, frame, base, height);
        const double scale = space.radius() *
                             (n > 1e-8 ? (space.spherical() ? std::atan2(n, radial) : std::asinh(n)) / n
                                       : 1 + (space.spherical() ? 1 : -1) * n * n / 6);
        return {{}, {}, scale * x, scale * y, scale * z};
    }

    void materialize(LocalPoint &point, double height) const {
        if (point.point.t != 0)
            return;
        point.point = space.lift(base, height);
        point.tangent = frame.east * point.x + frame.up * point.y + frame.north * point.z;
    }
};
double residual(const LocalPoint &p, const WalkSurface &s) {
    return p.y - s.center[1] - s.rise_x * (p.x - s.center[0]) - s.rise_z * (p.z - s.center[2]);
}
h3::Vec exp_derivative(const h3::Space &space, h3::Vec origin, h3::Vec point, h3::Vec v, h3::Vec w,
                       bool inverse = false) {
    const double squared = std::max(0.0, space.dot(v, v));
    if (squared < 1e-16)
        return space.transport(origin, point, w);
    const double r = std::sqrt(squared) / space.radius();
    const double scale = r < 1e-5 ? 1 + (space.spherical() ? -1 : 1) * r * r / 6 + r * r * r * r / 120
                                  : space.sine(r) / r;
    const auto parallel = v * (space.dot(v, w) / squared);
    const auto perpendicular = w - parallel;
    return space.transport(origin, point, parallel + perpendicular * (inverse ? 1 / scale : scale));
}
} // namespace

StructureIndex::StructureIndex(double cell_metres) : cell_metres_(cell_metres) {
    if (!std::isfinite(cell_metres) || cell_metres < 1 || cell_metres > 64)
        throw std::invalid_argument("Structure index cells must be 1..64 metres");
}
StructureIndex::StructureIndex(const Terrain &terrain, const std::vector<const WorldObject *> &objects,
                               double cell_metres)
    : StructureIndex(cell_metres) {
    rebuild(terrain, objects);
}
void StructureIndex::clear() {
    objects_.clear();
    kinematic_.clear();
    object_ids_.clear();
    buckets_.clear();
    max_log_extent_ = 0;
    physical_only_ = false;
}
void StructureIndex::rebuild(const Terrain &terrain, const std::vector<const WorldObject *> &objects,
                             bool physical_only) {
    StructureIndex next(cell_metres_);
    next.space_ = terrain.space();
    next.cell_ = cell_metres_ / next.space_.radius();
    const double limit = next.space_.chart_bound();
    next.physical_only_ = physical_only;
    next.objects_.reserve(objects.size());
    next.object_ids_.reserve(objects.size());
    std::unordered_set<const WorldObject *> retained;
    retained.reserve(objects.size());
    for (const auto *object : objects) {
        if (!object)
            throw std::invalid_argument("Null structure index object");
        if (!retained.insert(object).second)
            continue;
        if (physical_only && object->colliders.empty() && object->walk_surfaces.empty())
            continue;
        const double extent = object_bound(*object, terrain.space());
        const double radius = extent / next.space_.radius() + chart_padding;
        prepare_object_geometry(*object, terrain.space());
        const auto k = terrain.space().chart(object->position);
        Bounds bounds{object, std::max(-limit, k[0] - radius), std::min(limit, k[0] + radius),
                      std::max(-limit, k[1] - radius), std::min(limit, k[1] + radius)};
        if (next.space_.spherical()) {
            const auto [min_x, max_x, min_z, max_z, min_t, max_t] = next.query_window(object->position, extent);
            bounds = {object, min_x, max_x, min_z, max_z, min_t, max_t};
        }
        if (physical_only) {
            ChartBounds physical;
            if (physical_bounds(physical, *object, terrain.space(), next.max_log_extent_)) {
                bounds = {object, std::max(-limit, physical.min_x - chart_padding),
                          std::min(limit, physical.max_x + chart_padding),
                          std::max(-limit, physical.min_z - chart_padding),
                          std::min(limit, physical.max_z + chart_padding)};
                if (next.space_.spherical()) {
                    bounds.min_t = std::max(-1., physical.min_t - chart_padding);
                    bounds.max_t = std::min(1., physical.max_t + chart_padding);
                }
            }
        }
        const auto id = next.objects_.size();
        next.objects_.push_back(bounds);
        next.object_ids_.emplace(object, id);
        if (object->kinematic) {
            next.kinematic_.push_back(id);
            continue;
        }
        for (int x = cell_at(bounds.min_x, next.cell_, limit); x <= cell_at(bounds.max_x, next.cell_, limit); ++x)
            for (int z = cell_at(bounds.min_z, next.cell_, limit); z <= cell_at(bounds.max_z, next.cell_, limit); ++z)
                next.buckets_[bucket_key(x, z)].push_back(id);
    }
    *this = std::move(next);
}
double StructureIndex::expanded_radius(double radius) const {
    double bound = radius;
    if (physical_only_ && space_.hyperbolic() && radius > 0 && radius / space_.radius() < 2) {
        // Native narrow phases expand bodies in the object's log frame. The
        // exponential map stretches transverse offsets by sinh(r)/r; a cached
        // global bound covers that expansion without visiting every object.
        const double r = (max_log_extent_ + radius) / space_.radius();
        const double stretch = r < 1e-5 ? 1 + r * r / 6
                               : r > 20 ? std::numeric_limits<double>::infinity()
                                        : std::sinh(r) / r;
        bound *= stretch;
    }
    return bound;
}
StructureIndex::QueryWindow StructureIndex::query_window(h3::Vec point, double radius) const {
    if (!space_.valid(point) || !std::isfinite(radius) || radius < 0)
        throw std::invalid_argument("Structure query needs a valid native point and finite nonnegative radius");
    const double bound = expanded_radius(radius);
    const double limit = space_.chart_bound();
    if (!std::isfinite(bound) || (!space_.flat() && radius / space_.radius() >= 2))
        return {-limit, limit, -limit, limit};
    const auto [min_x, max_x, min_z, max_z] = space_.chart_window(point, bound);
    QueryWindow window{std::max(-limit, min_x - chart_padding), std::min(limit, max_x + chart_padding),
                       std::max(-limit, min_z - chart_padding), std::min(limit, max_z + chart_padding)};
    if (space_.spherical() && (min_x > -1 || max_x < 1 || min_z > -1 || max_z < 1)) {
        // The spherical window expands each ground coordinate by the same
        // chord bound. At least one unclamped edge retains that whole bound.
        const double weight = space_.normal_scale(point);
        const double x = point.x / weight, z = point.z / weight, t = point.t / weight;
        const double padding = std::max({x - min_x, max_x - x, z - min_z, max_z - z}) + chart_padding;
        window.min_t = std::max(-1., t - padding);
        window.max_t = std::min(1., t + padding);
    }
    return window;
}
StructureIndex::Bounds StructureIndex::current_bounds(const Bounds &retained) const {
    if (!retained.object->kinematic)
        return retained;
    const auto &object = *retained.object;
    const auto window = query_window(object.position, object_bound(object, space_));
    return {&object, window.min_x, window.max_x, window.min_z, window.max_z, window.min_t, window.max_t};
}
bool StructureIndex::may_overlap(const WorldObject &object, const QueryWindow &window) const {
    const auto found = object_ids_.find(&object);
    if (found == object_ids_.end() || !object.enabled)
        return false;
    const auto bounds = current_bounds(objects_[found->second]);
    return bounds.min_x <= window.max_x && bounds.max_x >= window.min_x &&
           bounds.min_z <= window.max_z && bounds.max_z >= window.min_z &&
           bounds.min_t <= window.max_t && bounds.max_t >= window.min_t;
}
std::vector<std::size_t> StructureIndex::bucket_candidates(const QueryWindow &window) const {
    const auto [min_x, max_x, min_z, max_z, min_t, max_t] = window;
    const double limit = space_.chart_bound();
    std::vector<std::size_t> candidates = kinematic_;
    for (int x = cell_at(min_x, cell_, limit); x <= cell_at(max_x, cell_, limit); ++x)
        for (int z = cell_at(min_z, cell_, limit); z <= cell_at(max_z, cell_, limit); ++z)
            if (const auto it = buckets_.find(bucket_key(x, z)); it != buckets_.end())
                candidates.insert(candidates.end(), it->second.begin(), it->second.end());
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    return candidates;
}
std::vector<const WorldObject *> StructureIndex::query(h3::Vec point, double radius) const {
    const auto window = query_window(point, radius);
    const auto [min_x, max_x, min_z, max_z, min_t, max_t] = window;
    const auto candidates = bucket_candidates(window);
    std::vector<const WorldObject *> result;
    result.reserve(candidates.size());
    for (const auto id : candidates) {
        const auto b = current_bounds(objects_[id]);
        if (b.object->enabled && b.min_x <= max_x && b.max_x >= min_x && b.min_z <= max_z && b.max_z >= min_z &&
            b.min_t <= max_t && b.max_t >= min_t)
            result.push_back(b.object);
    }
    return result;
}

std::vector<StructureIndex::RayCandidate> StructureIndex::ray_candidates(h3::Vec from, h3::Vec to,
                                                                          double radius) const {
    const auto [x0, z0] = space_.chart_ground(from);
    const auto [x1, z1] = space_.chart_ground(to);
    // Klein coordinates are 1/L-Lipschitz. Use the same expansion as metric
    // queries for probes defined in the object's log frame.
    const double pad = expanded_radius(radius) / space_.radius() + 2 * chart_padding;
    const auto candidates = bucket_candidates({std::min(x0, x1) - pad, std::max(x0, x1) + pad,
                                                std::min(z0, z1) - pad, std::max(z0, z1) + pad});
    std::vector<RayCandidate> result;
    for (const auto id : candidates) {
        const auto b = current_bounds(objects_[id]);
        if (!b.object->enabled || b.object->colliders.empty())
            continue;
        double enter = 0, exit = 1;
        if (!clip_axis(x0, x1, b.min_x - pad, b.max_x + pad, enter, exit) ||
            !clip_axis(z0, z1, b.min_z - pad, b.max_z + pad, enter, exit))
            continue;
        // A stand, gate or tunnel can have a large shared footprint even
        // when the ray passes through empty space. The geodesic is straight
        // in all three Klein coordinates. Keep the hull of all projected
        // collider spans, with the same metric expansion as sight_coverage.
        // Only the normal narrow phase on the original ray can block sight.
        if (physical_only_ && space_.hyperbolic() && !b.object->kinematic &&
            radius >= 0 && radius / space_.radius() < 2 && std::isfinite(pad) &&
            from.t > 0 && to.t > 0) {
            double first = 1, last = 0;
            const double y0 = from.y / from.t, y1 = to.y / to.t;
            for (std::size_t i = 0; i < b.object->colliders.size(); ++i) {
                const auto &box = collider_geometry(*b.object, space_, i).projected;
                if (!box.bounded) {
                    first = enter;
                    last = exit;
                    break;
                }
                double a = enter, z = exit;
                if (clip_axis(y0, y1, box.min_y - pad, box.max_y + pad, a, z) &&
                    clip_axis(x0, x1, box.min_x - pad, box.max_x + pad, a, z) &&
                    clip_axis(z0, z1, box.min_z - pad, box.max_z + pad, a, z)) {
                    first = std::min(first, a);
                    last = std::max(last, z);
                }
            }
            if (first > last)
                continue;
            enter = first;
            exit = last;
        }
        result.push_back({b.object, enter, exit});
    }
    return result;
}

std::vector<StructureIndex::QueryWindow> StructureIndex::sight_bounds(double radius) const {
    const double pad = expanded_radius(radius) / space_.radius() + 2 * chart_padding;
    std::vector<QueryWindow> result;
    for (const auto &bounds : objects_) {
        const auto &object = *bounds.object;
        if (!object.enabled)
            continue;
        for (std::size_t i = 0; i < object.colliders.size(); ++i) {
            const auto &box = collider_geometry(object, space_, i).projected;
            result.push_back(box.bounded ? QueryWindow{box.min_x - pad, box.max_x + pad,
                                                       box.min_z - pad, box.max_z + pad}
                                         : QueryWindow{-1, 1, -1, 1});
        }
    }
    return result;
}

SightCoverage StructureIndex::sight_coverage(const SightVolume &from, const SightVolume &to) const {
    if (!physical_only_ || !space_.hyperbolic())
        return SightCoverage::Unknown;
    const double pad = expanded_radius(sight_probe_reach) / space_.radius() + 2 * chart_padding;
    const auto candidates = bucket_candidates({std::min(from.low[0], to.low[0]) - pad,
                                                std::max(from.high[0], to.high[0]) + pad,
                                                std::min(from.low[2], to.low[2]) - pad,
                                                std::max(from.high[2], to.high[2]) + pad});
    bool clear = true;
    const double sample_span = sight_sample_span(from, to);
    for (const auto id : candidates) {
        const auto &object = *objects_[id].object;
        if (!object.enabled)
            continue;
        for (std::size_t i = 0; i < object.colliders.size(); ++i) {
            const auto &box = collider_geometry(object, space_, i).projected;
            if (!box.bounded) {
                clear = false;
                continue;
            }
            double enter = 0, exit = 1;
            const auto clip = [&](unsigned axis, double low, double high) {
                // At the same segment parameter, every ray lies between the
                // interpolated low and high corners of the endpoint volumes.
                // Both overlap inequalities must hold at a common parameter.
                return clip_axis(from.low[axis], to.low[axis], -2., high + pad, enter, exit) &&
                       clip_axis(from.high[axis], to.high[axis], low - pad, 2., enter, exit);
            };
            if (!clip(0, box.min_x, box.max_x) || !clip(2, box.min_z, box.max_z) || !clip(1, box.min_y, box.max_y))
                continue;
            clear = false;
            const auto &shape = object.colliders[i];
            if (shape.round || shape.pitched || sample_span <= sight_structure_spacing / space_.radius())
                continue;
            // A metric ball about the box centre can be certified inside
            // the native log-space box without approximating thin walls.
            // The inverse exponential in H3 is 1-Lipschitz.
            const double radius = std::min({shape.half[0], shape.half[1] - .03, shape.half[2]}) - .002;
            if (radius <= sight_structure_spacing * .5)
                continue;
            const auto centre = space_.offset(object.position, shape.center[0], shape.center[1], shape.center[2], object.yaw);
            const std::array centre_chart{centre.x / centre.t, centre.y / centre.t, centre.z / centre.t};
            // In Klein coordinates a Euclidean ball of this radius around
            // the projected centre is inside the native ball. The metric's
            // largest stretch is L/(1-|k|²) on the enclosing neighbourhood.
            const double centre_norm = std::hypot(centre_chart[0], centre_chart[1], centre_chart[2]);
            const double outer_norm = centre_norm + radius / space_.radius();
            if (outer_norm >= 1)
                continue;
            const double half = radius * (1 - outer_norm * outer_norm) / (std::sqrt(3.) * space_.radius());
            if (half <= 0)
                continue;
            enter = 0;
            exit = 1;
            bool all_inside = true;
            for (unsigned axis = 0; axis < 3 && all_inside; ++axis) {
                const double low = centre_chart[axis] - half, high = centre_chart[axis] + half;
                all_inside = clip_axis(from.low[axis], to.low[axis], low, 2., enter, exit) &&
                             clip_axis(from.high[axis], to.high[axis], -2., high, enter, exit);
            }
            if (all_inside && (exit - enter) * sample_span > sight_structure_spacing / space_.radius() + 1e-8)
                return SightCoverage::Blocked;
        }
    }
    return clear ? SightCoverage::Clear : SightCoverage::Unknown;
}

static std::vector<StructureSupport> support_samples(const WorldObject &o, const h3::Space &space,
                                                     h3::Vec desired, double inset, bool derivatives,
                                                     const SupportRiseRange *admission = nullptr) {
    if (!space.valid(o.position) || !space.valid(desired) || !std::isfinite(o.yaw) || !std::isfinite(inset) ||
        inset < 0)
        throw std::invalid_argument("Support query needs valid native points, yaw and nonnegative inset");
    if (admission &&
        (!space.valid(admission->previous) || !std::isfinite(admission->minimum_rise) ||
         !std::isfinite(admission->maximum_rise) || admission->minimum_rise > admission->maximum_rise))
        throw std::invalid_argument("Support admission needs a valid origin and ordered finite rise bounds");
    std::vector<StructureSupport> result;
    if (!o.enabled || o.walk_surfaces.empty())
        return result;
    const auto base = space.ground(desired);
    const auto &frame = object_frame(o, space);
    const bool spherical = space.spherical();
    const auto roundoff_point = [&](h3::Vec point) {
        if (space.flat())
            return true;
        return spherical ? std::abs(space.dot(point, point) - 1) < 2e-13
                         : point.t < 256 && std::abs(h3::dot(point, point) + 1) < 2e-13 * (1 + point.t * point.t);
    };
    const bool prune_safe = admission && roundoff_point(admission->previous) && roundoff_point(base);
    std::optional<std::array<double, 2>> previous_ray;
    std::optional<NormalRay> normal_ray;
    const double origin_height = o.geometry.normal_height;
    double desired_height = 0;
    const auto [kx, kz] = spherical ? space.chart_ground(base) : space.chart(desired);
    // Preserve the normal-coordinate and absolute numerical domains.
    const double limit = (space.flat() ? 10 * space.radius() : spherical
                              ? std::numbers::pi * space.radius() / 2
                              : std::min(10 * space.radius(), space.radius() * std::acosh(std::cosh(12.0) / base.t))) -
                         1e-6;
    for (std::size_t id = 0; id < o.walk_surfaces.size(); ++id) {
        const auto &s = o.walk_surfaces[id];
        const auto &geometry = surface_geometry(o, space, id, inset);
        if (spherical && space.dot(o.position, base) <= 0 &&
            std::abs(origin_height) + geometry.bound + .25 < .5 * std::numbers::pi * space.radius())
            continue;
        if (s.half[0] < inset || s.half[2] < inset)
            continue;
        const auto &projected = geometry.projected;
        if (projected.bounded &&
            (kx < projected.min_x - chart_padding || kx > projected.max_x + chart_padding ||
             kz < projected.min_z - chart_padding || kz > projected.max_z + chart_padding ||
             (spherical && (base.t < projected.min_t - chart_padding || base.t > projected.max_t + chart_padding))))
            continue;
        if (prune_safe && geometry.height_bounded) {
            if (!previous_ray)
                previous_ray = std::array{space.height(admission->previous),
                                          space.dist(space.ground(admission->previous), base)};
            const auto [previous_height, horizontal] = *previous_ray;
            // Compare Q with the same-height point on the previous normal ray.
            // The normal lift stretches the horizontal path in H3 and contracts it in S3.
            double reach = geometry.height_stretch * horizontal;
            if (spherical) {
                // The sphere's log stretches lengths by at most angle/sin(angle).
                // The normal leg plus the horizontal path bounds that angle.
                const double rise = std::max(std::abs(geometry.minimum_height - previous_height),
                                             std::abs(geometry.maximum_height - previous_height));
                const double angle = (rise + horizontal) / space.radius();
                reach = angle < 1 ? horizontal / (1 - angle * angle / 6)
                                  : std::numeric_limits<double>::infinity();
            }
            const double padding =
                1e-6 * (1 + std::abs(previous_height) + reach + std::abs(admission->minimum_rise) +
                        std::abs(admission->maximum_rise));
            if (geometry.maximum_height < previous_height + admission->minimum_rise - reach - padding ||
                geometry.minimum_height > previous_height + admission->maximum_rise + reach + padding)
                continue;
        }
        const double bound = geometry.bound;
        double low = std::max(-limit, origin_height - bound - .25);
        double high = std::min(limit, origin_height + bound + .25);
        if (low > high)
            continue;
        if (!normal_ray) {
            normal_ray.emplace(space, o, frame, base);
            desired_height = space.height(desired);
        }
        const auto &ray = *normal_ray;
        const double tolerance = geometry.tolerance;
        LocalPoint p{};
        bool found = false;
        double height = std::clamp(desired_height, low, high);
        const double intercept = s.center[1] - s.rise_x * s.center[0] - s.rise_z * s.center[2];
        if ((space.flat() || intercept == 0) && ray.bounded) {
            // In flat space the local plane equation is affine in height.
            // Curved planes through the origin have the analogous tan/tanh root.
            const double numerator = ray.ground[1] - s.rise_x * ray.ground[0] - s.rise_z * ray.ground[2];
            const double denominator =
                ray.vertical[1] - s.rise_x * ray.vertical[0] - s.rise_z * ray.vertical[2];
            if (denominator != 0) {
                const double ratio = (intercept - numerator) / denominator;
                const double exact = space.flat() ? ratio : space.radius() *
                    (space.spherical() ? std::atan(ratio) : std::abs(ratio) < 1 ? std::atanh(ratio)
                                                                              : std::numeric_limits<double>::infinity());
                if (exact >= low && exact <= high) {
                    p = ray.at(exact);
                    if (std::abs(residual(p, s)) <= tolerance) {
                        height = exact;
                        found = true;
                    }
                }
            }
        }
        double a = 0, b = 0;
        if (!found) {
            a = residual(ray.at(low), s);
            b = residual(ray.at(high), s);
            if (a * b > 0 && std::abs(a) > tolerance && std::abs(b) > tolerance)
                continue;
        }
        // Secant converges rapidly on ordinary floors/ramps. A bounded bisection
        // fallback keeps narrow numerical cases deterministic and fully bounded.
        for (int iteration = 0; !found && iteration < 48; ++iteration) {
            p = ray.at(height);
            const double f = residual(p, s);
            if (std::abs(f) <= tolerance || high - low < support_tolerance) {
                found = true;
                break;
            }
            if ((a <= 0) == (f <= 0)) {
                low = height;
                a = f;
            } else {
                high = height;
                b = f;
            }
            const double secant = b != a ? low - a * (high - low) / (b - a) : (low + high) * .5;
            height =
                iteration < 8 && secant > low + 1e-12 && secant < high - 1e-12 ? secant : (low + high) * .5;
        }
        if (!found || std::abs(p.x - s.center[0]) > s.half[0] - inset + support_tolerance ||
            std::abs(p.z - s.center[2]) > s.half[2] - inset + support_tolerance)
            continue;
        ray.materialize(p, height);
        if (!derivatives) {
            result.push_back({p.point, {}, {}, {}, id});
            continue;
        }
        const auto tx =
            exp_derivative(space, o.position, p.point, p.tangent, frame.east + frame.up * s.rise_x);
        const auto tz =
            exp_derivative(space, o.position, p.point, p.tangent, frame.north + frame.up * s.rise_z);
        auto normal =
            space.unit(exp_derivative(space, o.position, p.point, p.tangent,
                                    frame.up - frame.east * s.rise_x - frame.north * s.rise_z, true));
        if (space.dot(normal, space.frame(p.point).up) < 0)
            normal = normal * -1;
        result.push_back({p.point, tx, tz, normal, id});
    }
    std::stable_sort(result.begin(), result.end(), [&](const StructureSupport &a, const StructureSupport &b) {
        return space.height(a.point) < space.height(b.point);
    });
    return result;
}
std::vector<StructureSupport> structure_support_samples(const WorldObject &object, const h3::Space &space,
                                                        h3::Vec desired, double inset) {
    return support_samples(object, space, desired, inset, true);
}
std::vector<h3::Vec> structure_supports(const WorldObject &object, const h3::Space &space, h3::Vec desired,
                                        double inset, const SupportRiseRange *admission) {
    const auto samples = support_samples(object, space, desired, inset, false, admission);
    std::vector<h3::Vec> result;
    result.reserve(samples.size());
    for (const auto &s : samples)
        result.push_back(s.point);
    return result;
}
} // namespace curved
