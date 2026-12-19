#include "world/spatial.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
namespace curved {
bool bodies_overlap(const h3::Space &space, h3::Vec feet_a, double radius_a, double height_a, h3::Vec feet_b,
                    double radius_b, double height_b) {
    if (!space.valid(feet_a) || !space.valid(feet_b) || !std::isfinite(radius_a) || !std::isfinite(radius_b) ||
        !std::isfinite(height_a) || !std::isfinite(height_b) || radius_a < 0 || radius_b < 0 ||
        height_a < 0 || height_b < 0)
        throw std::invalid_argument("Body overlap requires valid native feet and finite nonnegative dimensions");
    const double half_a = std::max(0.0, height_a * .5 - radius_a);
    const double half_b = std::max(0.0, height_b * .5 - radius_b);
    // In A's orthonormal log frame, overlap is a radius-sum capsule about
    // a vertical interval. Its furthest possible foot delta is bounded by
    // |centre offset| + both half-axes + both radii. Reject beyond that
    // distance before constructing a frame or logarithm for a nearby bucket.
    const double bound = std::abs(height_a - height_b) * .5 + half_a + half_b + radius_a + radius_b;
    const double margin = 2e-7 * space.radius() * (1 + std::abs(feet_a.t) + std::abs(feet_b.t));
    if (bound + margin < space.radius() * (space.spherical() ? std::numbers::pi : 24)) {
        const auto chord = feet_b - feet_a;
        const double limit = space.chord(bound + margin);
        if (space.dot(chord, chord) > limit * limit)
            return false;
    }
    const auto frame = space.frame(feet_a);
    const auto delta = space.log(feet_a, feet_b);
    const double x = space.dot(delta, frame.east), y = space.dot(delta, frame.up),
                 z = space.dot(delta, frame.north);
    const double center_a = height_a * .5, center_b = y + height_b * .5;
    const double vertical = std::max(0.0, std::abs(center_b - center_a) - half_a - half_b);
    return std::hypot(x, vertical, z) < radius_a + radius_b;
}
void SpatialIndex::rebuild(const Entities &e, const h3::Space &h) {
    for (auto &[key, b] : buckets_) {
        (void)key;
        b.clear();
    }
    for (auto handle : e.live()) {
        insert(*e.get(handle), h);
    }
}
void SpatialIndex::insert(const Actor &actor, const h3::Space &h) {
    const auto k = h.chart(actor.position);
    buckets_[{static_cast<int>(std::floor(k[0] / cell)), static_cast<int>(std::floor(k[1] / cell)),
              h.spherical() && actor.position.t < 0}]
        .push_back(actor.handle);
}
std::vector<Handle> SpatialIndex::query(h3::Vec p, double r, const h3::Space &h) const {
    if (!std::isfinite(r) || r < 0)
        throw std::invalid_argument("Invalid nearby query radius");
    const auto [min_x, max_x, min_z, max_z] = h.chart_window(p, r);
    std::vector<Handle> out;
    // Each chart window conservatively encloses the projected ambient ball.
    const int x0 = static_cast<int>(std::floor(min_x / cell)), x1 = static_cast<int>(std::floor(max_x / cell)),
              z0 = static_cast<int>(std::floor(min_z / cell)), z1 = static_cast<int>(std::floor(max_z / cell));
    // Orthographic ground coordinates can alias opposite hemispheres. Native
    // chord length bounds the change in t, so a ball crossing t=0 sees both.
    const double reach = h.spherical() ? h.chord(r) + 1e-8 : 0;
    const int first = h.spherical() && p.t < -reach;
    const int last = h.spherical() && p.t <= reach;
    // Large battleground awareness windows visit populated buckets instead of
    // probing a large empty lattice. Native admission still filters candidates.
    if (r > 200) {
        for (const auto &[key, bucket] : buckets_) {
            const auto [x, z, side] = key;
            if (x >= x0 && x <= x1 && z >= z0 && z <= z1 && side >= first && side <= last)
                out.insert(out.end(), bucket.begin(), bucket.end());
        }
        return out;
    }
    for (int x = x0; x <= x1; ++x)
        for (int z = z0; z <= z1; ++z)
            for (int side = first; side <= last; ++side)
                if (const auto it = buckets_.find({x, z, side != 0}); it != buckets_.end())
                    out.insert(out.end(), it->second.begin(), it->second.end());
    return out;
}
} // namespace curved
